# 不说 release candidate on v1.7.0

This branch puts the accepted M4.1 app into the normal v1.7.0 source tree. It
replaces the overlay and the staged builds of the M4.1 branch. It is not
released yet.

| Input | Identity |
|---|---|
| Base | v1.7.0, `ebb86c1dac1f89be323fb7afb308624e7fb474fd` |
| App source | M4.1, `ac58c93231c540896746ab9cc66daf6aa6524bdd` (`tools/bushuo/m4`, `tools/bushuo/m3`) |
| Study pack | `bushuo-beginner` 0.2.2, manifest `46b0658836a75f0b4dbe33ca9f59fd3cd879d22f59a194fbe22a6345b54b13a1` |

## Build

```sh
pio run -e x4pro-all-bushuo-gh_release
```

The package letter `b` adds 不说. Only this X4 Pro environment lists it. It shows
`2.1.0-A1.8.0-GPDB`. In every other package the app's sources, code and
strings are left out. The one change that remains there is a font lookup helper in
`GfxRenderer.cpp`: 32 bytes more, same behavior. With the v1.7.0 `GfxRenderer`
files put back, the GPD code is the v1.7.0 code except four assert line numbers.

The app needs the study pack on the SD card. This writes the content of the card's
`/bushuo` folder:

```sh
python3 -B tools/bushuo/pack.py build tools/bushuo/candidate <new folder>
```

The firmware accepts only the exact pack in `CandidatePin.h`. New content
therefore needs a new firmware and a new `/bushuo` folder together. Without the
folder, the app shows an error with Retry and Close.

## Guarded test firmware and this build

| Restriction in the test firmware | This build | Reason |
|---|---|---|
| Every SD card write is refused | Removed | The suite saves settings, reading positions and caches |
| Every app flash and settings write is refused | Removed | Settings, update and boot selection need it |
| USB Drive cannot take the card | Removed | Normal v1.7.0 function |
| No automatic Wi-Fi at sleep, no Sync On Sleep, no Bluetooth, no plugin events | Removed | Normal v1.7.0 functions |
| Firmware updates are off, uploads fail | Removed | A release must be updatable. The update check asks for the `gpdb` file |
| `-BUSHUO-QUAL` version | Replaced by `-GPDB` | The normal package version. `-RC` follows when the content may not be released |
| ELF audit of the guards | Removed | It has nothing to check |

Kept, because they protect the user and not the test:

- 不说 opens files only for reading. It has no code that writes to the card or flash.
- Each file is checked against its pinned SHA-256 before use, each record before display, and each font at every open.
- The touch rules in [touch-only-decision.md](touch-only-decision.md).
- Bounded memory: one PSRAM block, failure paths that return to an error screen, and full release at exit and sleep.
- System Home from 不说 focuses the same entry as from other apps.
- About says that no fluent reader checked the content. Content that may not be released is also marked on Home and in
  practice.

## Changes to the app since M4.1

1. Strings moved to `english.yaml`. Two messages now say "study files" instead of "candidate".
2. `releaseAllowed` in `CandidatePin.h` selects the notice text and the `-RC` ending of the version. It is true for signed content or a revision that the owner released without a review. `editoriallyApproved` is true only for signed content. About shows which case applies.
3. The core moved to `src/activities/bushuo/core`. The saved-progress model there is used only by host tests. A firmware build has no way to construct it, and there is no storage port (M5).

## Normal functions that keep study screens

With Quick Resume, the firmware saves the last screen to `/.crosspoint/sleep_frame.bin`
at sleep, as for every app. If 不说 was open, that image is a study screen. A screenshot
is saved only when the user presses its button combination. Neither holds saved progress.

## Not verified

This image has not run on a reader. The hardware session used the guarded test
build. That session covers the app's screens, touch, speed and memory. It does not
cover 不说 together with working card writes, Wi-Fi, Bluetooth or updates.

## Before a release

1. **The review by a fluent reader is waived, not done.** The owner decided this on 29 December 2026 for this
   content, now revision 0.2.2 (`WAIVED_REVISIONS` in `tools/bushuo/candidate_pin.py`). The records stay unsigned. A new revision needs a new
   decision or a real review, else its version ends in `-RC` and the release tools refuse it.
2. The release workflow builds `x4pro-gpdb` and `bushuo-card-files.zip`. It refuses a pack that the app does not accept.
3. Follow `docs/RELEASING.md` with the owner's authorization for each step. `x4pro-gpdb` is recorded as CI-verified only,
   like the other packages that are not flagships.
