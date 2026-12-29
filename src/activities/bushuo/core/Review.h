#pragma once

#include <initializer_list>
#include <string_view>

#include "Progress.h"

namespace bushuo {

enum class Screen {
  Loading,
  Home,
  Setup,
  DateConfirm,
  Question,
  Answer,
  Note,
  Saving,
  SaveError,
  PassEnd,
  ReadList,
  ReadText,
  ReadHelp,
  About,
  Error,
  Recovery,
  Apps
};

enum class Action {
  Recognition,
  Pronunciation,
  Read,
  About,
  Exit,
  Due,
  Practice,
  Back,
  Cancel,
  UseDate,
  Reveal,
  Skip,
  End,
  Again,
  Almost,
  GotIt,
  Note,
  NextCard,
  CheckRetry,
  ReturnHome,
  RepeatAgain,
  RetryLoad,
  StartNew,
  ReadOnlyRecognition,
  ReadOnlyPronunciation,
  Recovery,
  Resume,
  ConfirmRating,
  PagePrevious,
  PageNext,
  OpenExample,
  ShowHelp
};

struct Word {
  Id id;
  size_t notePages = 0;
};

struct Example {
  Id id;
  size_t textPages = 1;
  size_t helpPages = 1;
};

// A verified pack's editorial order and page counts. Runtime asset integrity
// and layout belong to the adapter. The controller stores no teaching text.
struct PackView {
  Id space;
  Digest manifest;
  std::span<const Word> words;
  std::span<const Example> examples;
  size_t aboutPages = 1;
};

struct SessionBookmark {
  Id space{};
  std::optional<Id> item;
  Track track = Track::Recognition;
  bool matches(const PackView& pack) const;
};

enum class LoadIssue { None, Asset, Allocation, ProgressUnavailable, Capacity };

constexpr std::string_view uncertainRatingMessage = "Couldn’t verify this rating. It may already be saved.";

class Review {
 public:
#ifndef BUSHUO_ENABLED
  Review(ProgressStorage& storage, const PackView& pack);
#endif
  // Session-only construction has no persistent storage object or save path.
  Review(const PackView& pack, std::span<Id> sessionQueues);
  void contentUnavailable();

  void loaded(uint64_t attempt);
  void loadFailed(uint64_t attempt, LoadIssue issue);
  void setClock(std::optional<CivilDate> date);
  void painted(uint64_t generation);
  // Both act only on the painted screen. The adapter owns touch handling.
  bool tap(Action action);
  void goBack() {
    if (paintedCurrent()) back();
  }
  bool actionEnabled(Action action) const;
  bool paintedCurrent() const { return painted_ == generation_; }
  void stepSave();
  void suspend();

  Screen screen() const { return screen_; }
  uint64_t loadAttempt() const { return loadAttempt_; }
  uint64_t generation() const { return generation_; }
  size_t actionCount() const { return actionCount_; }
  std::optional<Action> actionAt(size_t index) const {
    return index < actionCount_ ? std::optional{actions_[index]} : std::nullopt;
  }
  size_t page() const { return page_; }
#ifdef BUSHUO_ENABLED
  void useSessionUi(SessionBookmark& bookmark) { bookmark_ = &bookmark; }
  void interruptSessionInput();
  Rating selectedRating() const { return selectedRating_; }
  Track resumeTrack() const { return bookmark_->track; }
  size_t visiblePageCount() const { return pageCount(); }
  size_t exampleNumber() const { return examplePosition_ + 1; }
  void setAnswerPages(size_t pages);
  // The native adapter can repaginate while this screen is already open.
  void clampLayoutPage() {
    const auto pages = pageCount();
    if (pages != 0 && page_ >= pages) {
      page_ = pages - 1;
      ++generation_;
    }
  }
#endif
  std::optional<Id> card() const;
  std::optional<Id> example() const;
  bool answersVisible() const;
  Track track() const { return track_; }
  Day displayedDay() const { return proposedDay_; }
  Day passDay() const { return passDay_; }
  bool reviewAvailable() const;
  bool saveUncertain() const { return progress_ && progress_->saving() == Saving::Uncertain; }
  const Snapshot& visibleSnapshot() const;
  Issue storageIssue() const { return progress_ ? progress_->issue() : Issue::None; }
  LoadIssue loadIssue() const { return issue_; }
  Access access() const { return progress_ ? progress_->access() : Access::ReadOnly; }

 private:
  void transition(Screen screen, bool paint = true);
  void choices(std::initializer_list<Action> values);
  void add(Action action);
  void turnPage(int step);
  void perform(Action action);
  void back();
  void setup();
  void startPass(Day day);
  void repeatAgain();
  void advance();
  void abandon(Screen screen);
  void rate(Rating rating);
  void handleSave(Saving state);
#ifdef BUSHUO_ENABLED
  void answerChoices();
  void sessionAction(Action action);
  SessionBookmark* bookmark_ = nullptr;
  Rating selectedRating_ = Rating::None;
  size_t answerPages_ = 1;
#endif
  void error(LoadIssue issue, Screen parent);
  size_t pageCount() const;

  const PackView& pack_;
  bool ratingsAvailable() const;
#ifdef BUSHUO_ENABLED
  // Only the host build can construct or own a persistence controller.
  static constexpr Progress* progress_ = nullptr;
#else
  std::optional<Progress> progress_;
#endif
  bool sessionQueuesReady_ = true;
  Pass editorial_;
  Pass pass_;
  Pass again_;
  Screen screen_ = Screen::Loading;
  Screen errorParent_ = Screen::Apps;
  Screen recoveryParent_ = Screen::Error;
  LoadIssue issue_ = LoadIssue::None;
  uint64_t generation_ = 1;
  uint64_t loadAttempt_ = 1;
  uint64_t painted_ = 0;
  std::array<Action, 8> actions_{};
  size_t actionCount_ = 0;
  size_t page_ = 0;
  size_t chinesePage_ = 0;
  size_t position_ = 0;
  size_t examplePosition_ = 0;
  Track track_ = Track::Recognition;
  Rating pending_ = Rating::None;
  Day clockDay_ = noDay;
  Day proposedDay_ = noDay;
  Day passDay_ = noDay;
  bool forceReadOnly_ = false;
  bool packReady_ = false;
};

}  // namespace bushuo
