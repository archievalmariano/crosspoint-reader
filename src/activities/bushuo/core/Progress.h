#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include "Buffer.h"

namespace bushuo {

using Id = std::array<uint8_t, 16>;
using Digest = std::array<uint8_t, 32>;
using Day = int32_t;

constexpr Day noDay = std::numeric_limits<Day>::min();
constexpr Day firstDay = 19723;  // 2024-01-01
constexpr Day lastDay = 47481;   // 2099-12-31
constexpr size_t maxItems = 1024;
constexpr size_t maxWords = 512;
constexpr size_t headerSize = 84;
constexpr size_t recordSize = 96;
constexpr size_t footerSize = 20;
constexpr size_t maxSnapshot = headerSize + maxItems * recordSize + footerSize;
using Bytes = Buffer<uint8_t, maxSnapshot + 1>;
using Pass = Buffer<Id, maxWords>;

enum class Track { Recognition, Pronunciation };
enum class Rating : uint8_t { None, Again, Almost, GotIt };
enum class TrackFlag : uint16_t { Practice = 1, Undated = 2 };

struct CivilDate {
  int year;
  unsigned month;
  unsigned day;
};

Day studyDay(CivilDate date);

struct TrackState {
  uint8_t stage = 0;
  Rating rating = Rating::None;
  uint16_t flags = 0;
  Day due = noDay;
  Day assessed = noDay;
  uint32_t again = 0;
  uint32_t almost = 0;
  uint32_t gotIt = 0;
  uint64_t commit = 0;
  uint32_t practice = 0;
};

struct ItemState {
  Id id;
  TrackState recognition{};
  TrackState pronunciation{};

  TrackState& track(Track value);
  const TrackState& track(Track value) const;
};

struct Snapshot {
  Id space{};
  Digest manifest{};
  uint64_t generation = 0;
  Day highest = noDay;
  Buffer<ItemState, maxItems> records;

  const ItemState* find(const Id& id) const;
  bool copyFrom(const Snapshot& source);
};

enum class SlotState { Absent, Valid, Corrupt, Incompatible, Ambiguous };

struct Decoded {
  SlotState state;
  std::optional<Snapshot> snapshot{};
  bool allocationFailed = false;
};

uint32_t crc32(const uint8_t* data, size_t size);
enum class EncodeResult { Ok, Invalid, Allocation };
EncodeResult encode(const Snapshot& snapshot, Bytes& out);
Decoded decode(std::span<const uint8_t> data, const Id& space);

enum class AssessResult { Applied, Capacity, Exhausted, Invalid, Allocation };

AssessResult assess(Snapshot& snapshot, const Id& id, Track track, Rating rating, Day day, const Digest& manifest);
bool makePass(const Snapshot& snapshot, std::span<const Id> editorialOrder, Track track, Day day, Pass& queue);

enum class Slot : uint8_t { A, B };
constexpr size_t slotIndex(Slot slot) { return static_cast<size_t>(slot); }
constexpr Slot otherSlot(Slot slot) { return slot == Slot::A ? Slot::B : Slot::A; }

enum class Probe { Absent, Present, Ambiguous };

struct SlotBytes {
  Probe probe = Probe::Ambiguous;
  Bytes bytes;
};

// A view identifies one medium and its two slots. Ambiguous reads never imply absence.
struct MediaView {
  std::optional<uint64_t> medium;
  uint64_t observation = 0;  // Opaque port token for compare-and-replace.
  std::array<SlotBytes, 2> slots{};
  bool allocationFailed = false;
};

enum class Access { NeedsStart, Writable, ReadOnly, Blocked };
enum class Issue { None, MissingPeer, InvalidPeer, Incompatible, Conflict, Ambiguous, NoValid, Exhausted, Allocation };

struct Inspection {
  Access access = Access::Blocked;
  Issue issue = Issue::Ambiguous;
  std::array<SlotState, 2> slots{SlotState::Ambiguous, SlotState::Ambiguous};
  std::optional<Slot> active;
  std::optional<Snapshot> snapshot;
};

Inspection inspect(const MediaView& view, const Id& space);

class ProgressStorage {
 public:
  using Lease = uint64_t;
  virtual ~ProgressStorage() = default;
  virtual MediaView observe() = 0;

  // Atomically establish the medium and both expected observations. An absent
  // target requires exclusive create. A prior target requires exact identity.
  // A failed precondition must leave both slots untouched.
  virtual std::optional<Lease> begin(const MediaView& expected, Slot target) = 0;
  // Every operation is fenced by its lease, medium, and unchanged peer.
  // close must release the handle even if verification of the close fails.
  virtual size_t write(Lease lease, const uint8_t* bytes, size_t count) = 0;
  // Reports I/O success at this port's boundary. It does not attest to
  // persistence of the bytes through loss of power.
  virtual bool flush(Lease lease) = 0;
  virtual bool close(Lease lease) noexcept = 0;
  // Read the written target after reopening it on the original medium.
  // Return the byte count, including zero for EOF, or nullopt on I/O error.
  // The port owns any read handle and must close it before returning.
  virtual std::optional<size_t> readback(Lease lease, size_t offset, uint8_t* bytes, size_t count) = 0;
  // Positive only with proof this lease still owns the observed incomplete
  // target on the same medium. Comparing partial bytes alone is insufficient.
  virtual bool ownsPartial(Lease lease, const MediaView& observed, Slot target) = 0;
};

// VerifiedVisible advances the host session after readback. It carries no
// assertion about persistence across power loss.
enum class Saving { Idle, Writing, VerifiedVisible, Uncertain };

class Progress {
 public:
  Progress(ProgressStorage& storage, const Id& space, const Digest& manifest);
  ~Progress();

  Progress(const Progress&) = delete;
  Progress& operator=(const Progress&) = delete;

  void open();
  bool startNew();
  Access access() const { return opened_.access; }
  Issue issue() const { return opened_.issue; }
  const Snapshot& visibleSnapshot() const;
  bool canSave() const;
  Saving saving() const { return saving_; }
  AssessResult save(const Id& id, Track track, Rating rating, Day day);
  Saving step();
  Saving reconcile();
  void interrupt();

 private:
  enum class Phase { Begin, Data, Flush, Close, Readback, EndRead, Verify };

  bool unchangedPeer(const MediaView& actual) const;
  bool candidateVisible(const MediaView& actual) const;
  Saving acknowledge(MediaView actual);
  Saving uncertain();

  ProgressStorage& storage_;
  Snapshot empty_;
  const Digest manifest_;
  MediaView original_;
  std::optional<uint64_t> seenMedium_;
  std::array<bool, 2> seenPresent_{};
  Inspection opened_;
  Snapshot candidate_;
  Bytes bytes_;
  Slot target_ = Slot::A;
  std::optional<ProgressStorage::Lease> lease_;
  Saving saving_ = Saving::Idle;
  Phase phase_ = Phase::Begin;
  size_t offset_ = 0;
  bool handleOpen_ = false;
};

// Offline planning leaves originals with the caller. A transformed pair gets
// the next generation. An exact copy keeps the selected generation.
enum class CorrectionResult { Ok, Invalid, Allocation };
CorrectionResult correctFutureDate(const Snapshot& source, Day correctDay, Snapshot& result);

}  // namespace bushuo
