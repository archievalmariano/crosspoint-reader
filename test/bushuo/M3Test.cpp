#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

#include "Progress.h"
#include "Review.h"

namespace {
using namespace bushuo;
const Id space{9, 8};
const Digest manifest{7, 6};
const Id apple{1}, tea{2}, water{3}, rice{4};

const char* testName = "";
std::optional<std::pair<Screen, bool>> matrixCase;

void check(bool condition, const char* expression, int line) {
  if (condition) return;
  std::cerr << testName;
  if (matrixCase) {
    std::cerr << " screen " << static_cast<int>(matrixCase->first) << (matrixCase->second ? " Back" : " action");
  }
  std::cerr << " line " << line << ": " << expression << '\n';
  std::exit(1);
}
#define CHECK(...) check(bool(__VA_ARGS__), #__VA_ARGS__, __LINE__)

Bytes copyBytes(std::span<const uint8_t> source, size_t extra = 0) {
  Bytes copy;
  CHECK(copy.prepare(source.size() + extra) && copy.assign(source));
  return copy;
}

Bytes bytesOf(std::initializer_list<uint8_t> source) { return copyBytes({source.begin(), source.size()}); }

SlotBytes copySlot(const SlotBytes& slot) { return {slot.probe, copyBytes(slot.bytes.view())}; }

Bytes encode(const Snapshot& snapshot) {
  Bytes bytes;
  CHECK(bushuo::encode(snapshot, bytes) == EncodeResult::Ok);
  return bytes;
}

std::vector<Id> makePass(const Snapshot& snapshot, std::initializer_list<Id> ids, Track track, Day day) {
  Pass pass;
  CHECK(bushuo::makePass(snapshot, {ids.begin(), ids.size()}, track, day, pass));
  return {pass.begin(), pass.end()};
}

enum class Fault { None, Begin, Write, Flush, Close, Read, ShortRead, BadRead, Observe, Allocation };
struct MemoryStorage : ProgressStorage {
  MediaView view{1, 0, {{{Probe::Absent, {}}, {Probe::Absent, {}}}}};
  Slot active = Slot::A;
  std::optional<uint64_t> leaseMedium;
  std::array<uint64_t, 2> version{};
  uint64_t peerVersion = 0;
  uint64_t lease = 0;
  uint64_t owner = 0;
  bool opened = false;
  Fault fault = Fault::None;
  size_t budget = maxSnapshot;
  size_t readStarts = 0;
  size_t writes = 0;

  void external(Slot slot, SlotBytes bytes) {
    view.slots[slotIndex(slot)] = std::move(bytes);
    ++version[slotIndex(slot)];
    ++view.observation;
    if (active == slot) owner = 0;
  }

  bool take(Fault event) {
    if (fault != event) return false;
    fault = Fault::None;
    return true;
  }

  MediaView observe() override {
    if (take(Fault::Allocation)) {
      MediaView error;
      error.allocationFailed = true;
      return error;
    }
    if (take(Fault::Observe)) return {};
    return {view.medium, view.observation, {copySlot(view.slots[0]), copySlot(view.slots[1])}};
  }

  std::optional<Lease> begin(const MediaView& expected, Slot slot) override {
    if (take(Fault::Begin) || !expected.medium || expected.medium != view.medium ||
        expected.observation != view.observation || opened)
      return std::nullopt;
    for (size_t i = 0; i < view.slots.size(); ++i) {
      if (expected.slots[i].probe != view.slots[i].probe || expected.slots[i].bytes != view.slots[i].bytes) {
        return std::nullopt;
      }
    }
    active = slot;
    leaseMedium = view.medium;
    peerVersion = version[slotIndex(otherSlot(active))];
    owner = ++lease;
    view.slots[slotIndex(slot)] = {Probe::Present, {}};
    ++view.observation;
    opened = true;
    return lease;
  }

  bool authorized(Lease token) const {
    return token == owner && leaseMedium == view.medium && peerVersion == version[slotIndex(otherSlot(active))];
  }

  size_t write(Lease token, const uint8_t* bytes, size_t count) override {
    if (!authorized(token) || !opened || take(Fault::Write)) return 0;
    const size_t written = std::min(budget, count);
    budget -= written;
    auto& target = view.slots[slotIndex(active)].bytes;
    const auto start = target.size();
    if (!target.prepare(start + written) || !target.resize(start + written)) return 0;
    std::copy_n(bytes, written, target.data() + start);
    ++writes;
    ++view.observation;
    return written;
  }

  bool flush(Lease token) override { return authorized(token) && opened && !take(Fault::Flush); }

  bool close(Lease token) noexcept override {
    const bool valid = opened && token == lease;
    opened = false;
    return valid && authorized(token) && !take(Fault::Close);
  }

  std::optional<size_t> readback(Lease token, size_t offset, uint8_t* bytes, size_t count) override {
    if (!authorized(token) || opened || take(Fault::Read)) return std::nullopt;
    if (offset == 0) ++readStarts;
    const auto& target = view.slots[slotIndex(active)].bytes;
    if (offset > target.size()) return std::nullopt;
    count = std::min(count, target.size() - offset);
    if (count && take(Fault::ShortRead)) --count;
    std::copy_n(target.data() + offset, count, bytes);
    if (count && take(Fault::BadRead)) bytes[0] ^= 1;
    return count;
  }

  bool ownsPartial(Lease token, const MediaView& observed, Slot slot) override {
    return !opened && owner != 0 && authorized(token) && slot == active && observed.medium == view.medium &&
           observed.observation == view.observation;
  }
};

// Model a medium with a write-back cache. A successful flush or close may
// drain to that cache only. Writeback can persist one slot ahead of its peer.
struct CachedStorage : MemoryStorage {
  enum class Drain { CacheOnly, Durable };
  explicit CachedStorage(Drain flushMode, Drain closeMode = Drain::CacheOnly)
      : flushMode(flushMode), closeMode(closeMode) {}

  const Drain flushMode;
  const Drain closeMode;
  std::array<SlotBytes, 2> durable{{{Probe::Absent, {}}, {Probe::Absent, {}}}};
  bool readFromCache = true;
  bool requireDurablePeer = false;

  std::optional<Lease> begin(const MediaView& expected, Slot slot) override {
    const auto peer = slotIndex(otherSlot(slot));
    if (requireDurablePeer && expected.slots[slotIndex(slot)].probe == Probe::Present &&
        (durable[peer].probe != Probe::Present || durable[peer].bytes != expected.slots[peer].bytes)) {
      return std::nullopt;
    }
    return MemoryStorage::begin(expected, slot);
  }

  bool flush(Lease token) override {
    if (!MemoryStorage::flush(token)) return false;
    if (flushMode == Drain::Durable) persist(active);
    return true;
  }

  bool close(Lease token) noexcept override {
    if (!MemoryStorage::close(token)) return false;
    if (closeMode == Drain::Durable) persist(active);
    return true;
  }

  std::optional<size_t> readback(Lease token, size_t offset, uint8_t* bytes, size_t count) override {
    if (readFromCache) return MemoryStorage::readback(token, offset, bytes, count);
    if (!authorized(token) || opened) return std::nullopt;
    const auto& source = durable[slotIndex(active)];
    if (source.probe != Probe::Present || offset > source.bytes.size()) return std::nullopt;
    count = std::min(count, source.bytes.size() - offset);
    if (count != 0) std::copy_n(source.bytes.data() + offset, count, bytes);
    return count;
  }

  void persist(Slot slot) { durable[slotIndex(slot)] = copySlot(view.slots[slotIndex(slot)]); }

  void persistTruncated(Slot slot, size_t count) {
    const auto& cached = view.slots[slotIndex(slot)];
    CHECK(cached.probe == Probe::Present && count < cached.bytes.size());
    durable[slotIndex(slot)] = {Probe::Present, copyBytes(cached.bytes.view().first(count))};
  }

  void powerLoss() {
    opened = false;
    owner = 0;
    ++lease;
    external(Slot::A, copySlot(durable[0]));
    external(Slot::B, copySlot(durable[1]));
  }
};

Snapshot empty() {
  Snapshot value;
  value.space = space;
  value.manifest = manifest;
  return value;
}

Snapshot one(Day day = firstDay) {
  auto snapshot = empty();
  CHECK(assess(snapshot, tea, Track::Recognition, Rating::GotIt, day, manifest) == AssessResult::Applied);
  return snapshot;
}

SlotBytes stored(const Snapshot& snapshot) { return {Probe::Present, encode(snapshot)}; }

void drain(Progress& progress) {
  for (size_t step = 0; progress.saving() == Saving::Writing && step < 410; ++step) progress.step();
  CHECK(progress.saving() != Saving::Writing);
}

void storageDurability() {
  using Drain = CachedStorage::Drain;
  const auto durablePrior = stored(one());
  for (const auto& [flush, close, torn] : {
           std::tuple{Drain::CacheOnly, Drain::CacheOnly, false},
           std::tuple{Drain::CacheOnly, Drain::CacheOnly, true},
           std::tuple{Drain::Durable, Drain::CacheOnly, true},
           std::tuple{Drain::CacheOnly, Drain::Durable, true},
       }) {
    CachedStorage storage(flush, close);
    storage.external(Slot::A, copySlot(durablePrior));
    storage.persist(Slot::A);
    {
      Progress progress(storage, space, manifest);
      progress.open();
      CHECK(progress.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
      drain(progress);
      CHECK(progress.saving() == Saving::VerifiedVisible && progress.visibleSnapshot().generation == 2);
      CHECK(progress.visibleSnapshot().find(tea)->recognition.again == 1);
      const bool secondDurable = flush == Drain::Durable || close == Drain::Durable;
      CHECK(storage.durable[1].probe == (secondDurable ? Probe::Present : Probe::Absent));

      CHECK(progress.save(tea, Track::Pronunciation, Rating::GotIt, firstDay) == AssessResult::Applied);
      CHECK(progress.step() == Saving::Writing && storage.active == Slot::A);  // Replace the old durable slot.
      CHECK(progress.step() == Saving::Writing);  // Candidate written to cache, before its flush.
      const auto pending = decode(storage.view.slots[0].bytes, space);
      CHECK(pending.snapshot && pending.snapshot->generation == 3);
      if (torn) storage.persistTruncated(Slot::A, 32);
      storage.powerLoss();
    }
    Progress reboot(storage, space, manifest);
    reboot.open();
    if (flush == Drain::Durable || close == Drain::Durable) {
      CHECK(reboot.visibleSnapshot().generation == 2 && reboot.issue() == Issue::InvalidPeer && !reboot.canSave());
      CHECK(reboot.visibleSnapshot().find(tea)->recognition.again == 1);
      CHECK(reboot.visibleSnapshot().find(tea)->pronunciation.gotIt == 0);
    } else if (torn) {
      // Cache readback acknowledged B2, then replacing A persisted first.
      // One outage drops B2 and leaves the only durable snapshot torn.
      const auto after = inspect(storage.view, space);
      CHECK(after.slots[0] == SlotState::Corrupt && after.slots[1] == SlotState::Absent);
      CHECK(reboot.access() == Access::Blocked && reboot.issue() == Issue::NoValid && !reboot.canSave());
    } else {
      CHECK(reboot.visibleSnapshot().generation == 1 && reboot.visibleSnapshot().find(tea)->recognition.again == 0);
    }
  }

  CachedStorage storage(Drain::CacheOnly);
  storage.readFromCache = false;
  Progress first(storage, space, manifest);
  first.open();
  CHECK(first.startNew());
  CHECK(first.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
  drain(first);
  CHECK(first.saving() == Saving::Uncertain && first.visibleSnapshot().generation == 0);
  CHECK(storage.durable[0].probe == Probe::Absent);
  CHECK(decode(storage.view.slots[0].bytes, space).state == SlotState::Valid);
}

void preserveDurablePeer() {
  CachedStorage storage(CachedStorage::Drain::CacheOnly);
  storage.requireDurablePeer = true;
  const auto first = stored(one());
  storage.external(Slot::A, copySlot(first));
  storage.persist(Slot::A);
  {
    Progress progress(storage, space, manifest);
    progress.open();
    CHECK(progress.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
    drain(progress);
    CHECK(progress.saving() == Saving::VerifiedVisible && progress.visibleSnapshot().generation == 2);
    CHECK(storage.durable[1].probe == Probe::Absent);
    CHECK(progress.save(tea, Track::Pronunciation, Rating::GotIt, firstDay) == AssessResult::Applied);
    CHECK(progress.step() == Saving::Uncertain);
    CHECK(storage.view.slots[0].bytes == first.bytes && storage.durable[0].bytes == first.bytes);
    CHECK(progress.reconcile() == Saving::Writing);
    CHECK(progress.step() == Saving::Uncertain && storage.writes == 1);

    storage.persist(Slot::B);  // Proven ordering in this model only.
    CHECK(progress.reconcile() == Saving::Writing);
    CHECK(progress.step() == Saving::Writing && storage.active == Slot::A);
    CHECK(progress.step() == Saving::Writing);
    storage.persistTruncated(Slot::A, 32);
    storage.powerLoss();
  }
  Progress restart(storage, space, manifest);
  restart.open();
  CHECK(restart.access() == Access::ReadOnly && restart.issue() == Issue::InvalidPeer);
  CHECK(restart.visibleSnapshot().generation == 2);
  CHECK(restart.visibleSnapshot().find(tea)->recognition.again == 1);
  CHECK(restart.visibleSnapshot().find(tea)->pronunciation.gotIt == 0);
}

void moveTo(Review& review, Saving state = Saving::VerifiedVisible) {
  for (size_t step = 0; review.screen() == Screen::Saving && step < 410; ++step) review.stepSave();
  CHECK(review.screen() != Screen::Saving);
  CHECK(review.saveUncertain() == (state == Saving::Uncertain));
}

void fixCrc(Bytes& bytes, size_t offset, uint32_t value) {
  for (size_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
}

void wire() {
  CHECK(crc32(reinterpret_cast<const uint8_t*>("123456789"), 9) == 0xcbf43926);
  const Bytes bytes = encode(one());
  CHECK(bytes.size() == 200);
  CHECK(std::string(bytes.begin(), bytes.begin() + 8) == "BSHST001");
  CHECK(bytes[8] == 1 && bytes[9] == 0 && bytes[10] == 84 && bytes[12] == 96 && bytes[16] == 1);
  CHECK(bytes[24] == 9 && bytes[40] == 1 && bytes[42] == 1 && bytes[44] == 11 && bytes[45] == 77);
  CHECK(bytes[48] == 7 && bytes[84] == 2 && bytes[100] == 1 && bytes[101] == 3 && bytes[104] == 12);
  CHECK(bytes[149] == 0 && bytes[147] == 0x80);
  CHECK(std::string(bytes.begin() + 184, bytes.begin() + 192) == "BSHDONE1");
  const auto roundtrip = decode(bytes, space);
  CHECK(roundtrip.state == SlotState::Valid && encode(*roundtrip.snapshot) == bytes);
  CHECK(decode(bytes, Id{8}).state == SlotState::Incompatible);
  for (size_t len = 0; len < bytes.size(); ++len) {
    CHECK(decode(bytes.view().first(len), space).state == SlotState::Corrupt);
  }
  for (size_t offset : {0, 10, 12, 16, 24, 40, 42, 44, 48, 80, 84, 100, 101, 106, 130, 140, 180, 184, 192}) {
    auto bad = copyBytes(bytes.view(), 1);
    bad[offset] ^= 1;
    CHECK(decode(bad, space).state == SlotState::Corrupt);
  }
  auto bad = copyBytes(bytes.view(), 1);
  CHECK(bad.append(0));
  CHECK(decode(bad, space).state == SlotState::Corrupt);
  CHECK(bad.assign(bytes.view()));
  bad[8] = 2;
  CHECK(decode(bad, space).state == SlotState::Incompatible);
  CHECK(bad.assign(bytes.view()));
  bad[40] = 2;
  fixCrc(bad, 80, crc32(bad.data(), 80));
  CHECK(decode(bad, space).state == SlotState::Incompatible);

  for (const auto [offset, value] :
       std::array<std::pair<size_t, uint8_t>, 6>{{{100, 7}, {101, 4}, {102, 4}, {125, 1}, {132, 2}, {136, 1}}}) {
    CHECK(bad.assign(bytes.view()));
    bad[offset] = value;
    fixCrc(bad, 180, crc32(bad.data() + 84, 96));
    CHECK(decode(bad, space).state == SlotState::Corrupt);
  }
  auto duplicate = one();
  CHECK(duplicate.records.prepare(2) && duplicate.records.append(duplicate.records[0]));
  CHECK(decode(encode(duplicate), space).state == SlotState::Corrupt);
  duplicate.records[1].id = apple;
  CHECK(decode(encode(duplicate), space).state == SlotState::Corrupt);
}

void capacityAndWireSemantics() {
  Bytes workspace;
  CHECK(!workspace.resize(1) && !workspace.append(0));
  CHECK(workspace.prepare(1) && workspace.append(17));
  CHECK(!workspace.prepare(maxSnapshot + 2) && !workspace.append(18));
  CHECK(workspace == bytesOf({17}));
  CHECK(bushuo::encode(empty(), workspace) == EncodeResult::Invalid && workspace.empty());
  std::array<Id, maxWords + 1> oversized{};
  Pass output;
  CHECK(!bushuo::makePass(empty(), oversized, Track::Recognition, noDay, output) && output.empty());

  for (const auto& [rating, badStage, badDue] : {
           std::tuple{Rating::GotIt, 0, firstDay + 1},
           std::tuple{Rating::GotIt, 1, firstDay + 2},
           std::tuple{Rating::GotIt, 1, noDay},
           std::tuple{Rating::Almost, 6, firstDay + 1},
           std::tuple{Rating::Again, 1, firstDay},
           std::tuple{Rating::Again, 0, firstDay + 1},
       }) {
    auto state = empty();
    CHECK(assess(state, tea, Track::Recognition, rating, firstDay, manifest) == AssessResult::Applied);
    auto& track = state.records[0].recognition;
    track.stage = badStage;
    track.due = badDue;
    CHECK(decode(encode(state), space).state == SlotState::Corrupt);
  }
}

void calendar() {
  CHECK(studyDay({2024, 1, 1}) == 19723);
  CHECK(studyDay({2024, 2, 29}) == 19782);
  CHECK(studyDay({2024, 3, 1}) == 19783);
  CHECK(studyDay({2099, 12, 31}) == 47481);
  for (const auto date : {CivilDate{2023, 12, 31},
                          {2025, 2, 29},
                          {2024, 4, 31},
                          {2024, 13, 1},
                          {2024, 0, 1},
                          {2024, 1, 0},
                          {2100, 1, 1}}) {
    CHECK(studyDay(date) == noDay);
  }
  const char* oldTimezone = std::getenv("TZ");
  const std::optional<std::string> prior = oldTimezone ? std::optional<std::string>(oldTimezone) : std::nullopt;
  const std::time_t sameInstant = 1709254800;  // 2024-03-01 01:00 UTC
  CHECK(setenv("TZ", "UTC+8", 1) == 0);
  tzset();
  const auto west = *std::localtime(&sameInstant);
  CHECK(setenv("TZ", "UTC-14", 1) == 0);
  tzset();
  const auto east = *std::localtime(&sameInstant);
  const auto day = [](const std::tm& local) {
    return studyDay(
        {local.tm_year + 1900, static_cast<unsigned>(local.tm_mon + 1), static_cast<unsigned>(local.tm_mday)});
  };
  CHECK(day(west) == 19782 && day(east) == 19783);
  if (prior)
    setenv("TZ", prior->c_str(), 1);
  else
    unsetenv("TZ");
  tzset();
}

void scheduler() {
  auto state = empty();
  const Day day = firstDay + 100;
  const std::array<Day, 7> expected{1, 3, 7, 14, 30, 60, 60};
  for (size_t i = 0; i < expected.size(); ++i) {
    CHECK(assess(state, tea, Track::Recognition, Rating::GotIt, day, manifest) == AssessResult::Applied);
    CHECK(state.find(tea)->recognition.stage == std::min(i + 1, size_t{6}));
    CHECK(state.find(tea)->recognition.due == day + expected[i]);
  }
  CHECK(state.find(tea)->pronunciation.rating == Rating::None);
  CHECK(assess(state, tea, Track::Recognition, Rating::Almost, day, manifest) == AssessResult::Applied);
  CHECK(state.find(tea)->recognition.stage == 5 && state.find(tea)->recognition.due == day + 1);
  CHECK(assess(state, tea, Track::Recognition, Rating::Again, day, manifest) == AssessResult::Applied);
  CHECK(state.find(tea)->recognition.stage == 0 && state.find(tea)->recognition.due == day);
  CHECK(assess(state, apple, Track::Recognition, Rating::Almost, day, manifest) == AssessResult::Applied);
  CHECK(state.find(apple)->recognition.stage == 1);
  CHECK(assess(state, water, Track::Recognition, Rating::GotIt, noDay, manifest) == AssessResult::Applied);
  CHECK(state.find(water)->recognition.due == noDay && state.find(water)->recognition.practice == 1);
  CHECK(assess(state, tea, Track::Recognition, Rating::GotIt, noDay, manifest) == AssessResult::Applied);
  CHECK(state.find(tea)->recognition.due == day && state.find(tea)->recognition.assessed == noDay);
  CHECK(assess(state, tea, Track::Pronunciation, Rating::Again, day, manifest) == AssessResult::Applied);
  CHECK(state.find(tea)->pronunciation.again == 1 && state.find(tea)->recognition.gotIt == 8);
  CHECK(assess(state, tea, Track::Recognition, Rating::Again, day - 1, manifest) == AssessResult::Invalid);
  CHECK(makePass(state, {rice, apple, water, tea}, Track::Recognition, day) == std::vector<Id>{tea, rice, water});
  CHECK(makePass(state, {rice, tea, apple, water}, Track::Pronunciation, day) ==
        std::vector<Id>{tea, rice, apple, water});
  CHECK(makePass(state, {tea, apple}, Track::Recognition, day + 1) == std::vector<Id>{tea, apple});
  CHECK(makePass(state, {apple, tea, rice}, Track::Recognition, noDay) == std::vector<Id>{apple, tea, rice});
  CHECK(assess(state, rice, Track::Recognition, Rating::Again, day + 1, manifest) == AssessResult::Applied);
  CHECK(makePass(state, {rice, apple, tea}, Track::Recognition, day + 1) == std::vector<Id>{tea, apple, rice});
  CHECK(assess(state, tea, Track::Recognition, Rating::GotIt, lastDay, manifest) == AssessResult::Applied);
  CHECK(decode(encode(state), space).state == SlotState::Valid);
  auto saturated = one();
  saturated.records[0].recognition.gotIt = UINT32_MAX;
  saturated.records[0].recognition.practice = UINT32_MAX;
  CHECK(assess(saturated, tea, Track::Recognition, Rating::GotIt, noDay, manifest) == AssessResult::Applied);
  CHECK(saturated.records[0].recognition.gotIt == UINT32_MAX &&
        saturated.records[0].recognition.practice == UINT32_MAX);
}

void inspection() {
  MemoryStorage storage;
  CHECK(inspect(storage.view, space).access == Access::NeedsStart);
  const auto valid = one();
  storage.external(Slot::A, stored(valid));
  CHECK(inspect(storage.view, space).access == Access::Writable);
  Snapshot later;
  CHECK(later.copyFrom(valid));
  CHECK(assess(later, tea, Track::Recognition, Rating::Almost, firstDay, manifest) == AssessResult::Applied);
  storage.external(Slot::A, stored(later));
  CHECK(inspect(storage.view, space).issue == Issue::MissingPeer);
  storage.external(Slot::B, {Probe::Present, {}});
  CHECK(inspect(storage.view, space).issue == Issue::InvalidPeer);
  storage.external(Slot::B, {Probe::Ambiguous, {}});
  CHECK(inspect(storage.view, space).issue == Issue::Ambiguous);
  storage.external(Slot::B, stored(valid));
  CHECK(inspect(storage.view, space).snapshot->generation == 2);
  storage.external(Slot::B, stored(later));
  CHECK(inspect(storage.view, space).access == Access::Writable);
  later.manifest[0] ^= 1;
  storage.external(Slot::B, stored(later));
  CHECK(inspect(storage.view, space).issue == Issue::Conflict);
  later.space = Id{42};
  storage.external(Slot::B, stored(later));
  CHECK(inspect(storage.view, space).issue == Issue::Incompatible);
  storage.external(Slot::A, {Probe::Absent, {}});
  storage.external(Slot::B, {Probe::Present, bytesOf({1})});
  const auto interrupted = inspect(storage.view, space);
  CHECK(interrupted.issue == Issue::NoValid && interrupted.slots[0] == SlotState::Absent &&
        interrupted.slots[1] == SlotState::Corrupt);
  storage.external(Slot::A, stored(valid));
  storage.external(Slot::B, {Probe::Absent, {}});
  Progress progress(storage, space, manifest);
  progress.open();
  CHECK(progress.canSave());
  storage.external(Slot::B, stored(one()));
  progress.open();
  storage.external(Slot::B, {Probe::Absent, {}});
  progress.open();
  CHECK(!progress.canSave() && progress.issue() == Issue::Ambiguous);
  progress.open();
  CHECK(!progress.canSave());
}

void saveBoundaries() {
  // Every byte of an interrupted first save remains distinguishable from absence.
  for (size_t cut = 0; cut < 200; ++cut) {
    MemoryStorage storage;
    Progress progress(storage, space, manifest);
    progress.open();
    CHECK(!progress.canSave());
    CHECK(progress.startNew());
    storage.budget = cut;
    CHECK(progress.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
    drain(progress);
    CHECK(progress.saving() == Saving::Uncertain && !progress.canSave() && !storage.opened);
    CHECK(progress.visibleSnapshot().generation == 0);
    CHECK(inspect(storage.view, space).issue == Issue::NoValid);
    CHECK(progress.reconcile() == Saving::Writing);
    storage.budget = maxSnapshot;
    drain(progress);
    CHECK(progress.saving() == Saving::VerifiedVisible && progress.visibleSnapshot().generation == 1);
    CHECK(progress.visibleSnapshot().find(tea)->recognition.again == 1);
    CHECK(progress.reconcile() == Saving::VerifiedVisible);
    Progress restart(storage, space, manifest);
    restart.open();
    CHECK(restart.canSave() && restart.issue() == Issue::None && restart.visibleSnapshot().generation == 1);
  }
  for (const auto fault :
       {Fault::Begin, Fault::Write, Fault::Flush, Fault::Close, Fault::Read, Fault::ShortRead, Fault::BadRead}) {
    MemoryStorage storage;
    storage.external(Slot::A, stored(one()));
    const auto prior = copyBytes(storage.view.slots[0].bytes.view());
    Progress progress(storage, space, manifest);
    progress.open();
    CHECK(progress.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
    storage.fault = fault;
    drain(progress);
    CHECK(progress.saving() == Saving::Uncertain && progress.visibleSnapshot().generation == 1);
    CHECK(progress.reconcile() ==
          (fault == Fault::Begin || fault == Fault::Write ? Saving::Writing : Saving::VerifiedVisible));
    drain(progress);
    CHECK(progress.visibleSnapshot().generation == 2 && progress.visibleSnapshot().find(tea)->recognition.again == 1);
    CHECK(storage.view.slots[0].bytes == prior);
  }
  for (const auto kind : {Fault::None, Fault::Observe}) {
    MemoryStorage storage;
    Progress first(storage, space, manifest);
    first.open();
    CHECK(first.startNew());
    CHECK(first.save(tea, Track::Recognition, Rating::Almost, firstDay) == AssessResult::Applied);
    while (storage.readStarts == 0) first.step();
    if (kind == Fault::Observe) {
      storage.fault = kind;
    } else {
      storage.fault = Fault::Read;  // EOF verification is also an I/O boundary.
    }
    drain(first);
    CHECK(first.saving() == Saving::Uncertain && first.visibleSnapshot().generation == 0);
    Progress restart(storage, space, manifest);
    restart.open();
    CHECK(restart.canSave() && restart.visibleSnapshot().generation == 1);
    CHECK(restart.visibleSnapshot().find(tea)->recognition.almost == 1);
  }
  // Cancel between steps in a multi-chunk save, including after full data,
  // flush, close, each readback chunk, EOF, and final verification.
  for (size_t stop = 0; stop <= 12; ++stop) {
    MemoryStorage storage;
    auto state = empty();
    for (uint8_t n = 0; n < 14; ++n) {
      CHECK(assess(state, Id{n}, Track::Recognition, Rating::GotIt, firstDay, manifest) == AssessResult::Applied);
    }
    storage.external(Slot::A, stored(state));
    size_t totalWritten = 0;
    {
      Progress progress(storage, space, manifest);
      // Older lone slot is not writable until the peer has been repaired.
      storage.external(Slot::B, stored(state));
      progress.open();
      CHECK(progress.save(tea, Track::Pronunciation, Rating::Again, firstDay) == AssessResult::Applied);
      for (size_t i = 0; i < stop; ++i) progress.step();
      progress.interrupt();
      CHECK(!storage.opened);
      if (stop > 0) totalWritten = storage.view.slots[1].bytes.size();
    }
    Progress restart(storage, space, manifest);
    restart.open();
    const bool complete = totalWritten == headerSize + 14 * recordSize + footerSize;
    CHECK(restart.visibleSnapshot().generation == (complete ? 15 : 14));
    CHECK(restart.visibleSnapshot().find(tea)->pronunciation.again == (complete ? 1 : 0));
    if (stop > 0 && !complete) CHECK(!restart.canSave());
  }
}

void conflicts() {
  for (int problem = 0; problem < 6; ++problem) {
    MemoryStorage storage;
    storage.external(Slot::A, stored(one()));
    Progress progress(storage, space, manifest);
    progress.open();
    storage.budget = 7;
    CHECK(progress.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
    drain(progress);
    CHECK(progress.saving() == Saving::Uncertain);
    if (problem == 0) ++*storage.view.medium;
    if (problem == 1) storage.external(Slot::A, {Probe::Absent, {}});
    if (problem == 2) storage.external(Slot::B, copySlot(storage.view.slots[1]));
    if (problem == 3) storage.external(Slot::B, {Probe::Ambiguous, {}});
    if (problem == 4) {
      auto newer = one();
      newer.generation = 8;
      storage.external(Slot::B, stored(newer));
    }
    if (problem == 5) storage.external(Slot::B, {Probe::Absent, {}});
    CHECK(progress.reconcile() == Saving::Uncertain);
    CHECK(progress.visibleSnapshot().generation == 1 && storage.writes == 1);
  }
  MemoryStorage storage;
  storage.external(Slot::A, stored(one()));
  Progress progress(storage, space, manifest);
  progress.open();
  CHECK(progress.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
  storage.external(Slot::B, {Probe::Present, bytesOf({44})});  // Before exclusive create.
  drain(progress);
  CHECK(progress.reconcile() == Saving::Uncertain);
  CHECK(storage.view.slots[1].bytes == bytesOf({44}) && storage.writes == 0);
  storage.external(Slot::B, {Probe::Absent, {}});
  CHECK(progress.reconcile() == Saving::Uncertain && storage.writes == 0);  // Observed target identity changed.

  MemoryStorage changedPeer;
  changedPeer.external(Slot::A, stored(one()));
  Progress fenced(changedPeer, space, manifest);
  fenced.open();
  CHECK(fenced.save(tea, Track::Recognition, Rating::Again, firstDay) == AssessResult::Applied);
  CHECK(fenced.step() == Saving::Writing);  // Acquired the write lease.
  changedPeer.external(Slot::A, {Probe::Ambiguous, {}});
  CHECK(fenced.step() == Saving::Uncertain && changedPeer.writes == 0 && !changedPeer.opened);
}

void revisionsAndBounds() {
  MemoryStorage storage;
  const auto first = one();
  storage.external(Slot::A, stored(first));
  const Digest revised{33};
  Progress progress(storage, space, revised);
  progress.open();
  CHECK(progress.visibleSnapshot().manifest == manifest);
  CHECK(makePass(progress.visibleSnapshot(), {water}, Track::Recognition, firstDay) == std::vector<Id>{water});
  CHECK(progress.save(water, Track::Recognition, Rating::Again, noDay) == AssessResult::Applied);
  drain(progress);
  CHECK(progress.visibleSnapshot().manifest == revised && progress.visibleSnapshot().find(tea)->recognition.gotIt == 1);
  CHECK(makePass(progress.visibleSnapshot(), {tea, water}, Track::Recognition, firstDay + 1) ==
        std::vector<Id>{tea, water});

  auto max = empty();
  CHECK(max.records.prepare(maxItems));
  for (size_t i = 0; i < maxItems; ++i) {
    CHECK(assess(max, Id{static_cast<uint8_t>(i >> 8), static_cast<uint8_t>(i)}, Track::Recognition, Rating::Again,
                 noDay, revised) == AssessResult::Applied);
  }
  CHECK(encode(max).size() == 98408 && decode(encode(max), space).state == SlotState::Valid);
  const auto generation = max.generation;
  CHECK(assess(max, Id{5}, Track::Recognition, Rating::Again, noDay, revised) == AssessResult::Capacity);
  CHECK(max.generation == generation);
  max.generation = UINT64_MAX;
  CHECK(assess(max, Id{}, Track::Recognition, Rating::Again, noDay, revised) == AssessResult::Exhausted);
  storage.external(Slot::A, stored(max));
  CHECK(inspect(storage.view, space).issue == Issue::Exhausted);
}

void dateRepair() {
  auto source = one(firstDay + 365);
  CHECK(assess(source, water, Track::Recognition, Rating::Almost, noDay, manifest) == AssessResult::Applied);
  CHECK(assess(source, rice, Track::Pronunciation, Rating::Again, firstDay + 400, manifest) == AssessResult::Applied);
  Snapshot repaired;
  CHECK(correctFutureDate(source, source.highest, repaired) == CorrectionResult::Invalid);
  CHECK(correctFutureDate(source, firstDay + 365, repaired) == CorrectionResult::Ok);
  CHECK(repaired.generation == source.generation + 1 && repaired.highest == firstDay + 365);
  CHECK(repaired.find(rice)->pronunciation.assessed == noDay && repaired.find(rice)->pronunciation.again == 1);
  CHECK(repaired.find(rice)->pronunciation.commit == source.find(rice)->pronunciation.commit);
  CHECK(repaired.find(tea)->recognition.stage == 1 && repaired.find(tea)->recognition.due == repaired.highest);
  CHECK(repaired.find(tea)->recognition.assessed == repaired.highest);
  CHECK(repaired.find(water)->recognition.due == noDay && repaired.find(water)->recognition.practice == 1);
  CHECK(source.find(rice)->pronunciation.assessed == firstDay + 400);
  CHECK(decode(encode(repaired), space).state == SlotState::Valid);
}

const std::array shelfWords{Word{tea, 2}, Word{apple}, Word{water}};
const std::array shelfExamples{Example{rice, 2, 2}, Example{water, 1, 1}};
const PackView shelf{space, manifest, shelfWords, shelfExamples, 2};
const PackView oneWord{space, manifest, std::span(shelfWords).first(1), {}, 1};

struct Rig {
  MemoryStorage storage;
  Review review;

  Rig(const PackView& pack, std::span<Id> queues) : review(pack, queues) {}
  explicit Rig(const PackView& pack = shelf) : review(storage, pack) {}

  void back() {
    review.painted(review.generation());
    review.goBack();
  }

  void action(Action desired) {
    review.painted(review.generation());
    CHECK(review.tap(desired));
  }

  void ready(Day prior = firstDay) {
    storage.external(Slot::A, stored(one(prior)));
    review.setClock(CivilDate{2024, 1, 1});
    review.loaded(review.loadAttempt());
    CHECK(review.screen() == Screen::Home);
  }

  void question() {
    action(Action::Recognition);
    action(Action::Practice);
    CHECK(review.screen() == Screen::Question);
  }

  void answer() {
    question();
    action(Action::Reveal);
    CHECK(review.screen() == Screen::Answer && review.answersVisible());
  }
};

// Taps and Back act on the painted screen only, once for each paint of a change.
void paintedInput() {
  Rig rig;
  rig.ready();
  CHECK(!rig.review.tap(Action::Recognition));  // Before paint.
  rig.review.goBack();
  CHECK(rig.review.screen() == Screen::Home);
  const auto homeGen = rig.review.generation();
  rig.review.painted(homeGen);
  CHECK(!rig.review.tap(Action::Practice));  // Not on this screen.
  CHECK(rig.review.tap(Action::Recognition));
  CHECK(rig.review.screen() == Screen::Setup && !rig.review.tap(Action::Practice));
  rig.review.painted(homeGen);  // A stale paint completion cannot arm the new screen.
  CHECK(!rig.review.tap(Action::Practice));
  rig.review.goBack();
  CHECK(rig.review.screen() == Screen::Setup);
  rig.action(Action::Practice);
  CHECK(rig.review.screen() == Screen::Question);
}

void navigateTo(Rig& rig, Screen screen) {
  switch (screen) {
    case Screen::Loading:
      return;
    case Screen::Error:
      rig.review.loadFailed(rig.review.loadAttempt(), LoadIssue::Asset);
      return;
    case Screen::Recovery:
      rig.storage.external(Slot::A, {Probe::Present, {}});
      rig.review.loaded(rig.review.loadAttempt());
      rig.action(Action::Recovery);
      return;
    case Screen::PassEnd:
      rig.ready();
      rig.action(Action::Recognition);
      rig.action(Action::Due);
      return;
    default:
      rig.ready();
      break;
  }
  switch (screen) {
    case Screen::Home:
      return;
    case Screen::Setup:
      rig.action(Action::Recognition);
      return;
    case Screen::DateConfirm:
      rig.review.setClock(CivilDate{2025, 1, 2});
      rig.action(Action::Recognition);
      rig.action(Action::Due);
      return;
    case Screen::Question:
      rig.question();
      return;
    case Screen::Answer:
      rig.answer();
      return;
    case Screen::Note:
      rig.answer();
      rig.action(Action::Note);
      return;
    case Screen::Saving:
    case Screen::SaveError:
      rig.answer();
      rig.action(Action::Again);
      if (screen == Screen::SaveError) {
        rig.storage.fault = Fault::Flush;
        moveTo(rig.review, Saving::Uncertain);
      }
      return;
    case Screen::ReadList:
    case Screen::ReadText:
    case Screen::ReadHelp:
      rig.action(Action::Read);
      if (screen != Screen::ReadList) rig.action(Action::OpenExample);
      if (screen == Screen::ReadHelp) rig.action(Action::ShowHelp);
      return;
    case Screen::About:
      rig.action(Action::About);
      return;
    case Screen::Apps:
      rig.back();
      return;
    case Screen::Loading:
    case Screen::Error:
    case Screen::Recovery:
    case Screen::PassEnd:
      CHECK(false && "state already constructed above");
      return;
  }
}

void transitionMatrix() {
  struct Row {
    Screen origin;
    std::optional<Action> action;
    Screen after;
    Screen back;
  };
  const Row cases[]{
      {Screen::Loading, {}, Screen::Loading, Screen::Apps},
      {Screen::Home, Action::Recognition, Screen::Setup, Screen::Apps},
      {Screen::Setup, Action::Practice, Screen::Question, Screen::Home},
      {Screen::DateConfirm, Action::Cancel, Screen::Setup, Screen::Setup},
      {Screen::Question, Action::Reveal, Screen::Answer, Screen::Setup},
      {Screen::Answer, Action::Note, Screen::Note, Screen::Question},
      {Screen::Note, Action::PageNext, Screen::Note, Screen::Answer},
      {Screen::Saving, {}, Screen::Saving, Screen::Saving},
      {Screen::SaveError, Action::CheckRetry, Screen::Question, Screen::Home},
      {Screen::PassEnd, Action::Practice, Screen::Question, Screen::Home},
      {Screen::ReadList, Action::OpenExample, Screen::ReadText, Screen::Home},
      {Screen::ReadText, Action::ShowHelp, Screen::ReadHelp, Screen::ReadList},
      {Screen::ReadHelp, Action::PageNext, Screen::ReadHelp, Screen::ReadText},
      {Screen::About, Action::PageNext, Screen::About, Screen::Home},
      {Screen::Error, Action::RetryLoad, Screen::Loading, Screen::Apps},
      {Screen::Recovery, Action::PageNext, Screen::Recovery, Screen::Error},
      {Screen::Apps, {}, Screen::Apps, Screen::Apps},
  };
  for (const auto row : cases) {
    for (const bool back : {false, true}) {
      matrixCase = {{row.origin, back}};
      Rig rig(row.origin == Screen::PassEnd ? oneWord : shelf);
      navigateTo(rig, row.origin);
      CHECK(rig.review.screen() == row.origin);
      CHECK((rig.review.actionCount() == 0) == !row.action);
      if (back) {
        rig.back();
      } else if (row.action) {
        rig.action(*row.action);
      }
      CHECK(rig.review.screen() == (back ? row.back : row.after));
      matrixCase.reset();
    }
  }
}

void reviewFlow() {
  Rig rig;
  rig.ready();
  rig.question();
  CHECK(!rig.review.answersVisible() && rig.review.card() == tea);
  const auto questionGen = rig.review.generation();
  rig.action(Action::Reveal);
  CHECK(rig.review.screen() == Screen::Answer);
  rig.review.painted(questionGen);  // A stale paint completion cannot arm the Answer.
  CHECK(!rig.review.tap(Action::Again) && rig.storage.writes == 0);
  rig.back();
  CHECK(!rig.review.answersVisible() && rig.review.card() == tea);
  rig.action(Action::Reveal);
  CHECK(rig.review.actionAt(0) == Action::Again);
  rig.action(Action::Note);
  CHECK(!rig.review.actionEnabled(Action::PagePrevious) && rig.review.page() == 0);
  rig.action(Action::PageNext);
  CHECK(rig.review.page() == 1);
  const auto last = rig.review.generation();
  rig.review.painted(last);
  CHECK(!rig.review.tap(Action::PageNext) && rig.review.generation() == last);
  rig.back();
  CHECK(rig.review.screen() == Screen::Answer);
  rig.action(Action::Again);
  rig.back();  // Doesn't dismiss the save.
  moveTo(rig.review);
  CHECK(rig.review.card() == apple && !rig.review.answersVisible());
  rig.action(Action::Skip);
  CHECK(rig.review.card() == water);
  rig.action(Action::Skip);
  CHECK(rig.review.screen() == Screen::PassEnd);
  rig.action(Action::RepeatAgain);
  CHECK(rig.review.card() == tea && rig.review.passDay() == noDay);
  rig.action(Action::Reveal);
  rig.action(Action::Again);
  moveTo(rig.review);
  CHECK(rig.review.screen() == Screen::PassEnd);
  rig.action(Action::RepeatAgain);
  rig.action(Action::Skip);
  CHECK(rig.review.screen() == Screen::PassEnd && rig.review.actionAt(0) == Action::Practice);
  rig.action(Action::ReturnHome);
  rig.action(Action::Pronunciation);
  rig.action(Action::Practice);
  rig.action(Action::Reveal);
  rig.action(Action::Almost);
  moveTo(rig.review);
  CHECK(rig.review.visibleSnapshot().find(tea)->recognition.again == 2);
  CHECK(rig.review.visibleSnapshot().find(tea)->pronunciation.almost == 1);
  rig.action(Action::End);
  CHECK(rig.review.screen() == Screen::Home);

  Review restart(rig.storage, shelf);
  restart.loaded(restart.loadAttempt());
  CHECK(restart.screen() == Screen::Home && !restart.card());
  CHECK(restart.visibleSnapshot().find(tea)->recognition.again == 2);
  CHECK(restart.visibleSnapshot().find(tea)->pronunciation.almost == 1);
}

void dateFlow() {
  for (const auto invalid : {std::optional<CivilDate>{}, std::optional<CivilDate>{{2024, 1, 1}}}) {
    Rig rig;
    rig.ready(firstDay + 1);
    rig.review.setClock(invalid);
    rig.action(Action::Recognition);
    CHECK(!rig.review.reviewAvailable() && rig.review.actionAt(0) == Action::Practice);
    rig.action(Action::Practice);
    rig.action(Action::Reveal);
    rig.action(Action::GotIt);
    moveTo(rig.review);
    CHECK(rig.review.visibleSnapshot().highest == firstDay + 1);
    CHECK(rig.review.visibleSnapshot().find(tea)->recognition.assessed == noDay);
  }
  Rig rig;
  rig.ready();
  rig.review.setClock(CivilDate{2025, 1, 1});
  rig.action(Action::Recognition);
  rig.action(Action::Due);
  CHECK(rig.review.screen() == Screen::Question && rig.review.passDay() == firstDay + 366);
  rig.back();
  rig.back();
  rig.review.setClock(CivilDate{2025, 1, 2});
  rig.action(Action::Recognition);
  rig.action(Action::Due);
  CHECK(rig.review.actionAt(0) == Action::Cancel);
  rig.action(Action::Cancel);
  CHECK(rig.review.visibleSnapshot().highest == firstDay);
  rig.action(Action::Due);
  rig.review.setClock(CivilDate{2025, 1, 3});
  rig.action(Action::UseDate);
  CHECK(rig.review.passDay() == firstDay + 367);
  CHECK(rig.review.visibleSnapshot().highest == firstDay);
  rig.action(Action::Reveal);
  rig.action(Action::Again);
  moveTo(rig.review);
  CHECK(rig.review.visibleSnapshot().highest == firstDay + 367);
}

void errorsAndExits() {
  {
    Rig rig;
    rig.review.loaded(rig.review.loadAttempt());
    CHECK(rig.review.screen() == Screen::Error);
    rig.action(Action::StartNew);
    CHECK(rig.review.screen() == Screen::Home && rig.storage.writes == 0);
  }
  {
    Rig rig;
    rig.storage.external(Slot::A, {Probe::Present, {}});
    rig.review.loaded(rig.review.loadAttempt());
    CHECK(rig.review.screen() == Screen::Error && rig.review.storageIssue() == Issue::NoValid);
    rig.action(Action::ReadOnlyRecognition);
    rig.action(Action::Reveal);
    CHECK(rig.review.actionCount() == 3 && rig.review.actionAt(0) == Action::Note);
    rig.action(Action::NextCard);
    CHECK(rig.review.card() == apple && rig.storage.writes == 0);
  }
  {
    Rig rig;
    rig.storage.external(Slot::A, {Probe::Present, {}});
    rig.review.loaded(rig.review.loadAttempt());
    rig.action(Action::ReadOnlyPronunciation);
    CHECK(rig.review.track() == Track::Pronunciation && rig.review.screen() == Screen::Question);
    rig.action(Action::Reveal);
    CHECK(rig.review.actionAt(0) == Action::Note && !rig.review.actionAt(rig.review.actionCount()));
    CHECK(rig.storage.writes == 0);
  }
  {
    Rig rig;
    rig.ready();
    rig.answer();
    rig.action(Action::Again);
    rig.storage.fault = Fault::Close;
    moveTo(rig.review, Saving::Uncertain);
    rig.action(Action::ReturnHome);
    CHECK(rig.review.screen() == Screen::Home && rig.review.saveUncertain());
    rig.question();
    rig.action(Action::Reveal);
    CHECK(rig.review.actionAt(0) == Action::Note);
    CHECK(rig.review.visibleSnapshot().generation == 1);
    Review restart(rig.storage, shelf);
    restart.loaded(restart.loadAttempt());
    CHECK(restart.screen() == Screen::Home && restart.visibleSnapshot().generation == 2);
    CHECK(restart.visibleSnapshot().find(tea)->recognition.again == 1);
  }
  {
    Rig rig;
    rig.ready();
    rig.answer();
    rig.action(Action::Again);
    rig.review.stepSave();
    rig.review.suspend();
    CHECK(!rig.storage.opened && rig.review.screen() == Screen::Apps && rig.review.saveUncertain());
  }
  {
    Rig rig;
    rig.storage.fault = Fault::Allocation;
    const auto oldAttempt = rig.review.loadAttempt();
    rig.review.loaded(oldAttempt);
    CHECK(rig.review.screen() == Screen::Error && rig.review.loadIssue() == LoadIssue::Allocation);
    rig.action(Action::RetryLoad);
    rig.review.loaded(oldAttempt);
    CHECK(rig.review.screen() == Screen::Loading);
    rig.back();
    rig.review.loaded(rig.review.loadAttempt());  // Ignore late completion.
    CHECK(rig.review.screen() == Screen::Apps);
  }
  {
    Rig rig;
    rig.ready();
    rig.answer();
    rig.action(Action::Again);
    while (rig.storage.readStarts == 0) rig.review.stepSave();
    rig.review.stepSave();  // Readback EOF.
    rig.storage.fault = Fault::Allocation;
    rig.review.stepSave();
    CHECK(rig.review.screen() == Screen::SaveError && rig.review.saveUncertain());
    rig.action(Action::CheckRetry);
    CHECK(rig.review.visibleSnapshot().generation == 2 &&
          rig.review.visibleSnapshot().find(tea)->recognition.again == 1);
  }
  {
    Rig rig;
    rig.ready();
    rig.action(Action::Read);
    CHECK(rig.review.example() == rice);
    CHECK(!rig.review.actionEnabled(Action::PagePrevious));
    rig.action(Action::PageNext);
    CHECK(rig.review.example() == water && !rig.review.actionEnabled(Action::PageNext));
    rig.action(Action::PagePrevious);
    rig.action(Action::OpenExample);
    rig.action(Action::PageNext);
    CHECK(rig.review.page() == 1);
    rig.action(Action::ShowHelp);
    CHECK(rig.review.screen() == Screen::ReadHelp && rig.review.page() == 0);
    rig.action(Action::PageNext);
    rig.back();
    CHECK(rig.review.screen() == Screen::ReadText && rig.review.example() == rice && rig.review.page() == 1);
    CHECK(rig.storage.writes == 0);
  }
}
void sessionOnlyPractice() {
  std::array<Id, 3 * shelfWords.size()> queues;
  Rig rig(shelf, queues);
  rig.review.loaded(rig.review.loadAttempt());
  CHECK(rig.review.screen() == Screen::Home && rig.review.access() == Access::ReadOnly);

  rig.action(Action::Recognition);
  CHECK(!rig.review.reviewAvailable() && rig.review.actionAt(0) == Action::Practice);
  rig.action(Action::Practice);
  CHECK(rig.review.card() == tea && !rig.review.answersVisible());
  rig.action(Action::Reveal);
  CHECK(rig.review.screen() == Screen::Answer && rig.review.answersVisible());
  CHECK(rig.review.card() == tea);
  rig.action(Action::Note);
  CHECK(rig.review.screen() == Screen::Note);
  rig.back();
  rig.action(Action::Again);
  CHECK(rig.review.card() == apple);
  rig.action(Action::Skip);
  CHECK(rig.review.card() == water);
  rig.action(Action::Reveal);
  rig.action(Action::GotIt);
  CHECK(rig.review.screen() == Screen::PassEnd);
  rig.action(Action::RepeatAgain);
  CHECK(rig.review.card() == tea);
  rig.action(Action::Reveal);
  rig.action(Action::Almost);
  CHECK(rig.review.screen() == Screen::PassEnd);
  CHECK(rig.review.actionAt(0) != Action::RepeatAgain);
  rig.action(Action::ReturnHome);

  rig.action(Action::Pronunciation);
  rig.action(Action::Practice);
  CHECK(rig.review.track() == Track::Pronunciation && rig.review.card() == tea);
  rig.action(Action::End);
  rig.action(Action::Read);
  rig.action(Action::OpenExample);
  CHECK(rig.review.screen() == Screen::ReadText);
  rig.action(Action::ShowHelp);
  CHECK(rig.review.screen() == Screen::ReadHelp);
  rig.review.contentUnavailable();
  CHECK(rig.review.screen() == Screen::Error);
  CHECK(!rig.review.saveUncertain() && rig.review.visibleSnapshot().records.empty());
  CHECK(rig.review.visibleSnapshot().generation == 0);

  Rig shortBuffers(shelf, std::span(queues).first(1));
  shortBuffers.review.loaded(shortBuffers.review.loadAttempt());
  CHECK(shortBuffers.review.screen() == Screen::Error && shortBuffers.review.loadIssue() == LoadIssue::Allocation);
}
}  // namespace

int main(int argc, char** argv) {
  const std::pair<std::string_view, void (*)()> tests[]{
      {"wire", wire},
      {"calendar", calendar},
      {"scheduler", scheduler},
      {"inspection", inspection},
      {"capacity-wire-semantics", capacityAndWireSemantics},
      {"save-boundaries", saveBoundaries},
      {"conflicts", conflicts},
      {"revisions-bounds", revisionsAndBounds},
      {"storage-durability", storageDurability},
      {"durable-peer-guard", preserveDurablePeer},
      {"date-repair", dateRepair},
      {"painted-input", paintedInput},
      {"transition-matrix", transitionMatrix},
      {"review-flow", reviewFlow},
      {"date-flow", dateFlow},
      {"errors-exits", errorsAndExits},
      {"session-only", sessionOnlyPractice},
  };
  CHECK(argc == 2);
  testName = argv[1];
  const auto test =
      std::find_if(std::begin(tests), std::end(tests), [&](const auto& entry) { return entry.first == testName; });
  CHECK(test != std::end(tests));
  test->second();
}
