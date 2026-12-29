#include <CandidateFontBindings.h>
#include <HalStorage.h>
#include <SdCardFont.h>

#include <cstdio>
#include <cstdlib>
#include <new>

namespace {
bool failNextArray = false;

void check(bool result, const char* detail) {
  if (result) return;
  std::fprintf(stderr, "%s\n", detail);
  std::abort();
}

bool empty(int) { return false; }

bool verify(HalFile& handle, const void* context) { return *static_cast<const bool*>(context) && handle.seekSet(0); }
}  // namespace

void* operator new[](size_t size, const std::nothrow_t&) noexcept {
  if (failNextArray) {
    failNextArray = false;
    return nullptr;
  }
  return ::operator new[](size);
}

int main(int argc, char** argv) {
  check(argc == 2, "font fixture path required");
  auto* fp = std::fopen(argv[1], "rb");
  check(fp, "fixture must open");
  medium.size = std::fread(medium.bytes.data(), 1, medium.bytes.size(), fp);
  check(medium.size > 0 && medium.size < medium.bytes.size() && std::fclose(fp) == 0, "fixture must fit");

  SdCardFont card;
  SdCardFont body;
  medium.rejectCheckedOpen = true;
  check(!card.loadChecked("card"), "checked acquisition rejection must fail load");
  check(medium.legacyCalls == 0 && medium.openHandles == 0, "cannot fall through to the legacy wrapper");
  medium.rejectCheckedOpen = false;
  failNextArray = true;
  check(!card.loadChecked("card") && !failNextArray, "checked style-record allocation failure must fail load");
  check(medium.openHandles == 0, "partial initialization must close its handle");
  bool verified = false;
  check(!card.loadChecked("card", verify, &verified), "reject bytes that fail handle verification");
  check(medium.openHandles == 0 && card.getEpdFont(0) == nullptr, "failed verification clears partial state");
  verified = true;
  check(card.loadChecked("card", verify, &verified) && body.loadChecked("body"), "retry should recover");
  check(medium.legacyCalls == 0 && medium.openHandles == 0, "load releases handles");

  failNextArray = true;
  check(card.prewarm("你", 1, false, false, false) != 0 && !failNextArray, "prewarm allocation failure");
  medium.rejectCheckedOpen = true;
  check(card.prewarm("你", 1, false, false, false) != 0, "checked prewarm acquisition failure");
  check(medium.legacyCalls == 0 && medium.openHandles == 0, "prewarm may only use checked reads");
  medium.rejectCheckedOpen = false;
  verified = false;
  const size_t openAttempts = medium.checkedCalls;
  check(card.prewarm("你", 1, false, false, false) != 0, "prewarm rejects bytes that changed");
  check(medium.checkedCalls == openAttempts + 1 && medium.openHandles == 0, "reopen verifies and closes the handle");
  verified = true;
  check(card.prewarm("你", 1, false, false, false) == 0, "checked prewarm retry");
  check(medium.openHandles == 0, "prewarm releases handles");

  CandidateFontBindings bindings;
  const CandidateFontBindings::Entry a{10, &card, EpdFontFamily(32, card.getEpdFont(0))};
  const CandidateFontBindings::Entry b{20, &body, EpdFontFamily(16, body.getEpdFont(0))};
  check(!bindings.bind(&card, a, b, [](int id) { return id == 20; }), "second registration collision");
  check(!bindings.find(10) && !bindings.find(20), "failed pair cannot expose a partial registration");
  check(!bindings.bind(&card, a, a, empty), "duplicate ID and face");
  check(!bindings.bind(nullptr, a, b, empty), "missing owner");
  check(bindings.bind(&card, a, b, empty), "register the available pair");
  check(bindings.find(10)->sd == &card && bindings.find(20)->sd == &body, "registered faces are visible");
  check(!bindings.bind(&body, a, b, empty), "new owner cannot replace live bindings");
  bindings.unbind(&body);
  check(bindings.find(10) && bindings.find(20), "wrong owner cannot clear a live pair");
  bindings.unbind(&card);
  check(!bindings.find(10) && !bindings.find(20), "owner cleanup removes both faces");
  check(body.load("legacy") && medium.legacyCalls == 1, "legacy font calls keep the legacy read API");
}
