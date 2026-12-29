// Drives the real activity, mapped input, SDK classifiers and main-loop
// screenshot chord and manual refresh, one input sample at a time. The contract is touch only:
// docs/bushuo/touch-only-decision.md lists the key checks it replaced.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#define private public
#include "BushuoActivity.h"
#undef private
#include <CrossPointSettings.h>

#include "ProductionInput.h"
#include "StudyCopy.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/ButtonNavigator.h"

HalGPIO gpio;
GfxRenderer renderer;
MappedInputManager mappedInputManager(gpio, renderer);

int GfxRenderer::getTextWidth(int font, const char* text, EpdFontFamily::Style) const {
  int count = 0;
  for (; *text; ++text) count += (static_cast<unsigned char>(*text) & 0xC0) != 0x80;
  return count * (font == SMALL_FONT_ID ? smallAdvance : uiAdvance);
}
int GfxRenderer::getLineHeight(int font) const { return font == SMALL_FONT_ID ? smallLine : uiLine; }

namespace bushuo {
ReadingLayout::Result ReadingLayout::build(std::string_view text, std::string_view english, std::string_view,
                                           ReadingViewport, const EpdFont&, size_t) {
  lines_[0] = {static_cast<uint16_t>(text.size()), 0, 10, 10, 20};
  textPages_ = 1;
  englishPages_ = english.empty() ? 0 : 1;
  return Result::Ready;
}
ReadingLayout::Page ReadingLayout::page(size_t) const { return {Part::Text, {lines_.data(), 1}, 0}; }
ReadingLayout::HelpForward ReadingLayout::helpForward(size_t) const { return HelpForward::End; }
const char* ReadingLayout::copy(std::string_view text) {
  std::copy(text.begin(), text.end(), scratch_.begin());
  scratch_[text.size()] = 0;
  return scratch_.data();
}
}  // namespace bushuo

namespace {
using bushuo::Action;
using bushuo::Screen;
using Orientation = GfxRenderer::Orientation;

constexpr uint8_t up = 1 << HalGPIO::BTN_UP, down = 1 << HalGPIO::BTN_DOWN, power = 1 << HalGPIO::BTN_POWER,
                  frontBack = 1 << HalGPIO::BTN_BACK;
constexpr Orientation orientations[] = {Orientation::Portrait, Orientation::LandscapeClockwise,
                                        Orientation::PortraitInverted, Orientation::LandscapeCounterClockwise};
unsigned stepMs = 10;  // the time between two input samples

// The buttons and taps that the Apps list acts on, as in UiListActivity::loop().
struct Launcher {
  ButtonNavigator navigator;
  int steps = 0, confirms = 0, backs = 0, taps = 0;

  void loop() {
    using Button = MappedInputManager::Button;
    int x = 0, y = 0;
    if (mappedInputManager.wasReleased(Button::Back)) return void(++backs);
    if (mappedInputManager.wasReleased(Button::Confirm)) return void(++confirms);
    if (mappedInputManager.wasScreenTapped(x, y)) return void(++taps);
    const auto step = [this] { ++steps; };
    navigator.onNextPress(step);
    navigator.onPreviousPress(step);
    navigator.onNextContinuous(step);
    navigator.onPreviousContinuous(step);
  }
  int events() const { return steps + confirms + backs + taps; }
};

struct Rig {
  BushuoActivity app{renderer, mappedInputManager};
  bool paintHeld = false;  // a requested paint waits, as behind another panel refresh
  int opensAt = 1000;      // which request to leave finds memory for Apps
  Launcher launcher;

  explicit Rig(Orientation orientation) {
    stepMs = 10;
    // Let go of whatever the previous check still held.
    gpio.keys = 0;
    gpio.finger = gpio.secondFinger = false;
    step(false);
    step(false);
    clockMs += 10000;
    renderer = {};
    renderer.orientation = orientation;
    gpio = {};
    gpio.settled = false;  // the SDK debounces the raw keys
    HeaderBackTapTarget::clear();
    activityManager = {};
    activityManager.current = &app;
    bushuo::NativeContent::loadingSteps = 0;
    SETTINGS.shortPwrBtn = CrossPointSettings::IGNORE;
    SETTINGS.doublePwrBtn = CrossPointSettings::PWR_FRONTLIGHT;
    ButtonNavigator::setMappedInputManager(mappedInputManager);
    mappedInputManager.beginPowerInput(false, false);
    step(false);
    app.onEnter();
  }

  int paints = 0;
  void paint() {
    ++paints;
    app.updateRequested = false;
    app.render(RenderLock());
  }

  // The light panel is on top. Closing it is a new visit, as in ActivityManager.
  bool panelOpen = false;
  void closePanel() {
    panelOpen = false;
    ++activityManager.visits;
  }

  // One pass of main loop(): sample input, screenshot chord, manual refresh,
  // light panel, activity, paint.
  void step(bool active = true) {
    clockMs += stepMs;
    mappedInputManager.update();
    if (!mainLoopReachesActivity()) return;
    if (mappedInputManager.consumeSuppressedRelease() || !active) return;
    if (inApps()) return launcher.loop();
    if (panelOpen) return;
    if (mappedInputManager.wasLightPanelGesture()) {
      panelOpen = true;
      ++activityManager.visits;
      HeaderBackTapTarget::clear();
      return;
    }
    app.loop();
    if (app.updateRequested && !paintHeld) paint();
  }
  void run(unsigned ms, uint8_t keys = 0) {
    gpio.keys = keys;
    for (unsigned t = 0; t < ms; t += stepMs) step();
  }

  Screen screen() const { return app.review_ ? app.review_->screen() : Screen::Loading; }
  int exits() const { return activityManager.exits; }
  bool inApps() const { return exits() >= opensAt; }

  void toHome() {
    run(300);
    assert(screen() == Screen::Home);
  }
  void act(Action action) {
    assert(app.review_->tap(action));
    app.requestUpdate();
    run(50);
  }
  // Answer screen with Got it chosen.
  void toRatedAnswer() {
    toHome();
    act(Action::Recognition);
    act(Action::Reveal);
    act(Action::GotIt);
    assert(screen() == Screen::Answer && app.review_->selectedRating() == bushuo::Rating::GotIt);
  }

  void place(int x, int y) {
    switch (renderer.orientation) {
      case Orientation::Portrait:
        gpio.fingerX = y, gpio.fingerY = 479 - x;
        break;
      case Orientation::PortraitInverted:
        gpio.fingerX = 799 - y, gpio.fingerY = x;
        break;
      case Orientation::LandscapeClockwise:
        gpio.fingerX = 799 - x, gpio.fingerY = 479 - y;
        break;
      case Orientation::LandscapeCounterClockwise:
        gpio.fingerX = x, gpio.fingerY = y;
        break;
    }
  }
  void touchBack(bool swipe) { place(swipe ? 8 : 30, swipe ? 300 : 60), gpio.finger = true; }
  void lift(bool swipe) {
    if (swipe) {
      place(120, 305);
      step();
    }
    gpio.finger = false;
    step();
  }
  void freshBack(bool swipe, unsigned heldMs = 60) {
    run(30);
    touchBack(swipe);
    run(heldMs);
    lift(swipe);
  }
};

// Text that must stay readable whatever UI font the owner installed.
void checkVisibleText(Orientation orientation, int advance, int line) {
  const auto widen = [&] {
    renderer.uiAdvance = renderer.smallAdvance = advance;
    renderer.uiLine = renderer.smallLine = line;
  };
  const auto shows = [](const char* text) {
    const std::string whole = text;
    return std::any_of(renderer.drawn.begin(), renderer.drawn.end(), [&](const auto& drawn) {
      assert(drawn.x >= 0 &&
             drawn.x + renderer.getTextWidth(drawn.font, drawn.text.c_str()) <= renderer.getScreenWidth());
      auto shown = drawn.text;
      const bool cut = shown.ends_with("\xe2\x80\xa6");
      if (cut) shown.resize(shown.size() - 3);
      return shown.size() >= 4 && (cut ? whole.starts_with(shown) : whole == shown);
    });
  };
  Rig rig(orientation);
  widen();
  bushuo::NativeContent::loadingSteps = 10000;
  rig.paint();
  assert(shows(STR_BUSHUO_LOADING) && shows(STR_BUSHUO_BACK_HINT));
  rig.run(50);
  rig.freshBack(false);
  rig.run(20);
  assert(rig.exits() == 1 && shows(STR_BUSHUO_EXIT_RETRY) && shows(STR_BUSHUO_BACK_HINT));

  Rig study(orientation);
  widen();
  study.toHome();
  const auto controls = [&] {
    study.paint();
    for (size_t i = 0; i < study.app.review_->actionCount(); ++i) {
      const auto action = *study.app.review_->actionAt(i);
      if (!study.app.review_->actionEnabled(action)) continue;
      assert(shows(bushuo::controlLabel(action, study.app.review_->track(), false)));
    }
  };
  controls();
  study.act(Action::Recognition);
  controls();
  study.act(Action::Reveal);
  controls();
  study.app.review_->contentUnavailable();
  controls();
  assert(study.screen() == Screen::Error && shows(STR_BUSHUO_LOAD_ERROR));
}

// Everything a stray action would change.
struct Shown {
  Screen screen;
  uint64_t generation = 0;
  int exits = 0;
  explicit Shown(const Rig& rig) : screen(rig.screen()), exits(rig.exits()) {
    if (rig.app.review_) generation = rig.app.review_->generation();
  }
  bool operator==(const Shown&) const = default;
};

void placeOn(Rig& rig, Action action) {
  for (size_t i = 0; i < rig.app.review_->actionCount(); ++i) {
    if (rig.app.review_->actionAt(i) != action) continue;
    const auto box = rig.app.layout_.buttons[i];
    return rig.place(box.x + box.width / 2, box.y + box.height / 2);
  }
  assert(false);
}
void tapOn(Rig& rig, Action action, uint8_t keys = 0) {
  placeOn(rig, action);
  gpio.finger = true;
  rig.run(60, keys);
  gpio.finger = false;
  rig.run(20, keys);
}
void toRetry(Rig& rig) {
  rig.toHome();
  rig.freshBack(false);
  rig.run(50);
  assert(rig.exits() == 1 && rig.app.exit_ == BushuoActivity::Exit::Retry);
}
void toLoading(Rig& rig) {
  bushuo::NativeContent::loadingSteps = 100000;
  rig.run(40);
  assert(rig.screen() == Screen::Loading);
}

bool drew(const char* text) {
  return std::any_of(renderer.drawn.begin(), renderer.drawn.end(),
                     [&](const auto& drawn) { return drawn.text == text; });
}

// Every screen, reached with a finger only.
struct Place {
  Screen screen, back;
  std::vector<Action> path;
};
const Place places[] = {
    {Screen::Loading, Screen::Apps, {}},
    {Screen::Home, Screen::Apps, {}},
    {Screen::Question, Screen::Home, {Action::Recognition}},
    {Screen::Question, Screen::Home, {Action::Pronunciation}},
    {Screen::Answer, Screen::Question, {Action::Recognition, Action::Reveal}},
    {Screen::Answer, Screen::Question, {Action::Recognition, Action::Reveal, Action::Again}},
    {Screen::Note, Screen::Answer, {Action::Recognition, Action::Reveal, Action::Note}},
    {Screen::PassEnd,
     Screen::Home,
     {Action::Recognition, Action::Reveal, Action::GotIt, Action::ConfirmRating, Action::Reveal, Action::GotIt,
      Action::ConfirmRating}},
    {Screen::PassEnd,
     Screen::Home,
     {Action::Recognition, Action::Reveal, Action::Again, Action::ConfirmRating, Action::Reveal, Action::Almost,
      Action::ConfirmRating}},
    {Screen::ReadList, Screen::Home, {Action::Read}},
    {Screen::ReadText, Screen::ReadList, {Action::Read, Action::OpenExample}},
    {Screen::ReadHelp, Screen::ReadText, {Action::Read, Action::OpenExample, Action::ShowHelp}},
    {Screen::About, Screen::Home, {Action::About}},
    {Screen::Error, Screen::Apps, {}},
    {Screen::Apps, Screen::Apps, {}},  // the exit retry
};
void open(Rig& rig, const Place& place) {
  if (place.screen == Screen::Loading) return toLoading(rig);
  if (place.screen == Screen::Apps) return toRetry(rig);
  rig.toHome();
  for (const auto action : place.path) tapOn(rig, action), rig.run(50);
  if (place.screen == Screen::Error) {
    rig.app.review_->contentUnavailable();
    rig.app.requestUpdate();
    rig.run(50);
  }
  assert(rig.screen() == place.screen);
}
bool wentBack(const Rig& rig, const Place& place) {
  if (place.back != Screen::Apps) return rig.exits() == 0 && rig.screen() == place.back;
  return rig.exits() == (place.screen == Screen::Apps ? 2 : 1);
}

// The owner on its own, one hand-made sample at a time.
void checkGate(Orientation) {
  using Event = bushuo::StudyInput::Event;
  using Sample = bushuo::StudyInput::Sample;
  struct Gate {
    bushuo::StudyInput input;
    Sample last;
    explicit Gate(uint32_t start) {
      last.at = last.poll = start;  // both counters wrap
      input.painted(start);
    }
    Event send(Sample s, bool shown = true, uint32_t polls = 1, bool rejectLong = true) {
      s.at = last.at + 10;
      s.poll = last.poll + polls;
      last = s;
      return input.take(s, shown, rejectLong);
    }
  };
  Sample clear, finger, tap, back, slow;
  finger.contact = slow.contact = slow.longPress = true;
  tap.tapped = back.tapped = back.back = true;
  Sample swipe, late = tap;
  swipe.back = true;
  tap.heldMs = back.heldMs = bushuo::StudyInput::tapLimitMs - 1;
  swipe.heldMs = late.heldMs = bushuo::StudyInput::tapLimitMs;
  for (const uint32_t start : {1000u, 0xFFFFFFFFu - 35u}) {
    Gate gate(start);
    const auto nothing = [&](auto... sample) { return ((gate.send(sample) == Event::None) && ...); };
    assert(nothing(finger, finger, tap));  // no clear sample since the paint
    assert(nothing(tap, back));            // a release needs its own touch
    assert(nothing(finger, finger) && gate.send(tap) == Event::Tap);
    assert(nothing(tap));  // once
    assert(nothing(finger) && gate.send(back) == Event::Back);
    assert(nothing(finger, clear));                                                            // neither a tap nor Back
    assert(nothing(finger) && gate.send(finger, false) == Event::None && nothing(tap));        // screen changed
    assert(nothing(clear) && gate.send(clear, false) == Event::None && nothing(finger, tap));  // not clear on this one
    assert(nothing(finger) && gate.send(finger, true, 2) == Event::None && nothing(back));     // missed sample
    assert(nothing(finger) && gate.send(tap, true, 2) == Event::None);
    assert(gate.send(finger, true, 2) == Event::None && nothing(tap));
    assert(nothing(finger));
    gate.input.painted(gate.last.at);
    assert(nothing(finger, back));  // painted again
    gate.input.painted(gate.last.at + 10);
    assert(nothing(clear, finger, tap));  // sampled in the millisecond of the paint
    assert(nothing(finger, slow, finger, tap));
    assert(nothing(finger, late));  // no long press was reported
    assert(nothing(finger) && gate.send(late, true, 1, false) == Event::Tap);
    assert(nothing(finger) && gate.send(swipe) == Event::Back);
    assert(nothing(finger) && gate.send(slow, true, 1, false) == Event::None);
    assert(gate.send(back, true, 1, false) == Event::Back);
    assert(nothing(finger) && gate.send(tap) == Event::Tap);
  }
}

// A side key, a front key or a page turner does nothing on any screen.
void checkKeysAreInactive(Orientation orientation) {
  using Remote = RemoteButton;
  constexpr uint8_t keys[] = {
      up, down, up | down, frontBack, 1 << HalGPIO::BTN_CONFIRM, 1 << HalGPIO::BTN_LEFT, 1 << HalGPIO::BTN_RIGHT};
  for (const auto& place : places) {
    Rig rig(orientation);
    open(rig, place);
    const Shown before(rig);
    const int paints = rig.paints;
    for (const auto key : keys) {
      for (const unsigned ms : {10u, 50u, 590u, 1500u}) {
        rig.run(ms, key);
        rig.run(30);
        assert(Shown(rig) == before);
      }
    }
    for (const auto button : {Remote::Previous, Remote::Next, Remote::Confirm, Remote::Back}) {
      clockMs += stepMs;
      mappedInputManager.update();
      assert(mappedInputManager.injectRemoteClick(button));
      rig.app.loop();
      rig.run(30);
      assert(Shown(rig) == before);
    }
    assert(rig.paints == paints);  // and nothing was drawn again
    rig.freshBack(false);
    rig.run(20);
    assert(wentBack(rig, place));
  }

  // Keys held through a touch neither block it nor change it.
  for (const uint8_t key : {up, down, frontBack, power}) {
    for (const auto& place : places) {
      Rig rig(orientation);
      open(rig, place);
      rig.run(50, key);
      rig.touchBack(false);
      rig.run(60, key);
      gpio.finger = false;
      rig.run(20, key);
      assert(wentBack(rig, place));
    }
    Rig rig(orientation);
    rig.toRatedAnswer();
    const auto card = rig.app.review_->card();
    tapOn(rig, Action::ConfirmRating, key);
    assert(rig.screen() == Screen::Question && rig.app.review_->card() != card);
  }
}

// Power and the screenshot keep their system meaning.
void checkSystemKeys(Orientation orientation) {
  for (const auto& place : places) {
    Rig rig(orientation);
    open(rig, place);
    const Shown before(rig);
    for (const auto setting : {CrossPointSettings::IGNORE, CrossPointSettings::PWR_CONFIRM}) {
      SETTINGS.shortPwrBtn = setting;
      for (int clicks : {1, 2}) {
        while (clicks--) rig.run(80, power), rig.run(100);
        rig.run(800);
        assert(Shown(rig) == before);
      }
    }
    for (const bool keyFirst : {false, true}) {
      const int shots = screenshots;
      rig.run(100, keyFirst ? down : power);
      rig.run(100, down | power);
      rig.run(100, keyFirst ? power : down);
      rig.run(800);
      assert(screenshots == shots + 1 && Shown(rig) == before);
    }
  }
  // The screenshot hides samples, so a touch that it interrupts does nothing.
  Rig rig(orientation);
  rig.toRatedAnswer();
  const Shown before(rig);
  placeOn(rig, Action::ConfirmRating);
  gpio.finger = true;
  rig.run(50);
  rig.run(50, down | power);
  rig.run(50);
  gpio.finger = false;
  rig.run(50);
  assert(Shown(rig) == before);
  tapOn(rig, Action::ConfirmRating);
  assert(rig.screen() == Screen::Question);
}

// Every control, page and Back works with a finger, and nothing needs a key.
void checkTouchReachesEverything(Orientation orientation) {
  for (const auto& place : places) {
    for (const bool swipe : {false, true}) {
      Rig rig(orientation);
      open(rig, place);
      rig.freshBack(swipe);
      assert(wentBack(rig, place));
    }
    if (place.screen == Screen::Loading || place.screen == Screen::Apps) continue;
    Rig rig(orientation);
    open(rig, place);
    const auto& review = *rig.app.review_;
    for (size_t i = 0; i < review.actionCount(); ++i) {
      const auto action = *review.actionAt(i);
      Rig each(orientation);
      open(each, place);
      const Shown before(each);
      const bool enabled = each.app.review_->actionEnabled(action);
      const bool chosen = place.path.size() == 3 && place.path.back() == action;  // the same rating again
      bushuo::NativeContent::loadingSteps = 100000;
      tapOn(each, action);
      assert((Shown(each) == before) == (!enabled || chosen));
    }
    // A tap beside every control does nothing.
    const Shown before(rig);
    const auto notice = rig.app.layout_.notice;
    rig.place(notice.x + notice.width / 2, notice.y + notice.height / 2);
    gpio.finger = true;
    rig.run(60);
    gpio.finger = false;
    rig.run(20);
    assert(Shown(rig) == before);
  }

  // Each rating is chosen by one tap and confirmed by another.
  for (const auto choice : {Action::Again, Action::Almost, Action::GotIt}) {
    Rig rig(orientation);
    rig.toHome();
    tapOn(rig, Action::Recognition);
    tapOn(rig, Action::Reveal);
    const auto card = rig.app.review_->card();
    tapOn(rig, Action::ConfirmRating);  // nothing to confirm yet
    assert(rig.screen() == Screen::Answer && rig.app.review_->card() == card);
    tapOn(rig, choice);
    rig.run(500);
    assert(rig.screen() == Screen::Answer && rig.app.review_->card() == card);
    tapOn(rig, Action::ConfirmRating);
    assert(rig.screen() == Screen::Question && rig.app.review_->card() != card);
  }

  // A note with several pages has its own page controls, and none with one page.
  Rig single(orientation);
  open(single, places[6]);
  assert(!drew(STR_BUSHUO_NEXT) && !drew(STR_BUSHUO_PREVIOUS));
  bushuo::NativeContent::notePages = 2;
  Rig note(orientation);
  note.toHome();
  tapOn(note, Action::Recognition);
  tapOn(note, Action::Reveal);
  tapOn(note, Action::Note);
  assert(note.screen() == Screen::Note && drew(STR_BUSHUO_NEXT));
  tapOn(note, Action::PageNext);
  assert(note.app.review_->page() == 1 && !note.app.review_->actionEnabled(Action::PageNext));
  tapOn(note, Action::PagePrevious);
  assert(note.app.review_->page() == 0 && note.screen() == Screen::Note);
  bushuo::NativeContent::notePages = 1;
}

// What can come between a finger landing and lifting.
enum class Between { Return, Rotate, Paint, HiddenSamples, OtherScreen, Reenter };
void interrupt(Rig& rig, Between what, Orientation orientation, uint8_t keys = 0) {
  switch (what) {
    case Between::Return:  // the light panel closed again
      ++activityManager.visits;
      break;
    case Between::Rotate:
      renderer.orientation =
          orientation == Orientation::Portrait ? Orientation::PortraitInverted : Orientation::Portrait;
      break;
    case Between::Paint:  // the same screen again
      rig.app.requestUpdate();
      break;
    case Between::HiddenSamples:
      RenderLock::painting = true;
      rig.run(100, keys);
      RenderLock::painting = false;
      break;
    case Between::OtherScreen:
      rig.app.review_->contentUnavailable();
      rig.app.requestUpdate();
      break;
    case Between::Reenter:  // system Home, then 不说 again
      rig.app.onExit();
      rig.app.onEnter();
      break;
  }
  rig.run(400, keys);
}

void checkStaleTouches(Orientation orientation) {
  for (const auto& place : places) {
    for (const auto what : {Between::Return, Between::Rotate, Between::Paint, Between::HiddenSamples,
                            Between::OtherScreen, Between::Reenter}) {
      const bool study = place.screen != Screen::Loading && place.screen != Screen::Apps;
      if (what == Between::OtherScreen && !study) continue;
      for (const int target : {0, 1, 2, 3}) {  // the header, the left edge, a control, landing while hidden
        if (target == 3 && what != Between::HiddenSamples) continue;
        Rig rig(orientation);
        open(rig, place);
        const auto touch = [&] {
          if (target == 1 || target != 2 || !study) return rig.touchBack(target == 1);
          const auto box = rig.app.layout_.buttons[0];
          rig.place(box.x + box.width / 2, box.y + box.height / 2);
          gpio.finger = true;
        };
        const int exits = rig.exits();
        if (target == 3) {
          RenderLock::painting = true;
          touch();
          rig.run(50);
          RenderLock::painting = false;
        } else {
          touch();
          rig.run(50);
          interrupt(rig, what, orientation);
        }
        if (what == Between::Rotate || what == Between::OtherScreen) {
          // The same finger now lies on a control of the new layout.
          touch();
          gpio.touchDownPoint = {gpio.fingerX, gpio.fingerY, gpio.touchDownPoint.timestamp};
        }
        const Shown before(rig);
        rig.lift(target == 1);
        rig.run(50);
        // Loading may finish on its own. A lifted finger never acts.
        if (place.screen != Screen::Loading) assert(Shown(rig) == before);
        assert(rig.exits() == exits);
        // After a rotation the old edge swipe may be one for the system's light panel.
        if (rig.panelOpen) rig.closePanel(), rig.run(50);
        // The next touch is new.
        rig.freshBack(target == 1);
        assert(rig.exits() != exits || rig.screen() != before.screen);
      }
    }
  }

  // The screen under the finger changed and is not painted yet.
  Rig unpainted(orientation);
  unpainted.toHome();
  unpainted.act(Action::Recognition);
  unpainted.paintHeld = true;
  tapOn(unpainted, Action::Reveal);
  assert(unpainted.screen() == Screen::Answer);
  for (const bool swipe : {false, true}) {
    unpainted.freshBack(swipe);
    assert(unpainted.screen() == Screen::Answer);
  }
  // A finger that landed before that paint ended belongs to the old screen.
  unpainted.touchBack(false);
  unpainted.run(30);
  unpainted.paintHeld = false;
  unpainted.app.requestUpdate();
  unpainted.run(30);
  unpainted.lift(false);
  assert(unpainted.screen() == Screen::Answer);
  unpainted.freshBack(false);
  assert(unpainted.screen() == Screen::Question);

  // One tap cannot choose a rating and confirm it, or answer two screens.
  Rig twice(orientation);
  twice.toRatedAnswer();
  const auto card = twice.app.review_->card();
  placeOn(twice, Action::ConfirmRating);
  gpio.finger = true;
  twice.run(60);
  gpio.finger = false;
  twice.step();
  gpio.finger = true;  // the finger bounces while the next question is painted
  twice.run(60);
  assert(twice.screen() == Screen::Question && twice.app.review_->card() != card);

  // A return drops a rating that was not confirmed.
  for (const auto what : {Between::Return, Between::Rotate}) {
    Rig rated(orientation);
    rated.toRatedAnswer();
    interrupt(rated, what, orientation);
    assert(rated.screen() == Screen::Answer && rated.app.review_->selectedRating() == bushuo::Rating::None);
    tapOn(rated, Action::ConfirmRating);
    assert(rated.screen() == Screen::Answer);
  }
}

void checkFingers(Orientation orientation) {
  // Several fingers are no tap, whichever lifts first.
  for (const bool together : {false, true}) {
    Rig rig(orientation);
    rig.toRatedAnswer();
    const Shown before(rig);
    placeOn(rig, Action::ConfirmRating);
    gpio.finger = true;
    gpio.secondFinger = together;
    rig.run(50);
    gpio.secondFinger = true;
    rig.run(50);
    gpio.secondFinger = false;
    rig.run(50);
    gpio.finger = false;
    rig.run(50);
    assert(Shown(rig) == before);
    tapOn(rig, Action::ConfirmRating);
    assert(rig.screen() == Screen::Question);
  }

  // Past the shared long press a touch on a ready screen is no tap.
  Rig slow(orientation);
  slow.toRatedAnswer();
  const Shown before(slow);
  placeOn(slow, Action::ConfirmRating);
  gpio.finger = true;
  slow.run(700);
  gpio.finger = false;
  slow.run(20);
  slow.freshBack(false, 700);
  assert(Shown(slow) == before);
  slow.freshBack(false, 300);
  assert(slow.screen() == Screen::Question);

  // Loading and the exit retry have one target, so a slow tap still works there.
  Rig loading(orientation);
  toLoading(loading);
  loading.freshBack(false, 700);
  assert(loading.exits() == 1);
  loading.freshBack(false, 700);
  assert(loading.exits() == 2);

  // A finger that slides off its control does nothing.
  Rig slide(orientation);
  slide.toHome();
  const Shown home(slide);
  slide.place(240, 300);
  gpio.finger = true;
  slide.run(30);
  slide.place(240, 420);
  slide.run(30);
  gpio.finger = false;
  slide.run(30);
  assert(Shown(slide) == home);
}

constexpr unsigned periods[] = {2, 5, 10, 17, 50};

// A finger that was down before the system refreshed the panel does nothing.
void checkSystemRefresh(Orientation orientation) {
  for (const auto& place : places) {
    const bool study = place.screen != Screen::Loading && place.screen != Screen::Apps;
    for (const unsigned period : periods) {
      for (const int target : {0, 1, 2}) {  // the header, the left edge, a control
        if (target == 2 && !study) continue;
        for (const bool refreshes : {true, false}) {
          for (const bool liftWithIt : {false, true}) {
            Rig rig(orientation);
            open(rig, place);
            SETTINGS.shortPwrBtn = refreshes ? CrossPointSettings::FORCE_REFRESH : CrossPointSettings::IGNORE;
            SETTINGS.doublePwrBtn = CrossPointSettings::IGNORE;
            rig.run(50);
            stepMs = period;
            const bool swipe = target == 1;
            if (target == 2) {
              const auto& review = *rig.app.review_;
              size_t i = 0;
              while (i < review.actionCount() && !review.actionEnabled(*review.actionAt(i))) ++i;
              if (i == review.actionCount()) continue;  // one page, so nothing is enabled
              placeOn(rig, *review.actionAt(i));
            } else {
              rig.touchBack(swipe);
            }
            gpio.finger = true;
            rig.run(2 * period);
            const int shown = renderer.refreshes[HalDisplay::HALF_REFRESH];
            const auto refreshed = [&] { return renderer.refreshes[HalDisplay::HALF_REFRESH] != shown; };
            const Shown before(rig);
            const int paints = rig.paints;
            rig.run(100, power);
            assert(!refreshed());
            gpio.keys = 0;
            if (liftWithIt) {
              // Power and the finger go up together, so one sample may see both.
              rig.lift(swipe);
              rig.run(50);
            } else {
              rig.run(20 + period);
              if (refreshes) assert(refreshed());
              rig.lift(swipe);
              rig.run(20);
            }
            assert(refreshed() == refreshes);
            if (!refreshes) {
              // Without a refresh the same finger acts, so this sequence can fail.
              const bool chosen = target == 2 && place.path.size() == 3 && place.path.back() == Action::Again;
              if (!liftWithIt) assert((Shown(rig) == before) == chosen);
              continue;
            }
            if (!liftWithIt) assert(Shown(rig) == before && rig.paints == paints);
            if (liftWithIt && !(Shown(rig) == before)) continue;  // it lifted in a sample before the refresh
            stepMs = 10;
            rig.freshBack(swipe);  // the next touch is new
            assert(wentBack(rig, place));
          }
        }
      }
    }
  }
  // The release and the refresh fall into the same sample.
  for (const unsigned period : periods) {
    Rig rig(orientation);
    rig.toRatedAnswer();
    SETTINGS.shortPwrBtn = CrossPointSettings::FORCE_REFRESH;
    SETTINGS.doublePwrBtn = CrossPointSettings::IGNORE;
    placeOn(rig, Action::ConfirmRating);
    stepMs = period;
    gpio.finger = true;
    rig.run(2 * period);
    const Shown before(rig);
    rig.run(100, power);
    gpio.keys = 0;
    // The SDK publishes the key on the first later sample past its debounce time.
    const int shown = renderer.refreshes[HalDisplay::HALF_REFRESH];
    for (unsigned waited = 0; waited <= InputManager::DEBOUNCE_DELAY; waited += period) rig.step();
    if (renderer.refreshes[HalDisplay::HALF_REFRESH] == shown) {
      gpio.finger = false;
      rig.step();
    }
    assert(renderer.refreshes[HalDisplay::HALF_REFRESH] == shown + 1);
    gpio.finger = false;
    rig.run(4 * period);
    assert(Shown(rig) == before);
  }
}

// A tap on a ready screen is shorter than 500 ms, whatever the SDK reports.
void checkSlowTouches(Orientation orientation) {
  for (const unsigned period : periods) {
    const unsigned limit = (bushuo::StudyInput::tapLimitMs + period - 1) / period;  // the first sample past it
    for (const int moved : {0, 28, 29, 40, 59, 60}) {
      for (const bool alongX : {false, true}) {
        for (const bool header : {false, true}) {
          for (const unsigned samples : {2u, limit - 2, limit - 1, limit, limit + 1, 800 / period}) {
            if (header && moved == 60) continue;  // that is a left-edge swipe
            Rig rig(orientation);
            rig.toRatedAnswer();
            rig.run(50);
            stepMs = period;
            header ? rig.touchBack(false) : placeOn(rig, Action::ConfirmRating);
            const Shown before(rig);
            gpio.finger = true;
            rig.step();
            // Away from the panel's edges, so that no direction leaves it.
            auto& axis = alongX ? gpio.fingerX : gpio.fingerY;
            axis += axis > (alongX ? 400 : 240) ? -moved : moved;
            for (unsigned i = 1; i < samples; ++i) rig.step();
            gpio.finger = false;
            rig.step();
            const bool acts = moved < 60 && samples * period < bushuo::StudyInput::tapLimitMs;
            assert((Shown(rig) == before) == !acts);
          }
        }
      }
    }
    // The left-edge swipe keeps the shared swipe time. It is not a tap.
    for (const unsigned heldMs : {100u, 600u}) {
      Rig rig(orientation);
      rig.toRatedAnswer();
      rig.run(50);
      stepMs = period;
      rig.touchBack(true);
      rig.run(30);
      rig.place(60, 302);
      rig.run(heldMs - 50);
      rig.lift(true);
      assert(rig.screen() == Screen::Question);
    }
    // Loading and the exit retry accept a slow and moving finger on the header.
    for (const bool retry : {false, true}) {
      Rig rig(orientation);
      retry ? toRetry(rig) : toLoading(rig);
      rig.run(50);
      stepMs = period;
      const int exits = rig.exits();
      rig.touchBack(false);
      rig.step();
      gpio.fingerX += gpio.fingerX > 400 ? -40 : 40;
      rig.run(800);
      rig.lift(false);
      assert(rig.exits() == exits + 1);
    }
  }
}

// The light panel belongs to the system. It may open from a swipe that began
// before a change of screen, but no study action follows from it.
void checkLightPanel(Orientation orientation) {
  for (const auto& place : places) {
    for (const auto what : {Between::Return, Between::Rotate, Between::Paint, Between::HiddenSamples}) {
      for (const bool stale : {false, true}) {
        Rig rig(orientation);
        open(rig, place);
        rig.run(50);
        rig.place(200, 8);
        gpio.finger = true;
        rig.run(30);
        if (stale) interrupt(rig, what, orientation);
        const Shown before(rig);
        const auto card = rig.app.review_ ? rig.app.review_->card() : bushuo::Id{};
        rig.place(200, 145);
        // After a rotation the panel's own edge is elsewhere.
        gpio.touchDownPoint = {gpio.touchDownPoint.x, gpio.touchDownPoint.y, gpio.touchDownPoint.timestamp};
        rig.run(20);
        gpio.finger = false;
        rig.run(20);
        if (!stale || what != Between::Rotate) assert(rig.panelOpen);
        assert(Shown(rig) == before);

        // A finger lands on a control and on the header while the panel is open.
        for (const bool header : {false, true}) {
          if (!rig.panelOpen) break;
          if (header || !rig.app.review_)
            rig.touchBack(false);
          else
            rig.place(rig.app.layout_.buttons[0].x + 20, rig.app.layout_.buttons[0].y + 20);
          gpio.finger = true;
          rig.run(50);
          rig.closePanel();
          rig.run(50);
          rig.lift(false);
          rig.run(50);
          assert(rig.exits() == before.exits && (rig.screen() == before.screen || before.screen == Screen::Loading));
          if (!header) rig.panelOpen = true;
        }
        if (!rig.app.review_ || rig.screen() == Screen::Loading) continue;
        assert(rig.app.review_->card() == card);
        // An unconfirmed rating is cleared, so the next Continue does nothing.
        if (place.screen == Screen::Answer) {
          assert(rig.app.review_->selectedRating() == bushuo::Rating::None);
          tapOn(rig, Action::ConfirmRating);
          assert(rig.screen() == Screen::Answer && rig.app.review_->card() == card);
        }
        rig.freshBack(false);
        assert(wentBack(rig, place));
      }
    }
  }
}

void checkLeaving(Orientation orientation) {
  // Apps receives neither the finger that left nor a Power click from before.
  for (const bool classified : {false, true}) {
    for (const auto& place : places) {
      if (place.back != Screen::Apps) continue;
      for (const bool swipe : {false, true}) {
        Rig rig(orientation);
        open(rig, place);
        const int exits = rig.exits();
        rig.opensAt = exits + 1;
        SETTINGS.shortPwrBtn = CrossPointSettings::PWR_CONFIRM;
        if (!classified) SETTINGS.doublePwrBtn = CrossPointSettings::IGNORE;
        rig.touchBack(swipe);
        rig.run(60, power);
        gpio.keys = classified ? 0 : power;  // clicked, or still going down
        rig.lift(swipe);
        assert(rig.exits() == exits);
        rig.run(900);
        assert(rig.exits() == exits + 1 && rig.launcher.events() == 0);
        // A click after Apps opened is a Confirm there.
        rig.run(50, power);
        rig.run(700);
        assert(rig.launcher.confirms == 1);
        SETTINGS.shortPwrBtn = CrossPointSettings::IGNORE;
      }
    }
  }
  // One or two fingers that land while leaving waits are kept from Apps as well.
  for (const bool two : {false, true}) {
    Rig late(orientation);
    late.toHome();
    late.opensAt = 1;
    SETTINGS.shortPwrBtn = CrossPointSettings::PWR_CONFIRM;
    late.touchBack(false);
    late.run(60, power);
    late.lift(false);
    late.touchBack(false);
    gpio.secondFinger = two;
    late.run(900);
    assert(late.exits() == 0);
    late.lift(false);
    late.run(30);
    assert(late.exits() == 1 && late.launcher.events() == 0);
    SETTINGS.shortPwrBtn = CrossPointSettings::IGNORE;
  }

  // Any other Power click or a side key does not delay leaving.
  for (const uint8_t key : {power, up, down}) {
    Rig rig(orientation);
    rig.toHome();
    rig.run(50, key);
    rig.freshBack(false);
    assert(rig.exits() == 1);
  }

  // Allocation fails twice, then works. Each retry needs its own touch.
  Rig retry(orientation);
  retry.opensAt = 3;
  toRetry(retry);
  retry.run(3000);
  assert(retry.exits() == 1);
  retry.freshBack(false);
  retry.run(3000);
  assert(retry.exits() == 2);
  retry.freshBack(true);
  assert(retry.exits() == 3 && retry.launcher.events() == 0);

  // Sleep and system Home end a touch and a pending exit.
  for (const bool sleep : {false, true}) {
    Rig rig(orientation);
    rig.toHome();
    SETTINGS.shortPwrBtn = CrossPointSettings::PWR_CONFIRM;
    rig.touchBack(false);
    rig.run(60, power);
    rig.lift(false);
    sleep ? rig.app.prepareForSleep() : rig.app.onExit();
    if (!sleep) rig.app.onEnter();
    rig.run(1500);
    assert(rig.exits() == 0 && (sleep || rig.screen() == Screen::Home));
    SETTINGS.shortPwrBtn = CrossPointSettings::IGNORE;
  }

  // 不说 leaves the shared one-shot state of other apps alone.
  Rig foreign(orientation);
  mappedInputManager.suppressedReleaseButtons = 1u << static_cast<int>(MappedInputManager::Button::PageForward);
  foreign.toHome();
  tapOn(foreign, Action::Recognition);
  assert(foreign.screen() == Screen::Question && mappedInputManager.suppressedReleaseButtons != 0);
  assert(!mappedInputManager.touchHeldOverrideValid && mappedInputManager.longPressFiredButtons == 0);
  mappedInputManager.suppressedReleaseButtons = 0;
}

// Runs once in each process, because the notice lasts until the reader restarts.
void checkNotice(Orientation orientation) {
  const auto home = [](Rig& rig) {
    renderer.drawn.clear();
    rig.paint();
    rig.run(10);
    assert(rig.screen() == Screen::Home);
    return drew(STR_BUSHUO_TOUCH_NOTICE) && drew(STR_BUSHUO_SIDE_KEYS);
  };
  {
    Rig rig(orientation);
    rig.toHome();
    assert(home(rig) && home(rig));  // stays through a repaint
    tapOn(rig, Action::About);
    renderer.drawn.clear();
    rig.paint();
    assert(drew(STR_BUSHUO_TOUCH_HINT) && drew(STR_BUSHUO_SIDE_KEYS) && drew(STR_BUSHUO_BACK_HINT));
    rig.freshBack(false);
    assert(!home(rig));
  }
  Rig again(orientation);
  again.toHome();
  assert(!home(again));
}

// The notice also ends when Home is left without a study action.
void checkNoticeAfterSystemHome(Orientation orientation) {
  Rig rig(orientation);
  const auto shown = [&] {
    renderer.drawn.clear();
    rig.paint();
    rig.run(10);
    return drew(STR_BUSHUO_TOUCH_NOTICE);
  };
  // Leaving while Loading: Home was never seen.
  toLoading(rig);
  rig.app.onExit();
  bushuo::NativeContent::loadingSteps = 0;
  rig.app.onEnter();
  rig.toHome();
  assert(shown());
  // The light panel opens over Home. The reader has not left it.
  rig.place(200, 8);
  gpio.finger = true;
  rig.run(30);
  rig.place(200, 145);
  rig.run(20);
  gpio.finger = false;
  rig.run(30);
  assert(rig.panelOpen);
  rig.closePanel();
  rig.run(50);
  assert(shown());
  // System Home.
  rig.app.onExit();
  rig.app.onEnter();
  rig.toHome();
  assert(!shown());
}
}  // namespace

int main(int argc, char** argv) {
  assert(argc == 3);
  const std::string_view group = argv[1];
  const auto orientation = orientations[argv[2][0] - '0'];
  struct {
    std::string_view name;
    void (*check)(Orientation);
  } const checks[] = {
      {"gate", checkGate},
      {"keys", checkKeysAreInactive},
      {"system-keys", checkSystemKeys},
      {"touch", checkTouchReachesEverything},
      {"stale", checkStaleTouches},
      {"fingers", checkFingers},
      {"refresh", checkSystemRefresh},
      {"slow", checkSlowTouches},
      {"panel", checkLightPanel},
      {"leaving", checkLeaving},
      {"notice", checkNotice},
      {"notice-home", checkNoticeAfterSystemHome},
      {"text",
       [](Orientation shown) {
         checkVisibleText(shown, 7, 24);
         checkVisibleText(shown, 14, 34);
       }},
  };
  const auto found = std::find_if(std::begin(checks), std::end(checks), [&](const auto& c) { return c.name == group; });
  assert(found != std::end(checks));
  found->check(orientation);
}
