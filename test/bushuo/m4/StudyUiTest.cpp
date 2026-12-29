#include <EpdFont.h>
#include <StudyCopy.h>
#include <StudyLayout.h>
#include <Utf8.h>
// The checked-in font generator relies on trailing zero initialization.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include <builtinFonts/ubuntu_12_regular.h>
#include <builtinFonts/ubuntu_8_regular.h>
#pragma GCC diagnostic pop

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>

using namespace bushuo;

namespace {
void check(bool condition, const char* detail) {
  if (condition) return;
  std::fprintf(stderr, "%s\n", detail);
  std::abort();
}

Id id(uint8_t token) {
  Id result{};
  result[0] = token;
  return result;
}

bool intersects(Box a, Box b) {
  return std::max(a.x, b.x) < std::min(a.x + a.width, b.x + b.width) &&
         std::max(a.y, b.y) < std::min(a.bottom(), b.bottom());
}

void checkRects() {
  for (const auto bounds : {Box{27, 105, 426, 679}, Box{23, 105, 748, 355}, Box{29, 112, 748, 308}}) {
    const bool landscape = bounds.width > bounds.height;
    for (const auto& [screen, count] :
         std::array{std::pair{Screen::Home, 4}, std::pair{Screen::Home, 5}, std::pair{Screen::Question, 2},
                    std::pair{Screen::Answer, 8}, std::pair{Screen::ReadList, 3}, std::pair{Screen::ReadText, 3},
                    std::pair{Screen::ReadHelp, 2}, std::pair{Screen::Note, 2}, std::pair{Screen::Error, 2},
                    std::pair{Screen::PassEnd, 3}}) {
      const auto result = layoutStudy(bounds, landscape, screen, count);
      for (int i = 0; i < count; ++i) {
        const auto box = result.buttons[i];
        check(box.width >= 52 && box.height >= 52, "undersized touch target");
        check(bounds.contains(box.x, box.y) && bounds.contains(box.x + box.width - 1, box.bottom() - 1),
              "touch rectangle escapes safe area");
        check(!box.contains(box.x + box.width, box.y) && !box.contains(box.x, box.bottom()),
              "hit regions must be half open");
        check(!intersects(box, result.notice) && !intersects(box, result.hint), "control overlaps status");
        if (screen != Screen::Question) check(!intersects(box, result.text), "control overlaps visible text");
        check(!intersects(box, result.card), "control overlaps displayed Hanzi");
        for (int j = 0; j < i; ++j) check(!intersects(box, result.buttons[j]), "control overlap");
      }
    }
  }
}

void paint(Review& review) { review.painted(review.generation()); }

void back(Review& review) {
  paint(review);
  review.goBack();
}

void tap(Review& review, Action action) {
  paint(review);
  check(review.tap(action), "visible enabled tap rejected");
}

void checkCopy() {
  const EpdFont regular(&ubuntu_12_regular), small(&ubuntu_8_regular);
  int noteWidth = 0;
  int noteSlack = 1000;
  int aboutSlack = 1000;
  const auto measure = [&](const EpdFont& font, Box box, const char* text, int minSlack) {
    check(text && *text, "published control or About line has no text");
    const auto* p = reinterpret_cast<const unsigned char*>(text);
    const int lineHeight = font.data->advanceY;
    const int baseline = (box.height - lineHeight) / 2 + font.data->ascender;
    while (*p) {
      EpdGlyph scratch;
      const auto* glyph = font.getGlyph(utf8NextCodepoint(&p), scratch);
      check(glyph, "missing glyph in device font");
      if (glyph->height != 0)
        check(baseline - glyph->top >= 0 && baseline - glyph->top + glyph->height <= box.height, text);
    }
    int width = 0, inkHeight = 0;
    font.getTextDimensions(text, &width, &inkHeight);
    check(width > 0 && width + minSlack <= box.width && lineHeight <= box.height, text);
    return width;
  };
  for (const auto bounds : {Box{27, 105, 426, 679}, Box{27, 119, 426, 650}, Box{23, 105, 748, 355},
                            Box{29, 112, 748, 308}, Box{29, 136, 742, 281}}) {
    const bool landscape = bounds.width > bounds.height;
    const auto actions = [&](Screen screen, std::initializer_list<Action> labels) {
      const auto layout = layoutStudy(bounds, landscape, screen, labels.size());
      size_t i = 0;
      for (const auto action : labels) {
        const auto box = layout.buttons[i++];
        const auto* hint = screen == Screen::Home ? controlSubtitle(action) : nullptr;
        const auto labelBox = controlLabelBox(box, hint);
        const auto& font = compactControl(screen, action) ? small : regular;
        const int width =
            measure(font, labelBox, controlLabel(action, Track::Recognition, false), action == Action::Note ? 12 : 2);
        if (action == Action::Note && landscape) {
          noteWidth = width;
          noteSlack = std::min(noteSlack, labelBox.width - width);
        }
        if (action == Action::Resume) measure(font, labelBox, controlLabel(action, Track::Pronunciation, false), 2);
        if (action == Action::PageNext && screen == Screen::ReadHelp)
          measure(font, labelBox, controlLabel(action, Track::Recognition, true), 2);
        if (hint) measure(small, controlSubtitleBox(box), hint, 2);
      }
    };
    actions(Screen::Home, {Action::Recognition, Action::Pronunciation, Action::Read, Action::About});
    actions(Screen::Home, {Action::Resume, Action::Recognition, Action::Pronunciation, Action::Read, Action::About});
    actions(Screen::Question, {Action::Reveal, Action::Skip});
    for (const bool pages : {false, true}) {
      for (const bool notes : {false, true}) {
        const auto layout = layoutStudy(bounds, landscape, Screen::Answer, 5 + notes + 2 * pages);
        const std::array ordered{Action::Again, Action::Almost, Action::GotIt,        Action::ConfirmRating,
                                 Action::Note,  Action::Skip,   Action::PagePrevious, Action::PageNext};
        size_t i = 0;
        for (auto action : ordered) {
          if ((!notes && action == Action::Note) ||
              (!pages && (action == Action::PagePrevious || action == Action::PageNext)))
            continue;
          const auto box = controlLabelBox(layout.buttons[i++], false);
          const auto& font = compactControl(Screen::Answer, action) ? small : regular;
          const auto width =
              measure(font, box, controlLabel(action, Track::Recognition, false), action == Action::Note ? 12 : 2);
          if (action == Action::Note && landscape) {
            noteWidth = width;
            noteSlack = std::min(noteSlack, box.width - width);
          }
        }
      }
    }
    actions(Screen::ReadList, {Action::PagePrevious, Action::OpenExample, Action::PageNext});
    actions(Screen::ReadText, {Action::PagePrevious, Action::PageNext, Action::ShowHelp});
    actions(Screen::ReadHelp, {Action::PagePrevious, Action::PageNext});
    actions(Screen::Note, {Action::PagePrevious, Action::PageNext});
    actions(Screen::PassEnd, {Action::Practice, Action::ReturnHome});
    actions(Screen::PassEnd, {Action::RepeatAgain, Action::Practice, Action::ReturnHome});
    actions(Screen::Error, {Action::RetryLoad, Action::Exit});

    // The first-open notice has no Continue above it: a restart clears both.
    const auto notice = layoutStudy(bounds, landscape, Screen::Home, 4).text;
    check(notice.height >= 2 * noticeLineHeight, "no room for the touch notice");
    measure(regular, {notice.x, notice.y, notice.width, noticeLineHeight}, tr(STR_BUSHUO_TOUCH_NOTICE), 2);
    measure(small, {notice.x, notice.y, notice.width, noticeLineHeight}, tr(STR_BUSHUO_SIDE_KEYS), 2);
    for (const auto* line : {tr(STR_BUSHUO_BACK_HINT), tr(STR_BUSHUO_EXIT_RETRY)})
      measure(small, layoutStudy(bounds, landscape, Screen::About, 0).hint, line, 2);

    for (const bool released : {false, true}) {
      for (const auto screen : {Screen::Home, Screen::Question, Screen::ReadText, Screen::Note})
        measure(small, layoutStudy(bounds, landscape, screen, 3).notice, noticeCopy(screen, released), 2);
    }
    check(noticeCopy(Screen::Home, false) == tr(STR_BUSHUO_CANDIDATE), "unreleased content is not marked");
    check(noticeCopy(Screen::Home, true) == tr(STR_BUSHUO_SESSION), "released content is marked as a candidate");
    char count[64];
    const auto status = aboutLineBox(layoutStudy(bounds, landscape, Screen::About, 0).text, small.data->advanceY, 0);
    check(aboutCopy(count, true, true)[0] == tr(STR_BUSHUO_REVIEWED) &&
              aboutCopy(count, false, true)[0] == tr(STR_BUSHUO_UNREVIEWED) &&
              aboutCopy(count, false, false)[0] == tr(STR_BUSHUO_CANDIDATE),
          "About misstates the review");
    for (const bool approved : {false, true})
      for (const bool released : {false, true}) measure(small, status, aboutCopy(count, approved, released)[0], 2);
    const auto lines = aboutCopy(count);
    const auto about = layoutStudy(bounds, landscape, Screen::About, 0);
    for (size_t i = 0; i < lines.size(); ++i) {
      const auto row = aboutLineBox(about.text, small.data->advanceY, i);
      check(row.y >= about.text.y && row.bottom() <= about.text.bottom() && row.bottom() <= about.hint.y,
            "About omitted a required line");
      measure(small, row, lines[i], 2);
      if (landscape) aboutSlack = std::min(aboutSlack, about.text.bottom() - row.bottom());
    }
    check(lines[7] == tr(STR_BUSHUO_CONTENT_LICENSES) && lines[8] == tr(STR_BUSHUO_CONTENT_CREDITS),
          "About licensing or credits missing");
  }
  std::printf("Device fonts: Note ink %d px, minimum spare label width %d px; About minimum spare height %d px\n",
              noteWidth, noteSlack, aboutSlack);
}

void checkSession() {
  const std::array words{Word{id(1), 1}, Word{id(2)}, Word{id(3)}};
  const std::array examples{Example{id(5), 2, 3}, Example{id(6)}};
  const PackView pack{id(9), {}, words, examples};
  SessionBookmark bookmark;
  std::array<Id, 9> buffers{};
  {
    Review review(pack, buffers);
    review.useSessionUi(bookmark);
    review.loaded(review.loadAttempt());
    check(!review.tap(Action::Recognition), "Home not interactive before paint");
    tap(review, Action::Pronunciation);
    check(review.screen() == Screen::Question && review.track() == Track::Pronunciation, "direct mode entry");
    tap(review, Action::Reveal);
    check(review.screen() == Screen::Answer, "one tap reveals once");
    check(!review.tap(Action::Almost), "stale input must not select rating");
    review.goBack();
    check(review.screen() == Screen::Answer, "Back waits for the paint as well");
    paint(review);
    check(!review.actionEnabled(Action::ConfirmRating) && !review.tap(Action::ConfirmRating),
          "Continue stays unavailable before a selection");
    review.setAnswerPages(3);
    tap(review, Action::PageNext);
    check(review.page() == 1, "page answer without rating");
    tap(review, Action::Almost);
    check(review.card() == id(1) && review.selectedRating() == Rating::Almost, "rating selected, not advanced");
    const auto chosen = review.generation();
    tap(review, Action::Almost);
    check(review.generation() == chosen, "the same rating again needs no repaint");
    tap(review, Action::ConfirmRating);
    check(!review.tap(Action::ConfirmRating), "one tap confirms once");
    check(review.screen() == Screen::Question && review.card() == id(2), "a separate tap confirms the rating");
    check(bookmark.item == id(1), "unpainted next card does not replace bookmark");
    paint(review);
    check(bookmark.item == id(2), "painted question updates RAM bookmark");
    tap(review, Action::Reveal);
    review.setAnswerPages(4);
    tap(review, Action::Again);
    review.interruptSessionInput();
    check(!review.actionEnabled(Action::ConfirmRating), "overlay interruption clears pending rating");
    back(review);
    check(review.screen() == Screen::Question && !review.answersVisible(), "back cancels unfinished rating");
    tap(review, Action::Reveal);
    review.setAnswerPages(4);  // Adapter republishes the measured count even on a cache hit.
    tap(review, Action::PageNext);
    check(review.page() == 1, "re-reveal of the same card can reach all measured pages");
  }
  for (int i = 0; i < 50; ++i) {
    Review review(pack, buffers);
    review.useSessionUi(bookmark);
    review.loaded(review.loadAttempt());
    check(review.actionAt(0) == Action::Resume, "resume is the first Home action");
    tap(review, Action::Resume);
    check(review.card() == id(2) && review.track() == Track::Pronunciation && !review.answersVisible(),
          "resume uses stable identity, restores the mode and hides the answer");
    back(review);
    tap(review, Action::Read);
    tap(review, Action::OpenExample);
    tap(review, Action::PageNext);
    check(review.page() == 1, "Next pages the Chinese text");
    tap(review, Action::ShowHelp);
    check(review.screen() == Screen::ReadHelp && review.page() == 0, "Help opens on its first page");
    tap(review, Action::PageNext);
    tap(review, Action::PageNext);
    check(review.page() == 2 && !review.actionEnabled(Action::PageNext), "no forward action on final Help");
    paint(review);
    check(!review.tap(Action::PageNext) && review.page() == 2, "a disabled control is inert");
    back(review);
    check(review.screen() == Screen::ReadText && review.page() == 1, "Back restores Chinese page");
    check(bookmark.item == id(2), "reading never replaces vocabulary bookmark");
  }
  const std::array reorder{Word{id(2)}, Word{id(1)}};
  const PackView revised{id(9), {}, reorder, examples};
  const PackView wrongSpace{id(8), {}, words, examples};
  check(bookmark.matches(revised) && !bookmark.matches(wrongSpace), "stable ID and pack namespace compatibility");
  SessionBookmark missing{id(9), id(10), Track::Recognition};
  check(!missing.matches(pack), "removed item cannot be resumed");
  Review invalid(pack, std::span<Id>{});
  invalid.useSessionUi(bookmark);
  invalid.loaded(invalid.loadAttempt());
  check(invalid.screen() == Screen::Error && invalid.loadIssue() == LoadIssue::Allocation,
        "bad workspace fails closed");
  tap(invalid, Action::RetryLoad);
  check(invalid.screen() == Screen::Loading && invalid.loadAttempt() == 2, "retry invalidates previous attempt");
  invalid.loaded(1);
  check(invalid.screen() == Screen::Loading, "late load does not publish stale content");
  back(invalid);
  check(invalid.screen() == Screen::Apps, "Back cancels a painted startup");
  invalid.loaded(2);
  check(invalid.screen() == Screen::Apps, "completion cannot resurrect canceled startup");
}
}  // namespace

int main() {
  checkRects();
  checkSession();
  checkCopy();
}
