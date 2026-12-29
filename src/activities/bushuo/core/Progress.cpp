#include "Progress.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace bushuo {
namespace {

constexpr std::array<uint8_t, 8> magic{'B', 'S', 'H', 'S', 'T', '0', '0', '1'};
constexpr std::array<uint8_t, 8> done{'B', 'S', 'H', 'D', 'O', 'N', 'E', '1'};
constexpr std::array<Day, 7> intervals{0, 1, 3, 7, 14, 30, 60};
constexpr uint16_t practiceFlag = static_cast<uint16_t>(TrackFlag::Practice);
constexpr uint16_t undatedFlag = static_cast<uint16_t>(TrackFlag::Undated);
constexpr size_t chunk = 512;
constexpr auto maxGeneration = std::numeric_limits<uint64_t>::max();

bool realDay(Day day) { return day >= firstDay && day <= lastDay; }

class Writer {
 public:
  explicit Writer(uint8_t* bytes) : current_(bytes) {}

  void word(uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) {
      *current_++ = static_cast<uint8_t>(value);
      value >>= 8;
    }
  }

  void array(std::span<const uint8_t> data) { current_ = std::copy(data.begin(), data.end(), current_); }

 private:
  uint8_t* current_;
};

class Reader {
 public:
  explicit Reader(const uint8_t* bytes) : bytes_(bytes) {}

  uint64_t word(unsigned width) {
    uint64_t result = 0;
    for (unsigned i = 0; i < width; ++i) result |= uint64_t{*bytes_++} << (8 * i);
    return result;
  }

  Day day() {
    const auto value = static_cast<int64_t>(word(4));
    return static_cast<Day>(value <= INT32_MAX ? value : value - (int64_t{1} << 32));
  }

  template <size_t Size>
  std::array<uint8_t, Size> array() {
    std::array<uint8_t, Size> result{};
    std::copy_n(bytes_, Size, result.begin());
    bytes_ += Size;
    return result;
  }

 private:
  const uint8_t* bytes_;
};

void putTrack(Writer& out, const TrackState& track) {
  out.word(track.stage, 1);
  out.word(static_cast<uint8_t>(track.rating), 1);
  out.word(track.flags, 2);
  out.word(static_cast<uint32_t>(track.due), 4);
  out.word(static_cast<uint32_t>(track.assessed), 4);
  out.word(track.again, 4);
  out.word(track.almost, 4);
  out.word(track.gotIt, 4);
  out.word(track.commit, 8);
  out.word(track.practice, 4);
  out.word(0, 4);
}

bool getTrack(Reader& rd, TrackState& track, const Snapshot& parent) {
  track.stage = static_cast<uint8_t>(rd.word(1));
  track.rating = static_cast<Rating>(rd.word(1));
  track.flags = static_cast<uint16_t>(rd.word(2));
  track.due = rd.day();
  track.assessed = rd.day();
  track.again = static_cast<uint32_t>(rd.word(4));
  track.almost = static_cast<uint32_t>(rd.word(4));
  track.gotIt = static_cast<uint32_t>(rd.word(4));
  track.commit = rd.word(8);
  track.practice = static_cast<uint32_t>(rd.word(4));
  if (rd.word(4) != 0 || track.stage >= intervals.size() || track.rating > Rating::GotIt ||
      (track.flags & ~(practiceFlag | undatedFlag)) != 0 || track.commit > parent.generation) {
    return false;
  }
  if (track.due != noDay && (track.due < firstDay || track.due > lastDay + intervals.back() ||
                             parent.highest == noDay || track.due > parent.highest + intervals.back())) {
    return false;
  }
  if (track.assessed != noDay && (!realDay(track.assessed) || track.assessed > parent.highest)) return false;
  const uint64_t total = uint64_t{track.again} + track.almost + track.gotIt;
  if (track.rating == Rating::None) {
    return track.stage == 0 && track.due == noDay && track.assessed == noDay && track.flags == 0 && track.commit == 0 &&
           total == 0 && track.practice == 0;
  }
  if (track.commit == 0 || track.practice > total || (track.due == noDay && track.stage != 0) ||
      ((track.flags & undatedFlag) != 0) != (track.assessed == noDay) ||
      ((track.flags & practiceFlag) != 0 && (track.assessed != noDay || track.practice == 0))) {
    return false;
  }
  const bool latestPractice = (track.flags & practiceFlag) != 0;
  if (!latestPractice) {
    // Offline date repair can clamp due to assessed or make assessed absent.
    // It keeps the fact that this latest assessment scheduled the track.
    if (track.due == noDay) return false;
    const bool dated = track.assessed != noDay;
    const Day interval = track.rating == Rating::Almost ? 1 : intervals[track.stage];
    if (dated && (track.due < track.assessed || track.due > track.assessed + interval)) return false;
    if (track.rating == Rating::Again && track.stage != 0) return false;
    if (track.rating == Rating::Almost && (track.stage == 0 || track.stage == 6)) return false;
    if (track.rating == Rating::GotIt && track.stage == 0) return false;
  }
  switch (track.rating) {
    case Rating::None:
      return false;
    case Rating::Again:
      return track.again != 0;
    case Rating::Almost:
      return track.almost != 0;
    case Rating::GotIt:
      return track.gotIt != 0;
  }
  return false;
}

void increment(uint32_t& value) {
  if (value != UINT32_MAX) ++value;
}

bool same(const SlotBytes& a, const SlotBytes& b) { return a.probe == b.probe && a.bytes == b.bytes; }

}  // namespace

Day studyDay(CivilDate date) {
  constexpr unsigned lengths[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const auto leap = [](int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); };
  if (date.year < 2024 || date.year > 2099 || date.month < 1 || date.month > 12 || date.day < 1 ||
      date.day > lengths[date.month - 1] + static_cast<unsigned>(date.month == 2 && leap(date.year))) {
    return noDay;
  }
  Day result = firstDay;
  for (int year = 2024; year < date.year; ++year) result += 365 + leap(year);
  for (unsigned month = 1; month < date.month; ++month) {
    result += static_cast<Day>(lengths[month - 1]) + (month == 2 && leap(date.year));
  }
  return result + static_cast<Day>(date.day) - 1;
}

TrackState& ItemState::track(Track value) { return value == Track::Recognition ? recognition : pronunciation; }

const TrackState& ItemState::track(Track value) const {
  return value == Track::Recognition ? recognition : pronunciation;
}

const ItemState* Snapshot::find(const Id& id) const {
  const auto pos = std::lower_bound(records.begin(), records.end(), id,
                                    [](const ItemState& row, const Id& key) { return row.id < key; });
  return pos != records.end() && pos->id == id ? &*pos : nullptr;
}

uint32_t crc32(const uint8_t* data, size_t size) {
  uint32_t value = UINT32_MAX;
  for (size_t i = 0; i < size; ++i) {
    value ^= data[i];
    for (int bit = 0; bit < 8; ++bit) value = (value >> 1) ^ (0xEDB88320u & (0u - (value & 1u)));
  }
  return ~value;
}

bool Snapshot::copyFrom(const Snapshot& source) {
  if (!records.prepare(source.records.size()) || !records.assign(source.records.view())) return false;
  space = source.space;
  manifest = source.manifest;
  generation = source.generation;
  highest = source.highest;
  return true;
}

EncodeResult encode(const Snapshot& snapshot, Bytes& bytes) {
  bytes.clear();
  if (snapshot.generation == 0) return EncodeResult::Invalid;
  const size_t payload = recordSize * snapshot.records.size();
  const size_t size = headerSize + payload + footerSize;
  if (!bytes.prepare(size) || !bytes.resize(size)) return EncodeResult::Allocation;
  Writer writer(bytes.data());
  writer.array(magic);
  writer.word(1, 2);
  writer.word(headerSize, 2);
  writer.word(payload, 4);
  writer.word(snapshot.generation, 8);
  writer.array(snapshot.space);
  writer.word(1, 2);
  writer.word(snapshot.records.size(), 2);
  writer.word(static_cast<uint32_t>(snapshot.highest), 4);
  writer.array(snapshot.manifest);
  writer.word(crc32(bytes.data(), headerSize - 4), 4);
  for (const auto& row : snapshot.records) {
    writer.array(row.id);
    putTrack(writer, row.recognition);
    putTrack(writer, row.pronunciation);
  }
  writer.word(crc32(bytes.data() + headerSize, payload), 4);
  writer.array(done);
  writer.word(snapshot.generation, 8);
  return EncodeResult::Ok;
}

static Decoded decodeSnapshot(std::span<const uint8_t> data, const Id& space, bool materialize) {
  if (data.size() < magic.size() + 2 || !std::equal(magic.begin(), magic.end(), data.begin())) {
    return {SlotState::Corrupt};
  }

  Reader rd(data.data() + magic.size());
  if (rd.word(2) != 1) return {SlotState::Incompatible};
  if (data.size() < headerSize + footerSize || data.size() > maxSnapshot || rd.word(2) != headerSize) {
    return {SlotState::Corrupt};
  }
  const auto payload = rd.word(4);
  Snapshot snapshot;
  snapshot.generation = rd.word(8);
  snapshot.space = rd.array<16>();
  const auto scheduler = rd.word(2);
  const auto count = rd.word(2);
  snapshot.highest = rd.day();
  snapshot.manifest = rd.array<32>();
  if (rd.word(4) != crc32(data.data(), headerSize - 4) || snapshot.generation == 0 || count > maxItems ||
      payload != count * recordSize || data.size() != headerSize + payload + footerSize) {
    return {SlotState::Corrupt};
  }
  Reader footer(data.data() + headerSize + payload);
  if (footer.word(4) != crc32(data.data() + headerSize, payload) || footer.array<8>() != done ||
      footer.word(8) != snapshot.generation)
    return {SlotState::Corrupt};
  if (scheduler != 1 || snapshot.space != space) return {SlotState::Incompatible};
  if (snapshot.highest != noDay && !realDay(snapshot.highest)) return {SlotState::Corrupt};

  if (materialize && (!snapshot.records.prepare(count) || !snapshot.records.resize(count))) {
    // The caller must distinguish a resource error from evidence of corruption.
    return {SlotState::Ambiguous, std::nullopt, true};
  }
  std::optional<Id> previous;
  for (size_t i = 0; i < count; ++i) {
    ItemState row{rd.array<16>()};
    if ((previous && *previous >= row.id) || !getTrack(rd, row.recognition, snapshot) ||
        !getTrack(rd, row.pronunciation, snapshot)) {
      return {SlotState::Corrupt};
    }
    previous = row.id;
    if (materialize) snapshot.records[i] = row;
  }
  return {SlotState::Valid, std::move(snapshot)};
}

Decoded decode(std::span<const uint8_t> data, const Id& space) { return decodeSnapshot(data, space, true); }

AssessResult assess(Snapshot& snapshot, const Id& id, Track track, Rating rating, Day day, const Digest& manifest) {
  if (rating <= Rating::None || rating > Rating::GotIt || (day != noDay && (!realDay(day) || day < snapshot.highest)))
    return AssessResult::Invalid;
  if (snapshot.generation == maxGeneration) return AssessResult::Exhausted;

  auto pos = std::lower_bound(snapshot.records.begin(), snapshot.records.end(), id,
                              [](const ItemState& row, const Id& key) { return row.id < key; });
  if (pos == snapshot.records.end() || pos->id != id) {
    if (snapshot.records.size() == maxItems) return AssessResult::Capacity;
    const auto index = static_cast<size_t>(pos - snapshot.records.begin());
    if (!snapshot.records.prepare(snapshot.records.size() + 1) || !snapshot.records.insert(index, ItemState{id})) {
      return AssessResult::Allocation;
    }
    pos = snapshot.records.begin() + index;
  }
  auto& state = pos->track(track);
  const bool dated = day != noDay;
  ++snapshot.generation;
  state.commit = snapshot.generation;
  state.flags = dated ? 0 : practiceFlag | undatedFlag;
  state.assessed = day;
  state.rating = rating;
  if (!dated) increment(state.practice);
  switch (rating) {
    case Rating::None:
      break;
    case Rating::Again:
      increment(state.again);
      if (dated) {
        state.stage = 0;
        state.due = day;
      }
      break;
    case Rating::Almost:
      increment(state.almost);
      if (dated) {
        state.stage = std::max(1, state.stage - 1);
        state.due = day + 1;
      }
      break;
    case Rating::GotIt:
      increment(state.gotIt);
      if (dated) {
        state.stage = std::min(6, state.stage + 1);
        state.due = day + intervals[state.stage];
      }
      break;
  }
  if (dated) snapshot.highest = day;
  snapshot.manifest = manifest;
  return AssessResult::Applied;
}

bool makePass(const Snapshot& snapshot, std::span<const Id> editorialOrder, Track track, Day day, Pass& queue) {
  queue.clear();
  if (!queue.prepare(editorialOrder.size())) return false;
  if (day == noDay) return queue.assign(editorialOrder);
  const auto due = [&](const Id& id) {
    const auto* row = snapshot.find(id);
    return row ? row->track(track).due : noDay;
  };
  for (const auto& id : editorialOrder) {
    const Day date = due(id);
    if (date != noDay && date <= day && !queue.append(id)) return false;
  }
  std::sort(queue.begin(), queue.end(), [&](const Id& a, const Id& b) {
    const Day left = due(a), right = due(b);
    return left != right ? left < right : a < b;
  });
  for (const auto& id : editorialOrder) {
    if (due(id) == noDay && !queue.append(id)) return false;
  }
  return true;
}

Inspection inspect(const MediaView& view, const Id& space) {
  Inspection result;
  if (view.allocationFailed) {
    result.issue = Issue::Allocation;
    return result;
  }
  if (!view.medium) return result;
  std::array<Decoded, 2> checked{};
  for (size_t i = 0; i < checked.size(); ++i) {
    switch (view.slots[i].probe) {
      case Probe::Absent:
        checked[i] = {SlotState::Absent};
        break;
      case Probe::Ambiguous:
        checked[i] = {SlotState::Ambiguous};
        break;
      case Probe::Present:
        checked[i] = decodeSnapshot(view.slots[i].bytes.view(), space, false);
        break;
    }
    result.slots[i] = checked[i].state;
  }

  const auto [a, b] = result.slots;
  const bool validA = a == SlotState::Valid, validB = b == SlotState::Valid;
  if (a == SlotState::Ambiguous || b == SlotState::Ambiguous) return result;
  if (a == SlotState::Incompatible || b == SlotState::Incompatible) {
    result.issue = Issue::Incompatible;
    return result;
  }
  if (a == SlotState::Absent && b == SlotState::Absent) {
    result.access = Access::NeedsStart;
    result.issue = Issue::None;
    return result;
  }
  if (!validA && !validB) {
    result.issue = Issue::NoValid;
    return result;
  }
  if (validA && validB && checked[0].snapshot->generation == checked[1].snapshot->generation &&
      view.slots[0].bytes != view.slots[1].bytes) {
    result.issue = Issue::Conflict;
    return result;
  }
  const auto active =
      !validA || (validB && checked[1].snapshot->generation > checked[0].snapshot->generation) ? Slot::B : Slot::A;
  auto selected = decode(view.slots[slotIndex(active)].bytes.view(), space);
  if (!selected.snapshot) {
    result.issue = selected.allocationFailed ? Issue::Allocation : Issue::Ambiguous;
    return result;
  }
  result.active = active;
  result.snapshot = std::move(selected.snapshot);
  result.access = Access::Writable;
  result.issue = Issue::None;
  const auto peer = result.slots[slotIndex(otherSlot(active))];
  if (result.snapshot->generation == maxGeneration) {
    result.issue = Issue::Exhausted;
  } else if (peer == SlotState::Absent && result.snapshot->generation != 1) {
    result.issue = Issue::MissingPeer;
  } else if (peer == SlotState::Corrupt) {
    result.issue = Issue::InvalidPeer;
  }
  if (result.issue != Issue::None) result.access = Access::ReadOnly;
  return result;
}

Progress::Progress(ProgressStorage& storage, const Id& space, const Digest& manifest)
    : storage_(storage), manifest_(manifest) {
  empty_.space = space;
  empty_.manifest = manifest;
}

Progress::~Progress() { interrupt(); }

void Progress::open() {
  interrupt();
  opened_ = {};
  candidate_.records.clear();
  lease_.reset();
  bytes_.clear();
  saving_ = Saving::Idle;
  original_ = storage_.observe();
  opened_ = inspect(original_, empty_.space);
  if (original_.allocationFailed || !original_.medium) return;
  if (original_.medium != seenMedium_) {
    seenMedium_ = original_.medium;
    seenPresent_ = {};
  }
  for (size_t i = 0; i < original_.slots.size(); ++i) {
    const auto probe = original_.slots[i].probe;
    if (seenPresent_[i] && probe == Probe::Absent) {
      // Keep the independently observed classifications for the error UI.
      opened_.access = Access::Blocked;
      opened_.issue = Issue::Ambiguous;
    }
    if (probe == Probe::Present) seenPresent_[i] = true;
  }
}

bool Progress::startNew() {
  if (opened_.access != Access::NeedsStart) return false;
  opened_.access = Access::Writable;
  return true;
}

const Snapshot& Progress::visibleSnapshot() const { return opened_.snapshot ? *opened_.snapshot : empty_; }

bool Progress::canSave() const {
  return opened_.access == Access::Writable && saving_ != Saving::Uncertain && saving_ != Saving::Writing;
}

AssessResult Progress::save(const Id& id, Track track, Rating rating, Day day) {
  if (!canSave()) return AssessResult::Invalid;
  if (!candidate_.copyFrom(visibleSnapshot())) return AssessResult::Allocation;
  const auto result = assess(candidate_, id, track, rating, day, manifest_);
  if (result != AssessResult::Applied) {
    if (result == AssessResult::Capacity || result == AssessResult::Exhausted) opened_.access = Access::ReadOnly;
    return result;
  }
  const auto encoded = encode(candidate_, bytes_);
  if (encoded != EncodeResult::Ok) {
    return encoded == EncodeResult::Allocation ? AssessResult::Allocation : AssessResult::Invalid;
  }
  target_ = opened_.active ? otherSlot(*opened_.active) : Slot::A;
  phase_ = Phase::Begin;
  lease_.reset();
  offset_ = 0;
  saving_ = Saving::Writing;
  return result;
}

bool Progress::unchangedPeer(const MediaView& actual) const {
  const size_t peer = slotIndex(otherSlot(target_));
  return !actual.allocationFailed && actual.medium && actual.medium == original_.medium &&
         same(actual.slots[peer], original_.slots[peer]);
}

bool Progress::candidateVisible(const MediaView& actual) const {
  const auto& slot = actual.slots[slotIndex(target_)];
  // Exact comparison to the internally encoded candidate verifies all bytes,
  // including the checksums and commit footer, without a digest collision.
  return unchangedPeer(actual) && slot.probe == Probe::Present && slot.bytes == bytes_;
}

Saving Progress::acknowledge(MediaView actual) {
  original_ = std::move(actual);
  if (!opened_.snapshot) opened_.snapshot.emplace();
  std::swap(*opened_.snapshot, candidate_);
  candidate_.records.clear();
  opened_.active = target_;
  opened_.slots[slotIndex(target_)] = SlotState::Valid;
  opened_.issue = Issue::None;
  if (opened_.snapshot->generation == maxGeneration) {
    opened_.access = Access::ReadOnly;
    opened_.issue = Issue::Exhausted;
  }
  bytes_.clear();
  lease_.reset();
  saving_ = Saving::VerifiedVisible;
  return saving_;
}

Saving Progress::uncertain() {
  if (handleOpen_) {
    handleOpen_ = false;
    storage_.close(*lease_);
  }
  saving_ = Saving::Uncertain;
  return saving_;
}

Saving Progress::step() {
  if (saving_ != Saving::Writing) return saving_;
  switch (phase_) {
    case Phase::Begin:
      // Keep a previous lease until a retry successfully acquires its own.
      if (const auto next = storage_.begin(original_, target_)) {
        lease_ = next;
        seenPresent_[slotIndex(target_)] = true;
        handleOpen_ = true;
        phase_ = Phase::Data;
      } else {
        return uncertain();
      }
      break;
    case Phase::Data: {
      const size_t count = std::min(chunk, bytes_.size() - offset_);
      if (storage_.write(*lease_, bytes_.data() + offset_, count) != count) return uncertain();
      offset_ += count;
      if (offset_ == bytes_.size()) phase_ = Phase::Flush;
      break;
    }
    case Phase::Flush:
      if (!storage_.flush(*lease_)) return uncertain();
      phase_ = Phase::Close;
      break;
    case Phase::Close:
      handleOpen_ = false;
      if (!storage_.close(*lease_)) return uncertain();
      offset_ = 0;
      phase_ = Phase::Readback;
      break;
    case Phase::Readback: {
      std::array<uint8_t, chunk> reread{};
      const size_t count = std::min(chunk, bytes_.size() - offset_);
      if (storage_.readback(*lease_, offset_, reread.data(), count) != count ||
          !std::equal(reread.begin(), reread.begin() + count, bytes_.data() + offset_))
        return uncertain();
      offset_ += count;
      if (offset_ == bytes_.size()) phase_ = Phase::EndRead;
      break;
    }
    case Phase::EndRead: {
      uint8_t tail = 0;
      if (storage_.readback(*lease_, offset_, &tail, 1) != 0) return uncertain();
      phase_ = Phase::Verify;
      break;
    }
    case Phase::Verify: {
      auto view = storage_.observe();
      if (!candidateVisible(view)) return uncertain();
      return acknowledge(std::move(view));
    }
  }
  return saving_;
}

Saving Progress::reconcile() {
  if (saving_ != Saving::Uncertain) return saving_;
  // Inspect both slots before a retry. Only the same candidate or an owned,
  // incomplete target on the same medium can resolve this transaction.
  auto view = storage_.observe();
  if (candidateVisible(view)) return acknowledge(std::move(view));
  if (!unchangedPeer(view)) return saving_;
  const auto& target = view.slots[slotIndex(target_)];
  if (target.probe == Probe::Ambiguous) return saving_;
  if (lease_) {
    if (target.probe != Probe::Present ||
        decodeSnapshot(target.bytes.view(), empty_.space, false).state != SlotState::Corrupt ||
        !storage_.ownsPartial(*lease_, view, target_))
      return saving_;
  } else if (view.observation != original_.observation || !same(target, original_.slots[slotIndex(target_)])) {
    return saving_;
  }

  // Expected bytes for compare-and-replace must now describe the observed
  // partial target, while the original active peer remains untouched.
  original_ = std::move(view);
  offset_ = 0;
  phase_ = Phase::Begin;
  saving_ = Saving::Writing;
  return saving_;
}

void Progress::interrupt() {
  if (saving_ == Saving::Writing) uncertain();
}

CorrectionResult correctFutureDate(const Snapshot& source, Day correctDay, Snapshot& result) {
  if (&source == &result || !realDay(correctDay) || correctDay >= source.highest || source.generation == 0 ||
      source.generation == maxGeneration) {
    return CorrectionResult::Invalid;
  }
  if (!result.copyFrom(source)) return CorrectionResult::Allocation;
  ++result.generation;
  result.highest = correctDay;
  for (auto& row : result.records) {
    for (auto* track : {&row.recognition, &row.pronunciation}) {
      if (track->due > correctDay) track->due = correctDay;
      if (track->assessed > correctDay) {
        track->assessed = noDay;
        track->flags |= undatedFlag;
      }
    }
  }
  return CorrectionResult::Ok;
}

}  // namespace bushuo
