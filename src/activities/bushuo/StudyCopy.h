#pragma once

#include <I18n.h>

#include <cstdio>

#include "CandidatePin.h"
#include "StudyLayout.h"

namespace bushuo {

inline const char* controlSubtitle(Action action) {
  switch (action) {
    case Action::Recognition:
      return tr(STR_BUSHUO_RECOGNITION_HINT);
    case Action::Pronunciation:
      return tr(STR_BUSHUO_PRONUNCIATION_HINT);
    case Action::Read:
      return tr(STR_BUSHUO_READING_HINT);
    case Action::About:
      return tr(STR_BUSHUO_ABOUT_HINT);
    default:
      return nullptr;
  }
}

inline const char* controlLabel(Action action, Track track, bool nextIsEnglish) {
  switch (action) {
    case Action::Resume:
      return track == Track::Recognition ? tr(STR_BUSHUO_CONTINUE_RECOGNITION) : tr(STR_BUSHUO_CONTINUE_PRONUNCIATION);
    case Action::Recognition:
      return tr(STR_BUSHUO_RECOGNITION);
    case Action::Pronunciation:
      return tr(STR_BUSHUO_PRONUNCIATION);
    case Action::Read:
      return tr(STR_BUSHUO_READ);
    case Action::About:
      return tr(STR_BUSHUO_ABOUT);
    case Action::Exit:
      return tr(STR_BUSHUO_EXIT);
    case Action::Practice:
      return tr(STR_BUSHUO_PRACTICE);
    case Action::ReturnHome:
      return tr(STR_BUSHUO_HOME);
    case Action::Reveal:
      return tr(STR_BUSHUO_REVEAL);
    case Action::Skip:
      return tr(STR_BUSHUO_SKIP);
    case Action::Again:
      return tr(STR_BUSHUO_AGAIN);
    case Action::Almost:
      return tr(STR_BUSHUO_ALMOST);
    case Action::GotIt:
      return tr(STR_BUSHUO_GOT_IT);
    case Action::Note:
      return tr(STR_BUSHUO_NOTE);
    case Action::RepeatAgain:
      return tr(STR_BUSHUO_REPEAT);
    case Action::RetryLoad:
      return tr(STR_BUSHUO_RETRY);
    case Action::ConfirmRating:
      return tr(STR_BUSHUO_CONTINUE);
    case Action::PagePrevious:
      return tr(STR_BUSHUO_PREVIOUS);
    case Action::PageNext:
      return nextIsEnglish ? tr(STR_BUSHUO_ENGLISH) : tr(STR_BUSHUO_NEXT);
    case Action::OpenExample:
      return tr(STR_BUSHUO_OPEN);
    case Action::ShowHelp:
      return tr(STR_BUSHUO_HELP);
    default:
      return "";
  }
}

inline bool compactControl(Screen screen, Action action) {
  return screen == Screen::PassEnd || action == Action::Again || action == Action::Almost || action == Action::GotIt ||
         action == Action::PagePrevious || action == Action::PageNext ||
         (screen == Screen::Answer && action == Action::Note);
}

inline Box controlLabelBox(Box box, bool subtitle) {
  if (subtitle) return {box.x + 12, box.y + 5, box.width - 24, 32};
  return {box.x + 8, box.y, box.width - 16, box.height};
}

inline Box controlSubtitleBox(Box box) { return {box.x + 12, box.y + 37, box.width - 24, 22}; }

// Content that may not be released says so on every screen that shows it.
inline const char* noticeCopy(Screen screen, bool released = candidate::releaseAllowed) {
  if (released) return tr(STR_BUSHUO_SESSION);
  return screen == Screen::Home ? tr(STR_BUSHUO_CANDIDATE) : tr(STR_BUSHUO_SESSION_SHORT);
}

inline auto aboutCopy(char (&count)[64], bool approved = candidate::editoriallyApproved,
                      bool released = candidate::releaseAllowed) {
  std::snprintf(count, sizeof(count), tr(STR_BUSHUO_CONTENT_COUNTS), bushuo::candidate::revision,
                bushuo::candidate::words, bushuo::candidate::exampleCount);
  return std::array{approved   ? tr(STR_BUSHUO_REVIEWED)
                    : released ? tr(STR_BUSHUO_UNREVIEWED)
                               : tr(STR_BUSHUO_CANDIDATE),
                    static_cast<const char*>(count),
                    tr(STR_BUSHUO_SESSION),
                    tr(STR_BUSHUO_RESUME_HINT),
                    tr(STR_BUSHUO_TOUCH_HINT),
                    tr(STR_BUSHUO_SIDE_KEYS),
                    tr(STR_BUSHUO_BACK_HINT),
                    tr(STR_BUSHUO_CONTENT_LICENSES),
                    tr(STR_BUSHUO_CONTENT_CREDITS),
                    tr(STR_BUSHUO_NO_PROGRESS_IMPORT)};
}

inline Box aboutLineBox(Box box, int fontHeight, size_t line) {
  const int step = fontHeight + 4;
  return {box.x, box.y + static_cast<int>(line) * step, box.width, step};
}

}  // namespace bushuo
