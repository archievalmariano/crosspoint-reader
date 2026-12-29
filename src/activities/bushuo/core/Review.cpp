#include "Review.h"

#include <algorithm>

namespace bushuo {

#ifndef BUSHUO_ENABLED
Review::Review(ProgressStorage& storage, const PackView& pack)
    : pack_(pack), progress_(std::in_place, storage, pack.space, pack.manifest) {}
#endif

Review::Review(const PackView& pack, std::span<Id> sessionQueues) : pack_(pack) {
  const size_t n = pack.words.size();
  sessionQueuesReady_ = n != 0 && n <= maxWords && sessionQueues.size() == 3 * n &&
                        editorial_.borrow(sessionQueues.first(n)) && pass_.borrow(sessionQueues.subspan(n, n)) &&
                        again_.borrow(sessionQueues.last(n));
}

const Snapshot& Review::visibleSnapshot() const {
  static const Snapshot empty;
  return progress_ ? progress_->visibleSnapshot() : empty;
}

bool Review::ratingsAvailable() const { return !forceReadOnly_ && (!progress_ || progress_->canSave()); }

void Review::contentUnavailable() {
  if (progress_) progress_->interrupt();
  packReady_ = false;
  abandon(Screen::Error);
  issue_ = LoadIssue::Asset;
  errorParent_ = Screen::Apps;
}

void Review::loaded(uint64_t attempt) {
  if (screen_ != Screen::Loading || attempt != loadAttempt_) return;
  if (pack_.words.empty() || pack_.words.size() > maxWords || pack_.examples.size() > 64 || pack_.aboutPages == 0 ||
      std::any_of(pack_.examples.begin(), pack_.examples.end(),
                  [](const Example& example) { return example.textPages == 0 || example.helpPages == 0; })) {
    loadFailed(attempt, LoadIssue::Asset);
    return;
  }
  const size_t count = pack_.words.size();
  if (!sessionQueuesReady_ || !editorial_.prepare(count) || !pass_.prepare(count) || !again_.prepare(count)) {
    loadFailed(attempt, LoadIssue::Allocation);
    return;
  }
  editorial_.clear();
  for (const auto& word : pack_.words) {
    if (std::find(editorial_.begin(), editorial_.end(), word.id) != editorial_.end()) {
      loadFailed(attempt, LoadIssue::Asset);
      return;
    }
    if (!editorial_.append(word.id)) {
      loadFailed(attempt, LoadIssue::Allocation);
      return;
    }
  }
  if (!progress_) {
    packReady_ = true;
    transition(Screen::Home);
    return;
  }
  progress_->open();
  if (progress_->issue() == Issue::Allocation) {
    loadFailed(attempt, LoadIssue::Allocation);
    return;
  }
  packReady_ = true;
  forceReadOnly_ = false;
  if (progress_->access() == Access::Writable) {
    transition(Screen::Home);
  } else {
    error(progress_->access() == Access::NeedsStart ? LoadIssue::None : LoadIssue::ProgressUnavailable, Screen::Apps);
  }
}

void Review::loadFailed(uint64_t attempt, LoadIssue issue) {
  if (screen_ != Screen::Loading || attempt != loadAttempt_) return;
  packReady_ = false;
  if (progress_) {
    Pass().swap(editorial_);
    Pass().swap(pass_);
    Pass().swap(again_);
  }
  error(issue, Screen::Apps);
}

void Review::setClock(std::optional<CivilDate> date) { clockDay_ = date ? studyDay(*date) : noDay; }

#ifdef BUSHUO_ENABLED
bool SessionBookmark::matches(const PackView& pack) const {
  return item && space == pack.space &&
         std::any_of(pack.words.begin(), pack.words.end(), [this](const Word& word) { return word.id == *item; });
}

void Review::interruptSessionInput() {
  if (screen_ == Screen::Answer) selectedRating_ = Rating::None;
  ++generation_;
}

void Review::answerChoices() {
  choices({Action::Again, Action::Almost, Action::GotIt, Action::ConfirmRating});
  const auto word = std::find_if(pack_.words.begin(), pack_.words.end(),
                                 [&](const Word& entry) { return entry.id == pass_[position_]; });
  if (word != pack_.words.end() && word->notePages != 0) add(Action::Note);
  add(Action::Skip);
  if (answerPages_ > 1) {
    add(Action::PagePrevious);
    add(Action::PageNext);
  }
}

void Review::setAnswerPages(size_t pages) {
  if (screen_ != Screen::Answer || pages == 0 || answerPages_ == pages) return;
  answerPages_ = pages;
  page_ = std::min(page_, pages - 1);
  answerChoices();
  ++generation_;
}

void Review::sessionAction(Action action) {
  if (action == Action::ConfirmRating) {
    if (selectedRating_ != Rating::None) rate(selectedRating_);
    return;
  }
  if (!bookmark_->matches(pack_)) return;
  track_ = bookmark_->track;
  startPass(noDay);
  if (screen_ != Screen::Question) return;
  const auto item = std::find(pass_.begin(), pass_.end(), *bookmark_->item);
  if (item != pass_.end()) position_ = static_cast<size_t>(item - pass_.begin());
}
#endif

bool Review::tap(Action action) {
  const auto end = actions_.begin() + actionCount_;
  if (!paintedCurrent() || !actionEnabled(action) || std::find(actions_.begin(), end, action) == end) return false;
  perform(action);
  return true;
}

bool Review::actionEnabled(Action action) const {
  switch (action) {
#ifdef BUSHUO_ENABLED
    case Action::ConfirmRating:
      return selectedRating_ != Rating::None;
#endif
    case Action::PagePrevious:
      return screen_ == Screen::ReadList ? examplePosition_ != 0 : page_ != 0;
    case Action::PageNext:
      return screen_ == Screen::ReadList ? examplePosition_ + 1 < pack_.examples.size() : page_ + 1 < pageCount();
    default:
      return true;
  }
}

void Review::turnPage(int step) {
  auto& index = screen_ == Screen::ReadList ? examplePosition_ : page_;
  index = static_cast<size_t>(static_cast<int>(index) + step);
  ++generation_;
}

void Review::painted(uint64_t generation) {
  if (generation != generation_) return;
  painted_ = generation;
#ifdef BUSHUO_ENABLED
  if (bookmark_ && screen_ == Screen::Question) *bookmark_ = {pack_.space, card(), track_};
#endif
}

void Review::stepSave() {
  if (progress_ && screen_ == Screen::Saving) handleSave(progress_->step());
}

void Review::suspend() {
  if (progress_) progress_->interrupt();
  abandon(Screen::Apps);
}

std::optional<Id> Review::card() const {
  if (screen_ != Screen::Question && screen_ != Screen::Answer && screen_ != Screen::Note &&
      screen_ != Screen::Saving && screen_ != Screen::SaveError)
    return std::nullopt;
  return position_ < pass_.size() ? std::optional{pass_[position_]} : std::nullopt;
}

std::optional<Id> Review::example() const {
  if ((screen_ == Screen::ReadList || screen_ == Screen::ReadText || screen_ == Screen::ReadHelp) &&
      examplePosition_ < pack_.examples.size())
    return pack_.examples[examplePosition_].id;
  return std::nullopt;
}

bool Review::answersVisible() const {
  return screen_ == Screen::Answer || screen_ == Screen::Saving || screen_ == Screen::SaveError;
}

bool Review::reviewAvailable() const {
  return progress_ && ratingsAvailable() && proposedDay_ != noDay &&
         proposedDay_ >= progress_->visibleSnapshot().highest;
}

void Review::choices(std::initializer_list<Action> values) {
  actionCount_ = 0;
  for (const auto choice : values) add(choice);
}

void Review::add(Action action) { actions_[actionCount_++] = action; }

void Review::transition(Screen screen, bool paint) {
  screen_ = screen;
  choices({});
  page_ = 0;
  if (paint) ++generation_;

  switch (screen) {
    case Screen::Loading:
    case Screen::Saving:
    case Screen::Apps:
      break;
    case Screen::About:
      if (pack_.aboutPages > 1) choices({Action::PagePrevious, Action::PageNext});
      break;
    case Screen::Note:
    case Screen::Recovery:
    case Screen::ReadHelp:
      choices({Action::PagePrevious, Action::PageNext});
      break;
    case Screen::ReadText:
      choices({Action::PagePrevious, Action::PageNext, Action::ShowHelp});
      break;
    case Screen::Home:
#ifdef BUSHUO_ENABLED
      if (bookmark_) {
        if (bookmark_->matches(pack_)) add(Action::Resume);
        for (auto action : {Action::Recognition, Action::Pronunciation, Action::Read, Action::About}) add(action);
        break;
      }
#endif
      choices({Action::Recognition, Action::Pronunciation, Action::Read, Action::About, Action::Exit});
      break;
    case Screen::Setup:
      if (reviewAvailable()) add(Action::Due);
      add(Action::Practice);
      add(Action::Back);
      break;
    case Screen::DateConfirm:
      choices({Action::Cancel, Action::UseDate});
      break;
    case Screen::Question:
#ifdef BUSHUO_ENABLED
      if (bookmark_) {
        choices({Action::Reveal, Action::Skip});
        break;
      }
#endif
      choices({Action::Reveal, ratingsAvailable() ? Action::Skip : Action::NextCard, Action::End});
      break;
    case Screen::Answer: {
#ifdef BUSHUO_ENABLED
      if (bookmark_) {
        selectedRating_ = Rating::None;
        answerPages_ = 1;
        answerChoices();
        break;
      }
#endif
      const bool writable = ratingsAvailable();
      if (writable) choices({Action::Again, Action::Almost, Action::GotIt});
      const auto word = std::find_if(pack_.words.begin(), pack_.words.end(),
                                     [&](const Word& entry) { return entry.id == pass_[position_]; });
      if (word != pack_.words.end() && word->notePages != 0) add(Action::Note);
      add(writable ? Action::Skip : Action::NextCard);
      add(Action::End);
      break;
    }
    case Screen::SaveError:
      choices({Action::CheckRetry, Action::ReturnHome});
      break;
    case Screen::PassEnd:
      if (!again_.empty() && ratingsAvailable()) add(Action::RepeatAgain);
      add(Action::Practice);
      add(Action::ReturnHome);
      break;
    case Screen::ReadList:
      if (!pack_.examples.empty()) choices({Action::PagePrevious, Action::OpenExample, Action::PageNext});
      break;
    case Screen::Error:
      if (!packReady_) {
        choices({Action::RetryLoad, Action::Exit});
      } else {
        if (access() == Access::NeedsStart) add(Action::StartNew);
        add(Action::ReadOnlyRecognition);
        add(Action::ReadOnlyPronunciation);
        add(Action::Read);
        if (access() != Access::NeedsStart) add(Action::Recovery);
        add(Action::Exit);
      }
      break;
  }
}

size_t Review::pageCount() const {
  switch (screen_) {
#ifdef BUSHUO_ENABLED
    case Screen::Answer:
      return bookmark_ ? answerPages_ : 0;
#endif
    case Screen::Note: {
      const auto word = std::find_if(pack_.words.begin(), pack_.words.end(),
                                     [&](const Word& entry) { return entry.id == pass_[position_]; });
      return word->notePages;
    }
    case Screen::ReadText:
      return pack_.examples[examplePosition_].textPages;
    case Screen::ReadHelp:
      return pack_.examples[examplePosition_].helpPages;
    case Screen::About:
      return pack_.aboutPages;
    case Screen::Recovery:
      return 2;
    default:
      return 0;
  }
}

void Review::perform(Action action) {
  switch (action) {
    case Action::Recognition:
    case Action::Pronunciation:
      track_ = action == Action::Recognition ? Track::Recognition : Track::Pronunciation;
#ifdef BUSHUO_ENABLED
      if (bookmark_) {
        startPass(noDay);
        break;
      }
#endif
      setup();
      break;
    case Action::Resume:
    case Action::ConfirmRating:
#ifdef BUSHUO_ENABLED
      if (bookmark_) sessionAction(action);
#endif
      break;
    case Action::PagePrevious:
      turnPage(-1);
      break;
    case Action::PageNext:
      turnPage(1);
      break;
    case Action::OpenExample:
      transition(Screen::ReadText);
      break;
    case Action::ShowHelp:
      chinesePage_ = page_;
      transition(Screen::ReadHelp);
      break;
    case Action::Read:
      examplePosition_ = 0;
      transition(Screen::ReadList);
      break;
    case Action::About:
      transition(Screen::About);
      break;
    case Action::Exit:
      suspend();
      break;
    case Action::Due: {
      if (!reviewAvailable()) break;
      const Day prior = visibleSnapshot().highest;
      if (prior != noDay && proposedDay_ - prior > 366) {
        transition(Screen::DateConfirm);
      } else {
        startPass(proposedDay_);
      }
      break;
    }
    case Action::Practice:
      startPass(noDay);
      break;
    case Action::Cancel:
      transition(Screen::Setup);
      break;
    case Action::UseDate:
      if (reviewAvailable()) startPass(proposedDay_);
      break;
    case Action::Reveal:
      transition(Screen::Answer);
      break;
    case Action::Skip:
    case Action::NextCard:
      advance();
      break;
    case Action::End:
    case Action::Back:
    case Action::ReturnHome:
      abandon(Screen::Home);
      break;
    case Action::Again:
    case Action::Almost:
    case Action::GotIt: {
      const auto rating = action == Action::Again    ? Rating::Again
                          : action == Action::Almost ? Rating::Almost
                                                     : Rating::GotIt;
#ifdef BUSHUO_ENABLED
      if (bookmark_) {
        if (selectedRating_ != rating) ++generation_;
        selectedRating_ = rating;
        break;
      }
#endif
      rate(rating);
      break;
    }
    case Action::Note:
      transition(Screen::Note);
      break;
    case Action::CheckRetry:
      if (progress_) handleSave(progress_->reconcile());
      break;
    case Action::RepeatAgain:
      repeatAgain();
      break;
    case Action::RetryLoad:
      ++loadAttempt_;
      transition(Screen::Loading);
      break;
    case Action::StartNew:
      if (progress_ && progress_->startNew()) transition(Screen::Home);
      break;
    case Action::ReadOnlyRecognition:
    case Action::ReadOnlyPronunciation:
      track_ = action == Action::ReadOnlyRecognition ? Track::Recognition : Track::Pronunciation;
      forceReadOnly_ = true;
      startPass(noDay);
      break;
    case Action::Recovery:
      recoveryParent_ = screen_;
      transition(Screen::Recovery);
      break;
  }
}

void Review::back() {
  switch (screen_) {
    case Screen::Loading:
    case Screen::Home:
      suspend();
      break;
    case Screen::Setup:
    case Screen::PassEnd:
    case Screen::ReadList:
    case Screen::About:
    case Screen::SaveError:
      abandon(Screen::Home);
      break;
    case Screen::DateConfirm:
      transition(Screen::Setup);
      break;
    case Screen::Question:
      proposedDay_ = clockDay_;
#ifdef BUSHUO_ENABLED
      if (bookmark_) {
        abandon(Screen::Home);
        break;
      }
#endif
      abandon(Screen::Setup);
      break;
    case Screen::Answer:
      transition(Screen::Question);
      break;
    case Screen::Note:
      transition(Screen::Answer);
      break;
    case Screen::ReadText:
      transition(Screen::ReadList);
      break;
    case Screen::ReadHelp:
      transition(Screen::ReadText);
      if (pageCount() != 0) page_ = std::min(chinesePage_, pageCount() - 1);
      break;
    case Screen::Error:
      abandon(errorParent_);
      break;
    case Screen::Recovery:
      transition(recoveryParent_);
      break;
    case Screen::Saving:
    case Screen::Apps:
      break;
  }
}

void Review::setup() {
  proposedDay_ = clockDay_;
  transition(Screen::Setup);
}

void Review::startPass(Day day) {
  if (!makePass(visibleSnapshot(), editorial_.view(), track_, day, pass_)) {
    error(LoadIssue::Allocation, Screen::Home);
    return;
  }
  passDay_ = day;
  again_.clear();
  position_ = 0;
  transition(pass_.empty() ? Screen::PassEnd : Screen::Question);
}

void Review::repeatAgain() {
  if (!pass_.assign(again_.view())) {
    error(LoadIssue::Capacity, Screen::Home);
    return;
  }
  again_.clear();
  position_ = 0;
  transition(Screen::Question);
}

void Review::advance() {
  ++position_;
#ifdef BUSHUO_ENABLED
  if (bookmark_ && position_ == pass_.size()) *bookmark_ = {pack_.space, {}, track_};
#endif
  transition(position_ == pass_.size() ? Screen::PassEnd : Screen::Question);
}

void Review::abandon(Screen screen) {
  pass_.clear();
  again_.clear();
  position_ = 0;
  pending_ = Rating::None;
  transition(screen);
}

void Review::rate(Rating rating) {
  if (!ratingsAvailable()) return;
  if (!progress_) {
    if (rating == Rating::Again && !again_.append(pass_[position_])) {
      error(LoadIssue::Capacity, Screen::Home);
      return;
    }
    advance();
    return;
  }
  const auto result = progress_->save(pass_[position_], track_, rating, passDay_);
  if (result != AssessResult::Applied) {
    LoadIssue issue = LoadIssue::ProgressUnavailable;
    if (result == AssessResult::Capacity) issue = LoadIssue::Capacity;
    if (result == AssessResult::Allocation) issue = LoadIssue::Allocation;
    error(issue, Screen::Home);
    return;
  }
  pending_ = rating;
  transition(Screen::Saving, false);
}

void Review::handleSave(Saving state) {
  switch (state) {
    case Saving::Idle:
      break;
    case Saving::Writing:
      if (screen_ != Screen::Saving) transition(Screen::Saving);
      break;
    case Saving::VerifiedVisible: {
      // The retry list was reserved for the whole pass at load.
      const bool tracked = pending_ != Rating::Again || again_.append(pass_[position_]);
      pending_ = Rating::None;
      if (!tracked) {
        error(LoadIssue::Capacity, Screen::Home);
        return;
      }
      advance();
      break;
    }
    case Saving::Uncertain:
      if (screen_ != Screen::SaveError) {
        transition(Screen::SaveError);
      }
      break;
  }
}

void Review::error(LoadIssue issue, Screen parent) {
  issue_ = issue;
  errorParent_ = parent;
  transition(Screen::Error);
}

}  // namespace bushuo
