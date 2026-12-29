#pragma once

#include <SdCardFont.h>

#include "BushuoContent.h"
#include "StudyInput.h"
#include "StudyLayout.h"
#include "activities/Activity.h"
#include "components/UiAppHost.h"

class BushuoActivity final : public Activity, private UiAppHost {
 public:
  BushuoActivity(GfxRenderer& renderer, MappedInputManager& input)
      : Activity("Bushuo", renderer, input), UiAppHost(renderer) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  void onExit() override;
  void prepareForSleep() override;
  bool handleForcedRefresh() override;

 private:
  enum class Startup { AwaitPaint, Verify, CardFont, BodyFont, Complete };
  // Leaving is decided once. Apps opens when no finger is down and no Power click
  // can still become a Confirm there. Retry follows only if it could not be allocated.
  enum class Exit { None, AwaitRelease, Requested, Retry };
  struct CardLines {
    std::array<bushuo::ReadingLayout::Line, 3> lines{};
    size_t count = 0;
    int font = 0;
  };

  void start();
  void releaseContent();
  void startController();
  void advanceStartup();
  void startupFailed(bushuo::LoadIssue issue);
  void logPhase(const char* phase, unsigned long since) const;
  void leave();
  bool screenShown() const;
  void study(bushuo::StudyInput::Event event, int x, int y);
  static void publishControls(UiScreen& screen, void* user);
  static void onControl(const freeink::ui::ActionEvent& event, void* user);

  bool prepareText(bushuo::Screen screen);
  bool prepareHanzi();
  std::string_view pageSource(bushuo::Screen screen, bushuo::ReadingLayout::Part part) const;
  bool warmBody(bushuo::Screen screen);
  void drawUi(int font, bushuo::Box box, const char* text, bool black = true, bool centered = false) const;
  void drawScreenText(bushuo::Screen screen);
  void drawLines(int font, bushuo::Box bounds, std::string_view text,
                 std::span<const bushuo::ReadingLayout::Line> lines, size_t start = 0);
  void drawControls();

  bushuo::NativeContent content_;
  bushuo::NativeContent::FontVerifier cardVerifier_{content_, bushuo::candidate::asset_card};
  bushuo::NativeContent::FontVerifier bodyVerifier_{content_, bushuo::candidate::asset_body};
  std::optional<bushuo::Review> review_;
  bushuo::StudyInput input_;
  std::unique_ptr<SdCardFont> cardFont_;
  std::unique_ptr<SdCardFont> bodyFont_;
  bushuo::NativeContent::Text text_;
  std::array<char, 161 + 257> answer_{};
  CardLines cardLines_;
  bushuo::StudyLayout layout_{};
  bushuo::Box textBox_{};
  bushuo::Box cardBox_{};
  std::optional<bushuo::Id> textId_;
  std::optional<bushuo::Screen> layoutScreen_;
  bool textIsExample_ = false;
  bool readingFits_ = false;
  Exit exit_ = Exit::None;
  bool exitPainted_ = false;
  bool loadingPainted_ = false;
  bool homePainted_ = false;
  bool firstCardPainted_ = false;
  bool fontFailure_ = false;
  unsigned fastPaints_ = 0;
  uint32_t screenVisit_ = 0;
  GfxRenderer::Orientation paintedOrientation_ = GfxRenderer::Portrait;
  bushuo::Screen lastScreen_ = bushuo::Screen::Apps;
  Startup startup_ = Startup::AwaitPaint;
  unsigned long enteredAt_ = 0;
  unsigned long phaseAt_ = 0;
  unsigned long firstCardAt_ = 0;
};
