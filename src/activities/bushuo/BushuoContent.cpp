#include "BushuoContent.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>

namespace bushuo {
namespace {
constexpr size_t maxLine = 2048;
constexpr size_t chunk = 1024;

bool digestMatches(const uint8_t* digest, const char* hex) {
  constexpr char alphabet[] = "0123456789abcdef";
  for (size_t i = 0; i < 32; ++i) {
    if (hex[2 * i] != alphabet[digest[i] >> 4] || hex[2 * i + 1] != alphabet[digest[i] & 15]) return false;
  }
  return true;
}

template <size_t N>
bool decodeHex(const char* data, std::array<uint8_t, N>& result) {
  for (size_t i = 0; i < N; ++i) {
    unsigned value = 0;
    const char* start = data + i * 2;
    const auto parsed = std::from_chars(start, start + 2, value, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != start + 2) return false;
    result[i] = static_cast<uint8_t>(value);
  }
  return data[N * 2] == '\0';
}

// ArduinoJson requests both normal and resized blocks. An arena keeps every
// address stable until the document is destroyed, then its owner resets it.
class JsonArena final : public ArduinoJson::Allocator {
 public:
  void* allocate(size_t size) override {
    const size_t padding = alignof(std::max_align_t);
    const size_t offset = (used_ + padding - 1) / padding * padding;
    if (offset > bytes_.size() - padding || size > bytes_.size() - offset - padding) return nullptr;
    auto* block = bytes_.data() + offset;
    std::memcpy(block, &size, sizeof(size));
    used_ = offset + padding + size;
    return block + padding;
  }

  void deallocate(void*) override {}

  void* reallocate(void* old, size_t size) override {
    if (!old) return allocate(size);
    size_t previous = 0;
    std::memcpy(&previous, static_cast<uint8_t*>(old) - alignof(std::max_align_t), sizeof(previous));
    if (size <= previous) return old;
    auto* replacement = allocate(size);
    if (replacement) std::memcpy(replacement, old, previous);
    return replacement;
  }

  void reset() { used_ = 0; }

 private:
  alignas(std::max_align_t) std::array<uint8_t, 12 * 1024> bytes_{};
  size_t used_ = 0;
};

template <size_t N>
bool copyText(std::array<char, N>& dest, ArduinoJson::JsonVariantConst value, bool optional = false) {
  const auto* text = value.as<const char*>();
  dest[0] = 0;
  if (!text) return optional && value.isNull();
  const size_t n = std::strlen(text);
  if (n == 0 || n >= N) return false;
  // The verified candidate uses Hanzi and Latin, which take the renderer's
  // allocation-free visual-order path. Reject control and RTL lead bytes.
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    if (*p < 32 || (*p >= 0xD6 && *p <= 0xDB)) return false;
  }
  std::memcpy(dest.data(), text, n + 1);
  return true;
}

bool readOnly(HalFile& file, const candidate::Asset& asset) {
  if (Storage.openFileForReadChecked("BSH", asset.path, file) != HalStorage::ReadOpenResult::Opened) return false;
  return !file.isDirectory() && file.fileSize64() == asset.bytes;
}

}  // namespace

struct NativeContent::Workspace {
  static_assert(candidate::words <= maxWords && candidate::exampleCount <= 64);
  std::array<Word, candidate::words> words{};
  std::array<Example, candidate::exampleCount> examples{};
  std::array<Id, 3 * candidate::words> queues{};
  std::array<uint8_t, maxLine> scratch{};
  JsonArena json;
  ReadingLayout reading;
};

NativeContent::NativeContent() { mbedtls_sha256_init(&hash_); }
NativeContent::~NativeContent() {
  stop();
  mbedtls_sha256_free(&hash_);
}

bool NativeContent::start() {
  stop();
  size_t bytes = sizeof(Workspace) + alignof(Workspace) - 1;
  arena_ = HalMemory::allocatePsram(bytes);
  if (!arena_) return false;
  void* aligned = arena_.get();
  // The byte allocator's alignment can be lower than the JSON workspace's.
  if (!std::align(alignof(Workspace), sizeof(Workspace), aligned, bytes)) return false;
  work_ = new (aligned) Workspace;
  asset_ = 0;
  consumed_ = 0;
  view_.words = work_->words;
  view_.examples = work_->examples;
  view_.aboutPages = 1;
  if (!decodeHex(candidate::manifest.sha, view_.manifest) || !decodeHex(candidate::progressNamespace, view_.space))
    return false;
  for (size_t i = 0; i < work_->words.size(); ++i) {
    const auto& record = candidate::vocabulary[i];
    auto& word = work_->words[i];
    if (!decodeHex(record.id, word.id)) return false;
    word.notePages = record.hasNote ? 1 : 0;
  }
  for (size_t i = 0; i < work_->examples.size(); ++i) {
    const auto& record = candidate::examples[i];
    auto& example = work_->examples[i];
    if (!decodeHex(record.id, example.id)) return false;
  }
  return true;
}

std::span<Id> NativeContent::queues() { return work_ ? std::span<Id>(work_->queues) : std::span<Id>{}; }

void NativeContent::stop() {
  if (file_) file_.close();
  file_ = HalFile{};
  if (work_) std::destroy_at(work_);
  work_ = nullptr;
  view_ = {};
  arena_.reset();
}

NativeContent::Result NativeContent::step() {
  if (!work_) return Result::Failed;
  if (asset_ == std::size(candidate::assets)) return Result::Ready;
  const auto& expected = *candidate::assets[asset_];
  if (!file_) {
    if (!readOnly(file_, expected) || mbedtls_sha256_starts(&hash_, 0) != 0) return Result::Failed;
    consumed_ = 0;
  }
  if (consumed_ < expected.bytes) {
    const size_t n = std::min(chunk, expected.bytes - consumed_);
    if (file_.read(work_->scratch.data(), n) != static_cast<int>(n) ||
        mbedtls_sha256_update(&hash_, work_->scratch.data(), n) != 0)
      return Result::Failed;
    consumed_ += n;
    return Result::Loading;
  }
  uint8_t surplus = 0;
  const int tail = file_.read(&surplus, 1);
  const bool closed = file_.close();
  file_ = HalFile{};
  std::array<uint8_t, 32> digest{};
  if (tail != 0 || !closed || mbedtls_sha256_finish(&hash_, digest.data()) != 0 ||
      !digestMatches(digest.data(), expected.sha))
    return Result::Failed;
  ++asset_;
  return asset_ == std::size(candidate::assets) ? Result::Ready : Result::Loading;
}

bool NativeContent::verifyFont(HalFile& file, const void* asset) {
  const auto& verifier = *static_cast<const FontVerifier*>(asset);
  if (!verifier.content.work_) return false;
  const auto& expected = verifier.expected;
  if (file.isDirectory() || file.fileSize64() != expected.bytes) return false;
  mbedtls_sha256_context hash;
  mbedtls_sha256_init(&hash);
  bool ok = mbedtls_sha256_starts(&hash, 0) == 0;
  auto& scratch = verifier.content.work_->scratch;
  size_t remaining = expected.bytes;
  while (ok && remaining) {
    const size_t size = std::min(remaining, scratch.size());
    ok = file.read(scratch.data(), size) == static_cast<int>(size) &&
         mbedtls_sha256_update(&hash, scratch.data(), size) == 0;
    remaining -= size;
  }
  std::array<uint8_t, 32> digest;
  ok = ok && mbedtls_sha256_finish(&hash, digest.data()) == 0;
  mbedtls_sha256_free(&hash);
  return ok && digestMatches(digest.data(), expected.sha) && file.seekSet(0);
}

const candidate::Record* NativeContent::find(const Id& id, bool example) const {
  if (example) {
    for (size_t i = 0; i < work_->examples.size(); ++i) {
      if (work_->examples[i].id == id) return &candidate::examples[i];
    }
  } else {
    for (size_t i = 0; i < work_->words.size(); ++i) {
      if (work_->words[i].id == id) return &candidate::vocabulary[i];
    }
  }
  return nullptr;
}

bool NativeContent::read(const Id& id, bool example, Text& text) {
  if (!work_ || asset_ != std::size(candidate::assets)) return false;
  const auto* record = find(id, example);
  const auto& expected = example ? candidate::asset_examples : candidate::asset_vocabulary;
  if (!record || record->bytes > maxLine || record->offset >= expected.bytes ||
      record->bytes >= expected.bytes - record->offset)
    return false;
  HalFile file;
  if (!readOnly(file, expected) || !file.seekSet(record->offset) ||
      file.read(work_->scratch.data(), record->bytes) != static_cast<int>(record->bytes) || file.read() != '\n' ||
      !file.close())
    return false;

  std::array<uint8_t, 32> hash{};
  if (mbedtls_sha256(work_->scratch.data(), record->bytes, hash.data(), 0) != 0 ||
      !digestMatches(hash.data(), record->sha))
    return false;
  work_->json.reset();
  ArduinoJson::JsonDocument doc(&work_->json);
  if (ArduinoJson::deserializeJson(doc, work_->scratch.data(), record->bytes,
                                   ArduinoJson::DeserializationOption::NestingLimit(6)))
    return false;
  const auto* parsedId = doc["id"].as<const char*>();
  if (!parsedId || std::strcmp(record->id, parsedId) != 0) return false;
  text.pinyinBreaks = record->pinyinBreaks;
  return copyText(text.hanzi, doc["hanzi"]) && copyText(text.pinyin, doc["pinyin_display"]) &&
         copyText(text.meaning, doc[example ? "translation_en" : "meaning_en"]) &&
         copyText(text.note, doc["grammar_note"]["text"], true);
}

ReadingLayout& NativeContent::readingLayout() { return work_->reading; }

void NativeContent::setReadingPageCount(const Id& id, Screen screen, size_t pages) {
  if (screen == Screen::Note) {
    for (auto& word : work_->words) {
      if (word.id == id) {
        word.notePages = pages;
        return;
      }
    }
    return;
  }
  for (auto& example : work_->examples) {
    if (example.id == id) {
      (screen == Screen::ReadHelp ? example.helpPages : example.textPages) = pages;
      return;
    }
  }
}

}  // namespace bushuo
