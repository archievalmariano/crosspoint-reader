#include "BushuoActivity.h"

#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "StudyCopy.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
using bushuo::Action;
using bushuo::Box;
using bushuo::ReadingLayout;
using bushuo::Screen;
using bushuo::Track;

constexpr int cardId = 0x42534831;
constexpr int bodyId = 0x42534832;
// The header and teaching text together stay within four scan font IDs.
constexpr int uiFont = UI_12_FONT_ID;
constexpr int statusFont = SMALL_FONT_ID;
constexpr unsigned verifyStepsPerLoop = 8;
constexpr unsigned slowCheckMs = 500;
constexpr int indicatorHeight = 26;
constexpr freeink::ui::ActionId studyControl = 1;

// A boot-local navigation bookmark. The activity and all of its assets can be freed.
bushuo::SessionBookmark resume;
// The touch notice stays on Home until the reader first leaves it. Not saved.
bool touchNoticeSeen = false;

bool isStudy(Screen screen) { return screen == Screen::Question || screen == Screen::Answer; }

bool hasPager(Screen screen) {
  return screen == Screen::ReadList || screen == Screen::ReadText || screen == Screen::ReadHelp;
}

const char* trackName(Track track) {
  return track == Track::Recognition ? tr(STR_BUSHUO_RECOGNITION) : tr(STR_BUSHUO_PRONUNCIATION);
}

bushuo::Rating ratingFor(Action action) {
  switch (action) {
    case Action::Again:
      return bushuo::Rating::Again;
    case Action::Almost:
      return bushuo::Rating::Almost;
    case Action::GotIt:
      return bushuo::Rating::GotIt;
    default:
      return bushuo::Rating::None;
  }
}
}  // namespace

void BushuoActivity::onEnter() {
  Activity::onEnter();
  RenderLock lock;
  screenVisit_ = activityManager.visit();
  resetUi();
  app.on(studyControl, &BushuoActivity::onControl, this);
  app.setScreen(&BushuoActivity::publishControls, this);
  start();
  requestUpdate();
}

void BushuoActivity::logPhase(const char* phase, unsigned long since) const {
  const auto dram = HalMemory::getInternalHeap();
  const auto psram = HalMemory::getPsramHeap();
  LOG_INF("BSH", "%s %lums; DRAM free=%u min=%u largest=%u; PSRAM free=%u min=%u largest=%u", phase, millis() - since,
          static_cast<unsigned>(dram.freeBytes), static_cast<unsigned>(dram.minFreeBytes),
          static_cast<unsigned>(dram.largestBlockBytes), static_cast<unsigned>(psram.freeBytes),
          static_cast<unsigned>(psram.minFreeBytes), static_cast<unsigned>(psram.largestBlockBytes));
}

void BushuoActivity::start() {
  releaseContent();
  exit_ = Exit::None;
  exitPainted_ = false;
  loadingPainted_ = false;
  homePainted_ = false;
  firstCardPainted_ = false;
  fontFailure_ = false;
  startup_ = Startup::AwaitPaint;
  lastScreen_ = Screen::Apps;
  fastPaints_ = 0;
  enteredAt_ = phaseAt_ = millis();
}

void BushuoActivity::releaseContent() {
  review_.reset();
  closeRouting();
  renderer.unbindCandidateFonts(this);
  bodyFont_.reset();
  cardFont_.reset();
  content_.stop();
  textId_.reset();
  layoutScreen_.reset();
  cardLines_.count = 0;
}

void BushuoActivity::onExit() {
  if (homePainted_) touchNoticeSeen = true;
  releaseContent();
  logPhase("exit", enteredAt_);
  Activity::onExit();
}

void BushuoActivity::prepareForSleep() {
  releaseContent();
  exit_ = Exit::None;
  startup_ = Startup::Complete;
}

// The system draws the same screen again without a call to render(). A finger that
// is down belongs to the time before it, as with a paint.
bool BushuoActivity::handleForcedRefresh() {
  RenderLock lock;
  input_.painted(millis());
  return false;
}

void BushuoActivity::startController() {
  const bool started = content_.start();
  review_.emplace(content_.view(), content_.queues());
  review_->useSessionUi(resume);
  if (!started) {
    startupFailed(bushuo::LoadIssue::Allocation);
    return;
  }
  review_->painted(review_->generation());
  startup_ = Startup::Verify;
  phaseAt_ = millis();
}

void BushuoActivity::startupFailed(bushuo::LoadIssue issue) {
  renderer.unbindCandidateFonts(this);
  bodyFont_.reset();
  cardFont_.reset();
  review_->loadFailed(review_->loadAttempt(), issue);
  content_.stop();
  startup_ = Startup::Complete;
  requestUpdate();
}

void BushuoActivity::advanceStartup() {
  if (startup_ == Startup::Verify) {
    for (unsigned step = 0; step < verifyStepsPerLoop; ++step) {
      const auto result = content_.step();
      if (result == bushuo::NativeContent::Result::Loading) continue;
      if (result == bushuo::NativeContent::Result::Failed) {
        startupFailed(bushuo::LoadIssue::Asset);
        return;
      }
      logPhase("pack_to_verified", phaseAt_);
      startup_ = Startup::CardFont;
      phaseAt_ = millis();
      if (phaseAt_ - enteredAt_ >= slowCheckMs) requestUpdate();
      break;
    }
    return;
  }

  const bool card = startup_ == Startup::CardFont;
  auto& font = card ? cardFont_ : bodyFont_;
  const auto& verifier = card ? cardVerifier_ : bodyVerifier_;
  font = makeUniqueNoThrow<SdCardFont>();
  if (!font) {
    startupFailed(bushuo::LoadIssue::Allocation);
    return;
  }
  if (!font->loadChecked(verifier.expected.path, &bushuo::NativeContent::verifyFont, &verifier) ||
      (!card && !renderer.bindCandidateFonts(this, cardId, *cardFont_, bodyId, *bodyFont_))) {
    fontFailure_ = true;
    startupFailed(bushuo::LoadIssue::Asset);
    return;
  }

  if (card) {
    startup_ = Startup::BodyFont;
    return;
  }
  logPhase("fonts_to_bound", phaseAt_);
  review_->loaded(review_->loadAttempt());
  if (review_->screen() != Screen::Home) {
    startupFailed(review_->loadIssue());
    return;
  }
  startup_ = Startup::Complete;
  requestUpdate();
}

void BushuoActivity::publishControls(UiScreen& screen, void* user) {
  auto& self = *static_cast<BushuoActivity*>(user);
  for (size_t i = 0; i < self.review_->actionCount(); ++i) {
    const auto action = *self.review_->actionAt(i);
    if (!self.review_->actionEnabled(action)) continue;
    const auto box = self.layout_.buttons[i];
    const freeink::ui::Rect target{static_cast<int16_t>(box.x), static_cast<int16_t>(box.y),
                                   static_cast<int16_t>(box.width), static_cast<int16_t>(box.height)};
    screen.frame().hit(target, studyControl, static_cast<int16_t>(action), freeink::ui::InputTouch);
  }
}

void BushuoActivity::onControl(const freeink::ui::ActionEvent& event, void* user) {
  auto& self = *static_cast<BushuoActivity*>(user);
  self.app.clearTapFlash();
  self.review_->tap(static_cast<Action>(event.value));
}

void BushuoActivity::leave() {
  releaseContent();
  exit_ = Exit::AwaitRelease;
  exitPainted_ = false;
}

bool BushuoActivity::screenShown() const {
  if (exit_ != Exit::None) return exit_ == Exit::Retry && exitPainted_;
  return review_ ? review_->paintedCurrent() : loadingPainted_;
}

void BushuoActivity::study(bushuo::StudyInput::Event event, int x, int y) {
  const Screen before = review_->screen();
  const uint64_t generation = review_->generation();
  const unsigned long actionAt = millis();
  if (event == bushuo::StudyInput::Event::Tap) {
    freeink::ui::InputSnapshot tap{};
    tap.touchReleased = true;
    tap.touchX = static_cast<int16_t>(x);
    tap.touchY = static_cast<int16_t>(y);
    route(tap);
  } else if (event == bushuo::StudyInput::Event::Back) {
    review_->goBack();
  }
  if (before == Screen::Home && review_->screen() != Screen::Home) touchNoticeSeen = true;

  if (review_->screen() == Screen::Apps) {
    leave();
  } else if (review_->screen() == Screen::Loading) {
    if (before != Screen::Loading) {
      start();
      requestUpdate();
    } else {
      advanceStartup();
    }
  } else if (generation != review_->generation()) {
    closeRouting();
    if (before != Screen::Question && review_->screen() == Screen::Question && !firstCardPainted_)
      firstCardAt_ = actionAt;
    requestUpdate();
  }
}

void BushuoActivity::loop() {
  bool goToApps = false;
  {
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock()) return;
    if (screenVisit_ != activityManager.visit() || paintedOrientation_ != renderer.getOrientation()) {
      closeRouting();
      requestUpdate();
      return;
    }

    if (exit_ == Exit::Requested) {
      // Still here after goToApps: neither Apps nor Home could be allocated.
      exit_ = Exit::Retry;
      if (!exitPainted_) requestUpdate();
    }
    const auto sample = mappedInput.touchSample();
    const auto event = input_.take(sample, screenShown(), routingReady());
    const bool back = event == bushuo::StudyInput::Event::Back;
    if (exit_ == Exit::Retry) {
      if (back) exit_ = Exit::AwaitRelease;
    } else if (exit_ == Exit::None && review_) {
      study(event, sample.x, sample.y);
    } else if (exit_ == Exit::None && startup_ == Startup::AwaitPaint && loadingPainted_) {
      if (back)
        leave();
      else
        startController();
    }
    // The next screen reads fingers and Power clicks by its own rules.
    if (exit_ == Exit::AwaitRelease && !sample.contact && !mappedInput.isPowerConfirmPending()) {
      exit_ = Exit::Requested;
      goToApps = true;
    }
  }
  if (goToApps) activityManager.goToApps(AppId::Bushuo);
}

bool BushuoActivity::prepareHanzi() {
  if (cardLines_.count && cardBox_ == layout_.card) return true;
  auto& reading = content_.readingLayout();
  layoutScreen_.reset();
  cardLines_.count = 0;
  const auto* text = text_.hanzi.data();
  const bushuo::ReadingViewport viewport{layout_.card.width, layout_.card.height};
  for (const int id : {cardId, bodyId}) {
    auto& font = id == cardId ? *cardFont_ : *bodyFont_;
    if (font.prewarm(text, 1, false, false, false) != 0) return false;
    const auto result = reading.build(text, {}, {}, viewport, *font.getEpdFont());
    if (result == ReadingLayout::Result::Invalid) return false;
    if (result == ReadingLayout::Result::Ready && reading.pageCount() == 1) {
      const auto page = reading.page(0);
      if (page.lines.size() > cardLines_.lines.size()) return false;
      std::copy(page.lines.begin(), page.lines.end(), cardLines_.lines.begin());
      cardLines_.count = page.lines.size();
      cardLines_.font = id;
      break;
    }
  }
  cardBox_ = layout_.card;
  return true;
}

std::string_view BushuoActivity::pageSource(Screen screen, ReadingLayout::Part part) const {
  if (part == ReadingLayout::Part::English) return text_.meaning.data();
  if (part == ReadingLayout::Part::Pinyin) return text_.pinyin.data();
  if (screen == Screen::Answer) return answer_.data();
  if (screen == Screen::Note) return text_.note.data();
  return text_.hanzi.data();
}

bool BushuoActivity::warmBody(Screen screen) {
  auto& reading = content_.readingLayout();
  const auto page = reading.page(screen == Screen::ReadList ? 0 : review_->page());
  const bool card = isStudy(screen) && cardLines_.count && cardLines_.font == bodyId;
  // One bitmap prewarm owns the complete working set when Hanzi needed the body face.
  const char* body = nullptr;
  if (screen != Screen::Question && readingFits_) {
    if (page.lines.empty()) return false;
    body = reading.copy(pageSource(screen, page.part).substr(page.start, page.lines.back().end - page.start));
  }
  const char* strings[2]{};
  size_t count = 0;
  if (card) strings[count++] = text_.hanzi.data();
  if (body) strings[count++] = body;
  const auto getText = [](const void* data, uint32_t index) { return static_cast<const char* const*>(data)[index]; };
  return count == 0 || bodyFont_->prewarm(getText, strings, count, 1, false, false, false) == 0;
}

bool BushuoActivity::prepareText(Screen screen) {
  const auto example = review_->example();
  const auto id = example ? example : review_->card();
  if (!id) return true;
  if (!cardFont_ || !bodyFont_) return false;
  if (textId_ != id || textIsExample_ != static_cast<bool>(example)) {
    if (!content_.read(*id, static_cast<bool>(example), text_)) return false;
    textId_ = id;
    textIsExample_ = static_cast<bool>(example);
    layoutScreen_.reset();
    cardLines_.count = 0;
  }
  if (isStudy(screen)) {
    if (!prepareHanzi()) return false;
    if (screen == Screen::Question) return warmBody(screen);
  } else if (!hasPager(screen) && screen != Screen::Note) {
    return true;
  }

  auto& reading = content_.readingLayout();
  auto box = layout_.text;
  box.y += indicatorHeight;
  box.height -= indicatorHeight;
  if (layoutScreen_ != screen || textBox_ != box) {
    const bool help = screen == Screen::ReadHelp;
    const bool answer = screen == Screen::Answer;
    size_t boundary = 0;
    if (answer) {
      boundary = std::strlen(text_.pinyin.data());
      std::memcpy(answer_.data(), text_.pinyin.data(), boundary);
      const size_t bytes = std::strlen(text_.meaning.data());
      std::memcpy(answer_.data() + boundary, text_.meaning.data(), bytes + 1);
    }
    const auto first = pageSource(screen, help ? ReadingLayout::Part::Pinyin : ReadingLayout::Part::Text);
    const auto second = help ? pageSource(screen, ReadingLayout::Part::English) : std::string_view{};
    const char* strings[]{first.data(), second.data()};
    const auto getText = [](const void* data, uint32_t index) { return static_cast<const char* const*>(data)[index]; };
    if (bodyFont_->prewarm(getText, strings, help ? 2 : 1, 1, true, false, false) != 0) return false;
    const auto result = reading.build(first, second, help || answer ? text_.pinyinBreaks : "", {box.width, box.height},
                                      *bodyFont_->getEpdFont(), boundary);
    if (result == ReadingLayout::Result::Invalid) return false;
    readingFits_ = result == ReadingLayout::Result::Ready;
    layoutScreen_ = screen;
    textBox_ = box;
  }
  const auto pages = readingFits_ ? reading.pageCount() : 1;
  if (screen == Screen::Answer)
    review_->setAnswerPages(pages);
  else if (screen != Screen::ReadList)
    content_.setReadingPageCount(*id, screen, pages);
  review_->clampLayoutPage();
  return warmBody(screen);
}

void BushuoActivity::drawUi(int font, Box box, const char* text, bool black, bool centered) const {
  const auto fits = [&](int id) {
    return renderer.getTextWidth(id, text) <= box.width && renderer.getLineHeight(id) <= box.height;
  };
  const auto draw = [&](int id, const char* value) {
    const int x = centered ? std::max(0, (box.width - renderer.getTextWidth(id, value)) / 2) : 0;
    renderer.drawText(id, box.x + x, box.y + (box.height - renderer.getLineHeight(id)) / 2, value, black);
  };
  if (fits(font)) return draw(font, text);
  // The owner can replace the UI fonts with larger ones. A control or a recovery
  // message then uses the small font, shortened if needed, and is never left blank.
  if (fits(statusFont)) return draw(statusFont, text);
  draw(statusFont, renderer.truncatedText(statusFont, text, box.width).c_str());
}

void BushuoActivity::drawLines(int font, Box bounds, std::string_view text, std::span<const ReadingLayout::Line> lines,
                               size_t start) {
  const int ascender = renderer.getFontAscenderSize(font);
  int y = bounds.y;
  for (const auto& line : lines) {
    auto span = text.substr(start, line.end - start);
    while (!span.empty() && span.front() == ' ') span.remove_prefix(1);
    while (!span.empty() && span.back() == ' ') span.remove_suffix(1);
    const int x = bounds.x + (bounds.width - line.width) / 2 - line.left;
    renderer.drawText(font, x, y + line.ascent - ascender, content_.readingLayout().copy(span));
    y += line.height;
    start = line.end;
  }
}

void BushuoActivity::drawScreenText(Screen screen) {
  const auto box = layout_.text;
  if (isStudy(screen)) {
    drawUi(uiFont, layout_.prompt,
           screen == Screen::Answer                 ? tr(STR_BUSHUO_ASSESS)
           : review_->track() == Track::Recognition ? tr(STR_BUSHUO_PROMPT_RECOGNITION)
                                                    : tr(STR_BUSHUO_PROMPT_PRONUNCIATION),
           true, true);
    if (cardLines_.count)
      drawLines(cardLines_.font, layout_.card, text_.hanzi.data(), {cardLines_.lines.data(), cardLines_.count});
    else
      drawUi(statusFont, layout_.card, tr(STR_BUSHUO_READING_NO_FIT), true, true);
    if (screen == Screen::Question) return;
  }

  if (isStudy(screen) || hasPager(screen) || screen == Screen::Note) {
    if (screen == Screen::ReadList && !review_->example()) {
      drawUi(uiFont, box, tr(STR_BUSHUO_EMPTY), true, true);
      return;
    }
    if (!readingFits_) {
      drawUi(statusFont, box, tr(STR_BUSHUO_READING_NO_FIT), true, true);
      return;
    }
    const auto page = content_.readingLayout().page(screen == Screen::ReadList ? 0 : review_->page());
    char indicator[48] = {};
    if (screen == Screen::ReadList) {
      std::snprintf(indicator, sizeof(indicator), tr(STR_BUSHUO_PAGE), review_->exampleNumber(),
                    bushuo::candidate::exampleCount);
    } else if (screen == Screen::ReadHelp) {
      std::snprintf(indicator, sizeof(indicator), tr(STR_BUSHUO_HELP_PAGE),
                    page.part == ReadingLayout::Part::Pinyin ? tr(STR_BUSHUO_PINYIN) : tr(STR_BUSHUO_ENGLISH),
                    review_->page() + 1, review_->visiblePageCount());
    } else if (review_->visiblePageCount() > 1) {
      std::snprintf(indicator, sizeof(indicator), tr(STR_BUSHUO_PAGE), review_->page() + 1,
                    review_->visiblePageCount());
    }
    drawUi(statusFont, {box.x, box.y, box.width, indicatorHeight}, indicator);
    drawLines(bodyId, textBox_, pageSource(screen, page.part), page.lines, page.start);
    return;
  }

  switch (screen) {
    case Screen::Home:
      if (!touchNoticeSeen) {
        const int middle = box.y + box.height / 2;
        drawUi(uiFont, {box.x, middle - bushuo::noticeLineHeight, box.width, bushuo::noticeLineHeight},
               tr(STR_BUSHUO_TOUCH_NOTICE), true, true);
        drawUi(statusFont, {box.x, middle, box.width, bushuo::noticeLineHeight}, tr(STR_BUSHUO_SIDE_KEYS), true, true);
      }
      break;
    case Screen::About: {
      char count[64];
      const auto lines = bushuo::aboutCopy(count);
      const int fontHeight = renderer.getLineHeight(statusFont);
      const auto first = bushuo::aboutLineBox(box, fontHeight, 0);
      const auto last = bushuo::aboutLineBox(box, fontHeight, lines.size() - 1);
      const bool fits = first.height >= fontHeight && last.bottom() <= box.bottom() &&
                        std::all_of(lines.begin(), lines.end(), [&](const char* line) {
                          return renderer.getTextWidth(statusFont, line) <= box.width;
                        });
      if (!fits) {
        drawUi(statusFont, box, tr(STR_BUSHUO_READING_NO_FIT), true, true);
        break;
      }
      for (size_t i = 0; i < lines.size(); ++i) drawUi(statusFont, bushuo::aboutLineBox(box, fontHeight, i), lines[i]);
      break;
    }
    case Screen::Error: {
      const auto issue = review_->loadIssue();
      const char* message = issue == bushuo::LoadIssue::Allocation ? tr(STR_BUSHUO_MEMORY_ERROR)
                            : fontFailure_                         ? tr(STR_BUSHUO_FONT_ERROR)
                                                                   : tr(STR_BUSHUO_LOAD_ERROR);
      drawUi(statusFont, {box.x, box.y + 28, box.width, 35}, message, true, true);
      break;
    }
    case Screen::PassEnd:
      drawUi(uiFont, box, tr(STR_BUSHUO_DONE), true, true);
      break;
    default:
      break;
  }
}

void BushuoActivity::drawControls() {
  const auto screen = review_->screen();
  for (size_t i = 0; i < review_->actionCount(); ++i) {
    const auto action = *review_->actionAt(i);
    const auto box = layout_.buttons[i];
    const bool enabled = review_->actionEnabled(action);
    if (!enabled && action == Action::PageNext && screen == Screen::ReadHelp) continue;
    if (screen == Screen::Note && review_->visiblePageCount() < 2) continue;
    const auto rating = ratingFor(action);
    const bool rated = rating != bushuo::Rating::None && rating == review_->selectedRating();
    const bool solid =
        enabled && (rated || action == Action::Resume || action == Action::Reveal || action == Action::ConfirmRating);
    if (solid)
      renderer.fillRect(box.x, box.y, box.width, box.height);
    else
      renderer.drawRect(box.x, box.y, box.width, box.height, enabled ? 2 : 1, true);
    const auto* hint = screen == Screen::Home ? bushuo::controlSubtitle(action) : nullptr;
    const bool nextIsEnglish =
        action == Action::PageNext && screen == Screen::ReadHelp && readingFits_ &&
        content_.readingLayout().helpForward(review_->page()) == ReadingLayout::HelpForward::English;
    const auto* label = bushuo::controlLabel(
        action, action == Action::Resume ? review_->resumeTrack() : review_->track(), nextIsEnglish);
    const auto labelBox = bushuo::controlLabelBox(box, hint != nullptr);
    drawUi(bushuo::compactControl(screen, action) ? statusFont : uiFont, labelBox, label, !solid, !hint);
    if (hint) drawUi(statusFont, bushuo::controlSubtitleBox(box), hint);
    // The selected rating is solid with an inset stroke, unlike Continue.
    if (rated) renderer.drawRect(box.x + 4, box.y + 4, box.width - 8, box.height - 8, false);
  }
}

void BushuoActivity::render(RenderLock&&) {
  const auto orientation = renderer.getOrientation();
  if (screenVisit_ != activityManager.visit() || paintedOrientation_ != orientation) {
    screenVisit_ = activityManager.visit();
    paintedOrientation_ = orientation;
    if (review_) review_->interruptSessionInput();
  }

  auto& theme = UITheme::getInstance();
  const auto header = theme.getHeaderRect(renderer);
  const auto safe = theme.getScreenSafeArea(renderer);
  const int top = std::max(safe.y, header.y + header.height) + 16;
  const Box bounds{safe.x + 20, top, safe.width - 40, safe.y + safe.height - top - 13};
  const bool landscape = safe.width > safe.height;

  if (exit_ != Exit::None || !review_ || review_->screen() == Screen::Loading) {
    renderer.clearScreen();
    GUI.drawHeader(renderer, header, tr(STR_BUSHUO_APP), nullptr, true);
    const auto* message = exit_ == Exit::Retry ? tr(STR_BUSHUO_EXIT_RETRY)
                          : startup_ == Startup::CardFont || startup_ == Startup::BodyFont
                              ? tr(STR_BUSHUO_PREPARE_FONTS)
                              : tr(STR_BUSHUO_LOADING);
    if (exit_ == Exit::None || exit_ == Exit::Retry) {
      drawUi(statusFont, {bounds.x, bounds.y + 24, bounds.width, 40}, message, true, true);
      drawUi(statusFont, {bounds.x, bounds.bottom() - 22, bounds.width, 22}, tr(STR_BUSHUO_BACK_HINT));
    }
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    input_.painted(millis());
    if (exit_ != Exit::None) {
      exitPainted_ = exit_ == Exit::Retry;
    } else if (!loadingPainted_) {
      loadingPainted_ = true;
      logPhase("entry_to_loading_painted", enteredAt_);
    } else if (review_) {
      review_->painted(review_->generation());
    }
    return;
  }

  auto screen = review_->screen();
  layout_ = bushuo::layoutStudy(bounds, landscape, screen, review_->actionCount());
  if (!prepareText(screen)) {
    renderer.unbindCandidateFonts(this);
    bodyFont_.reset();
    cardFont_.reset();
    textId_.reset();
    layoutScreen_.reset();
    fontFailure_ = false;
    review_->contentUnavailable();
    content_.stop();
    screen = review_->screen();
  }
  // Preparing text may add page controls or transition to Error.
  layout_ = bushuo::layoutStudy(bounds, landscape, screen, review_->actionCount());
  renderer.clearScreen();
  const auto* title = isStudy(screen)              ? trackName(review_->track())
                      : screen == Screen::ReadHelp ? tr(STR_BUSHUO_HELP)
                      : screen == Screen::About    ? tr(STR_BUSHUO_ABOUT)
                      : hasPager(screen)           ? tr(STR_BUSHUO_READ)
                                                   : tr(STR_BUSHUO_APP);
  GUI.drawHeader(renderer, header, title, nullptr, true);
  drawScreenText(screen);
  drawControls();
  renderUi();
  if (screen == Screen::Home || isStudy(screen) || hasPager(screen) || screen == Screen::Note)
    drawUi(statusFont, layout_.notice, bushuo::noticeCopy(screen));
  drawUi(statusFont, layout_.hint, tr(STR_BUSHUO_BACK_HINT));

  // Keep the reviewed card clear cadence until fast/clean refresh is proven on the physical panel.
  const bool clear = !homePainted_ || fastPaints_ >= 7 ||
                     (screen == Screen::Question && lastScreen_ != Screen::Question) ||
                     (screen == Screen::Error && lastScreen_ != Screen::Error);
  renderer.displayBuffer(clear ? HalDisplay::FULL_REFRESH : HalDisplay::FAST_REFRESH);
  fastPaints_ = clear ? 0 : fastPaints_ + 1;
  lastScreen_ = screen;
  input_.painted(millis());
  review_->painted(review_->generation());
  if (screen == Screen::Home && !homePainted_) {
    homePainted_ = true;
    logPhase("entry_to_home_painted", enteredAt_);
  }
  if (screen == Screen::Question && !firstCardPainted_) {
    firstCardPainted_ = true;
    logPhase("mode_to_first_card_painted", firstCardAt_);
    LOG_INF("BSH", "entry_to_first_card_painted %lums", millis() - enteredAt_);
  }
}
