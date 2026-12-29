#include <CandidatePin.h>
#include <HalStorage.h>
#include <ReadingLayout.h>
#include <Review.h>
#include <SdCardFont.h>
#include <StudyLayout.h>
#include <Utf8.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

using bushuo::ReadingLayout;
using HelpForward = ReadingLayout::HelpForward;
using bushuo::Action;
using bushuo::ReadingViewport;
using bushuo::Screen;
using namespace std::literals;

namespace {

void check(bool test, const char* detail) {
  if (test) return;
  std::fprintf(stderr, "%s\n", detail);
  std::abort();
}

void warm(SdCardFont& font, const char* text) { check(font.prewarm(text, 1, true, false, false) == 0, text); }

std::string_view trim(std::string_view text) {
  while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
  while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
  return text;
}

void verifyPages(ReadingLayout& layout, EpdFont& font, std::string_view text, ReadingViewport viewport, size_t first,
                 size_t end, ReadingLayout::Part part, bool wordBoundaries = false) {
  size_t offset = 0;
  for (size_t i = first; i < end; ++i) {
    const auto page = layout.page(i);
    check(!page.lines.empty() && page.start == offset && page.part == part, "bad page boundary or help section");
    int height = 0;
    for (const auto& line : page.lines) {
      check(line.end > offset && line.end <= text.size(), "layout must consume every UTF-8 byte exactly once");
      if (wordBoundaries && line.end < text.size()) {
        check(text[line.end - 1] == ' ' || text[line.end] == ' ', "a fitting word was split");
      }
      const auto source = trim(text.substr(offset, line.end - offset));
      if (!source.empty()) {
        const auto* p = reinterpret_cast<const unsigned char*>(layout.copy(source));
        const auto* limit = p + source.size();
        while (p < limit) {
          check(utf8NextCodepoint(&p) != REPLACEMENT_GLYPH && p <= limit, "split a UTF-8 scalar");
        }
      }
      // Compare with the same EpdFont used by the renderer, allowing for a
      // zero-ink final space that was already accounted for by the layout.
      int width, inkHeight;
      font.getTextDimensions(layout.copy(source), &width, &inkHeight);
      const int origin = (viewport.width - line.width) / 2 - line.left;
      check(width == line.width && inkHeight <= line.height, "line geometry differs from the face");
      check(origin + line.left >= 0 && origin + line.left + width <= viewport.width, "clipped line");
      height += line.height;
      offset = line.end;
    }
    check(height <= viewport.height, "clipped page");
  }
  check(offset == text.size(), "layout dropped bytes");
}

void tap(bushuo::Review& review, bushuo::Action action) {
  review.painted(review.generation());
  check(review.tap(action), "visible enabled tap rejected");
}

void back(bushuo::Review& review) {
  review.painted(review.generation());
  review.goBack();
}

void verifyNavigation(size_t english, size_t pageCount) {
  check(english > 1 && pageCount > english + 1, "need intermediate pages in both Help sections");
  std::array<bushuo::Word, 1> words{};
  std::array<bushuo::Example, 1> examples{};
  std::array<bushuo::Id, 3> queues{};
  const bushuo::PackView pack{{}, {}, words, examples};
  bushuo::Review review(pack, queues);
  review.loaded(review.loadAttempt());
  tap(review, Action::Read);
  check(review.screen() == Screen::ReadList, "reading list");
  tap(review, Action::OpenExample);
  check(review.screen() == Screen::ReadText, "open Chinese text");
  tap(review, Action::ShowHelp);
  check(review.screen() == Screen::ReadHelp && review.page() == 0, "help starts on first pinyin page");

  // Layout is published by the adapter before the first paint. Exercise the
  // live PackView bounds using the counts returned by the tested layout.
  examples[0].helpPages = pageCount;
  review.clampLayoutPage();
  check(!review.actionEnabled(Action::PagePrevious), "no Previous at the beginning of Help");
  for (size_t i = 1; i < pageCount; ++i) {
    tap(review, Action::PageNext);
    check(review.screen() == Screen::ReadHelp && review.page() == i, "Next advances exactly one Help page");
  }
  check(!review.actionEnabled(Action::PageNext), "no Next at the end of Help");
  tap(review, Action::PagePrevious);
  check(review.page() == pageCount - 2, "Previous goes to the prior Help page");

  examples[0].helpPages = 2;
  review.clampLayoutPage();
  check(review.page() == 1, "larger viewport clamps a previously valid Help page");
  back(review);
  check(review.screen() == Screen::ReadText && review.page() == 0, "Back returns to Chinese without spillover");
  tap(review, Action::ShowHelp);
  check(review.screen() == Screen::ReadHelp && review.page() == 0, "reopen Help at the beginning");
  examples[0].helpPages = pageCount;
  tap(review, Action::PageNext);
  back(review);
  check(review.screen() == Screen::ReadText, "Back from intermediate Help returns to Chinese");
  tap(review, Action::ShowHelp);
  for (size_t i = 1; i < pageCount; ++i) tap(review, Action::PageNext);
  back(review);
  check(review.screen() == Screen::ReadText, "Back from final Help returns to Chinese");
  tap(review, Action::ShowHelp);
  back(review);
  check(review.screen() == Screen::ReadText, "Back from first Help returns to Chinese");
}

}  // namespace

int main(int argc, char** argv) {
  check(argc == 6, "need exact body and card fonts and candidate fixtures");
  auto* file = std::fopen(argv[1], "rb");
  check(file, "open body font");
  medium.size = std::fread(medium.bytes.data(), 1, medium.bytes.size(), file);
  check(medium.size > 0 && medium.size < medium.bytes.size() && std::fclose(file) == 0, "body font fits");
  SdCardFont font;
  check(font.loadChecked("body"), "load candidate's body font");
  auto& face = *font.getEpdFont();
  ReadingLayout layout;
  std::ifstream fixtures(argv[2]);

  const std::array regions{
      bushuo::Box{27, 105, 426, 679},
      bushuo::Box{23, 105, 748, 355},
      bushuo::Box{29, 112, 748, 308},
  };

  size_t example = 0;
  for (std::string row; std::getline(fixtures, row); ++example) {
    const size_t firstTab = row.find('\t');
    const size_t secondTab = row.find('\t', firstTab + 1);
    check(secondTab != std::string::npos && example < bushuo::candidate::exampleCount, "bad fixture row");
    const auto hanzi = row.substr(0, firstTab);
    const auto pinyin = row.substr(firstTab + 1, secondTab - firstTab - 1);
    const auto english = row.substr(secondTab + 1);
    const auto* breaks = bushuo::candidate::examples[example].pinyinBreaks;
    for (const auto bounds : regions) {
      warm(font, hanzi.c_str());
      const bool landscape = bounds.width > bounds.height;
      const auto chinese = bushuo::layoutStudy(bounds, landscape, Screen::ReadText, 3).text;
      ReadingViewport viewport{chinese.width, chinese.height - 26};
      check(layout.build(hanzi, {}, {}, viewport, face) == ReadingLayout::Result::Ready, "lay out Hanzi");
      verifyPages(layout, face, hanzi, viewport, 0, layout.pageCount(), ReadingLayout::Part::Text);

      const auto allHelp = pinyin + " " + english;
      warm(font, allHelp.c_str());
      const auto help = bushuo::layoutStudy(bounds, landscape, Screen::ReadHelp, 2).text;
      viewport = {help.width, help.height - 26};
      check(layout.build(pinyin, english, breaks, viewport, face) == ReadingLayout::Result::Ready, "lay out Help");
      verifyPages(layout, face, pinyin, viewport, 0, layout.firstEnglishPage(), ReadingLayout::Part::Pinyin, true);
      verifyPages(layout, face, english, viewport, layout.firstEnglishPage(), layout.pageCount(),
                  ReadingLayout::Part::English, true);
      check(layout.firstEnglishPage() == 1 && layout.pageCount() == 2, "candidate Help is one page per language");

      // Exercise the bitmap refill for exactly the lines selected by layout.
      const auto page = layout.page(layout.firstEnglishPage());
      const auto bitmapText = english.substr(page.start, page.lines.back().end - page.start);
      check(font.prewarm(bitmapText.c_str(), 1, false, false, false) == 0, "prewarm selected page");
      check(medium.openHandles == 0 && medium.legacyCalls == 0, "read-only prewarm closes checked handles");
    }
  }
  check(example == bushuo::candidate::exampleCount, "checked every pinned example");

  std::ifstream notes(argv[5]);
  size_t noteCount = 0;
  for (std::string note; std::getline(notes, note); ++noteCount) {
    for (const auto bounds : regions) {
      warm(font, note.c_str());
      const auto box = bushuo::layoutStudy(bounds, bounds.width > bounds.height, Screen::Note, 3).text;
      const ReadingViewport viewport{box.width, box.height - 26};
      check(layout.build(note, {}, {}, viewport, face) == ReadingLayout::Result::Ready, "lay out a card note");
      verifyPages(layout, face, note, viewport, 0, layout.pageCount(), ReadingLayout::Part::Text);
      check(bounds.width > bounds.height || layout.pageCount() == 1, "a card note needs one portrait page");
    }
  }
  check(noteCount ==
            size_t(std::count_if(std::begin(bushuo::candidate::vocabulary), std::end(bushuo::candidate::vocabulary),
                                 [](const auto& record) { return record.hasNote; })),
        "checked every card note");

  constexpr auto closing = "我爱你。"sv;
  warm(font, closing.data());
  int wrap, unused;
  face.getTextDimensions("我爱你", &wrap, &unused);
  check(layout.build(closing, {}, {}, {wrap, 100}, face) == ReadingLayout::Result::Ready, "closing mark wraps");
  verifyPages(layout, face, closing, {wrap, 100}, 0, layout.pageCount(), ReadingLayout::Part::Text);
  check(layout.page(0).lines.front().end == std::string_view("我爱").size(), "keep Chinese closing mark with text");

  constexpr auto mixed = "WWWW。"sv;
  warm(font, mixed.data());
  face.getTextDimensions("WWWW", &wrap, &unused);
  check(layout.build(mixed, {}, {}, {wrap, 100}, face) == ReadingLayout::Result::Ready, "hard-wrap mixed script");
  verifyPages(layout, face, mixed, {wrap, 100}, 0, layout.pageCount(), ReadingLayout::Part::Text);
  check(layout.page(0).lines.front().end == 3, "hard wrap retains Chinese closing punctuation with last Latin glyph");

  constexpr auto ordinal = "dì-èrshí"sv;
  constexpr auto joined = "xī’ān"sv;
  warm(font, "dì-èrshí xī’ān a little test");
  for (const auto spelling : {ordinal, joined}) {
    const auto pieces = spelling == ordinal ? "\x04\x07"sv : "\x06"sv;
    const auto first = spelling.substr(0, static_cast<uint8_t>(pieces.front()));
    int width;
    face.getTextDimensions(layout.copy(first), &width, &unused);
    const ReadingViewport narrow{std::max(width, 60), face.data->advanceY};
    check(layout.build(spelling, "a little test", pieces, narrow, face) == ReadingLayout::Result::Ready,
          "overlong pinyin wraps at annotated boundaries");
    verifyPages(layout, face, spelling, narrow, 0, layout.firstEnglishPage(), ReadingLayout::Part::Pinyin);
    check(layout.firstEnglishPage() > 1 && layout.page(0).lines.front().end == first.size(),
          "retain pinyin separators with the preceding syllable");
  }

  warm(font, "This is a short phrase with several words suitable for multiple pages.");
  const ReadingViewport small{135, face.data->advanceY};
  check(layout.build("This is a short phrase", "with several words suitable for multiple pages.", {}, small, face) ==
            ReadingLayout::Result::Ready,
        "layout with multiple Help pages on both sides");
  check(layout.helpForward(0) == HelpForward::NextPage, "first of several pinyin pages offers Next page");
  check(layout.helpForward(layout.firstEnglishPage() - 1) == HelpForward::English,
        "last pinyin page offers Next for English");
  check(layout.helpForward(layout.firstEnglishPage()) == HelpForward::NextPage,
        "first of several English pages offers Next page");
  check(layout.helpForward(layout.pageCount() - 1) == HelpForward::End, "last page offers return only");
  verifyNavigation(layout.firstEnglishPage(), layout.pageCount());

  warm(font, "W i");
  const auto longToken = std::string(bushuo::maxReadingBytes, 'W');
  face.getTextDimensions("W", &wrap, &unused);
  const ReadingViewport singleGlyph{wrap, face.data->advanceY};
  check(layout.build(longToken, {}, {}, singleGlyph, face) == ReadingLayout::Result::Ready, "bounded hard wrap");
  check(layout.pageCount() == longToken.size(), "one glyph per page at the exact-fit width");
  verifyPages(layout, face, longToken, singleGlyph, 0, layout.pageCount(), ReadingLayout::Part::Text);
  check(layout.build(" W  W ", {}, {}, singleGlyph, face) == ReadingLayout::Result::Ready, "line edge spaces");
  verifyPages(layout, face, " W  W ", singleGlyph, 0, layout.pageCount(), ReadingLayout::Part::Text, true);
  check(layout.build("W", {}, {}, {1, 100}, face) == ReadingLayout::Result::NoFit && layout.pageCount() == 0,
        "a glyph wider than the view must never be drawn clipped");
  check(layout.build("W", {}, {}, {100, 1}, face) == ReadingLayout::Result::NoFit, "view shorter than a row");
  check(layout.page(0).lines.empty(), "failed layout exposes no page");
  check(layout.build("\xE4\xB8"sv, {}, {}, {100, 100}, face) == ReadingLayout::Result::Invalid, "truncated UTF-8");

  std::ifstream words(argv[3]);
  size_t index = 0;
  for (std::string row; std::getline(words, row); ++index) {
    const auto first = row.find('\t');
    const auto second = row.find('\t', first + 1);
    check(first != std::string::npos && second != std::string::npos && index < bushuo::candidate::words,
          "bad vocabulary fixture");
    const auto hanzi = row.substr(0, first);
    const auto pinyin = row.substr(first + 1, second - first - 1);
    const auto answer = pinyin + row.substr(second + 1);
    warm(font, answer.c_str());
    for (const auto bounds : regions) {
      const auto plan = bushuo::layoutStudy(bounds, bounds.width > bounds.height, Screen::Answer, 8);
      const ReadingViewport view{plan.text.width, plan.text.height - 26};
      check(layout.build(answer, {}, bushuo::candidate::vocabulary[index].pinyinBreaks, view, face, pinyin.size()) ==
                ReadingLayout::Result::Ready,
            "layout all candidate answers");
      check(layout.page(0).lines.front().end == pinyin.size(), "logical break after pinyin");
      verifyPages(layout, face, answer, view, 0, layout.pageCount(), ReadingLayout::Part::Text);
    }
  }
  check(index == bushuo::candidate::words, "checked every candidate answer");
  const std::string longGloss(256, 'W');
  const std::string longAnswer = "wǒ" + longGloss;
  const std::string longHanzi = "我我我我我我我我我我我我";
  warm(font, (longAnswer + longHanzi).c_str());
  for (const auto bounds : regions) {
    const auto answerBox = bushuo::layoutStudy(bounds, bounds.width > bounds.height, Screen::Answer, 8);
    const ReadingViewport answerView{answerBox.text.width, answerBox.text.height - 26};
    check(layout.build(longAnswer, {}, {}, answerView, face, std::string_view("wǒ").size()) ==
                  ReadingLayout::Result::Ready &&
              layout.pageCount() > 1,
          "long gloss remains pageable");
    verifyPages(layout, face, longAnswer, answerView, 0, layout.pageCount(), ReadingLayout::Part::Text);
    const ReadingViewport cardView{answerBox.card.width, answerBox.card.height};
    check(layout.build(longHanzi, {}, {}, cardView, face) == ReadingLayout::Result::Ready && layout.pageCount() == 1,
          "body face fits twelve Hanzi when card face wraps");
    verifyPages(layout, face, longHanzi, cardView, 0, 1, ReadingLayout::Part::Text);
  }
  auto* cardFile = std::fopen(argv[4], "rb");
  check(cardFile, "open exact card font");
  medium.size = std::fread(medium.bytes.data(), 1, medium.bytes.size(), cardFile);
  check(medium.size > 0 && medium.size < medium.bytes.size() && std::fclose(cardFile) == 0, "card font fits");
  SdCardFont cards;
  check(cards.loadChecked("cards"), "load card font");
  std::ifstream questions(argv[3]);
  index = 0;
  for (std::string row; std::getline(questions, row); ++index) {
    const auto hanzi = row.substr(0, row.find('\t'));
    warm(cards, hanzi.c_str());
    for (const auto bounds : regions) {
      const auto q = bushuo::layoutStudy(bounds, bounds.width > bounds.height, Screen::Question, 2);
      const auto a = bushuo::layoutStudy(bounds, bounds.width > bounds.height, Screen::Answer, 8);
      check(q.card == a.card, "reveal keeps the Hanzi in place");
      const ReadingViewport view{q.card.width, q.card.height};
      auto& cardFace = *cards.getEpdFont();
      check(layout.build(hanzi, {}, {}, view, cardFace) == ReadingLayout::Result::Ready && layout.pageCount() == 1,
            "fit each candidate Hanzi in the card band");
      verifyPages(layout, cardFace, hanzi, view, 0, layout.pageCount(), ReadingLayout::Part::Text);
    }
  }
  check(index == bushuo::candidate::words, "checked every candidate question");
  check(medium.openHandles == 0 && medium.legacyCalls == 0, "candidate layout does not leak font handles");
}
