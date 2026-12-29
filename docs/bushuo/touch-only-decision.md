# 不说 is touch only

Owner decision, 28 December 2026. It is permanent product direction for 不说,
not a workaround for the X4 Pro. It replaces every earlier requirement that 不说
can be used with keys alone.

## The rule

- Every 不说 function is an on-screen control. The header arrow is Back. The
  shared swipe from the left edge does the same.
- Side keys, front keys and page turner clicks do nothing in 不说.
- Power, system Home, the screenshot keys and sleep keep their normal behavior.
- Home shows a short notice when 不说 is first opened after a restart. It stays
  until the reader first leaves that Home, also with system Home. Nothing is
  saved, so it returns after the next restart. **Help and About** always explains the same.

For later work:

- Do not add a function that needs a key, a key combination or a long press.
- Keep the study logic (`Review`) free of device input. It takes `tap(Action)`
  and `goBack()` only, and accepts them only on the painted screen.
- Lay out from the bounds of the screen, not from the size of this panel. Every
  touch target is at least 52 by 52 pixels.
- Repaint only when something visible changed.

This decision does not start work for another device, a new layout framework or
a visual redesign.

## Touch rules

`StudyInput` owns one touch, from landing to release. It has three states: wait
for a clear glass, clear, and touching.

1. A touch counts only after an input sample on the current screen showed no
   finger. A finger that was down during a paint, a return from another screen,
   a rotation or a hidden sample must lift first.
2. A paint, a new visit, a rotation or a missed input sample ends the touch. So
   does a refresh that the system starts, for example with Power.
3. A touch acts once, on release, where the finger landed. The SDK decides if it
   was a tap or a swipe. Several fingers are neither.
4. On a ready screen, a tap is shorter than 500 ms from landing to release, as
   the SDK timed the contact. Movement does not change this. Loading and the exit
   retry have only Back, so a slow tap works there. The edge swipe is not a tap
   and keeps the shared 700 ms limit.
5. A rating is chosen by one tap and confirmed by another. A return or a
   rotation clears a rating that was not confirmed.
6. After Back from 不说 Home, the launcher opens when no finger is down and no Power click
   can still become a Confirm. Other keys are not checked.

The cost of rule 1 is small: a finger that lands before the first clear sample
after a paint is ignored. Input is sampled about every 10 ms, and up to 50 ms
apart when the reader is idle. The reader taps again.

### Exception: the light panel

The swipe from the top edge belongs to the system. `ActivityManager` handles it
before 不说 sees the sample. By owner decision of 28 December 2026, the panel may
open from a swipe that began before a change of screen in 不说. This is an
exception to the rule for stale edge gestures. The shared code stays as it is.

The rules above still hold for every 不说 control. Opening the panel or returning
from it never confirms a rating or starts another study action. A rating that was
not confirmed is cleared.

### Shared code

The shared input code only gained read access. In candidate builds,
`MappedInputManager::touchSample()` reports the last sample of the glass and how
long a released touch lasted, `isPowerConfirmPending()` reports a possible
Confirm, and `HalGPIO::isTouchContactDown()` reports any finger. The pending-key
state that an earlier candidate read from the SDK is gone. No shared behavior
changed.

## Withdrawn requirements

These were valid requirements and their checks were correct. They are withdrawn
because the product no longer has key controls, not because a check failed. The
last version with them is commit `03a6aab703a78f4faeb00a6cc22477cd41b1e05e`. It
stayed on HOLD. Read the old checks there in
`test/bushuo/m4/activity/BushuoInputTest.cpp`, `test/bushuo/M3Test.cpp`,
`test/bushuo/m4/StudyUiTest.cpp` and `test/bushuo/m4/ReadingLayoutTest.cpp`.

| Withdrawn requirement | Why it existed | Old checks | Now |
|---|---|---|---|
| A complete button-only session, both key maps | M4.1 acceptance item 1 | `screens`, orientation key map | `touch` reaches every control and screen with a finger. `keys` shows that no key acts |
| Short press moves the selection or turns a page | Use without touch | `screens`, `review-flow`, page checks | Page controls on screen, also for a long note. There is no selection |
| Hold Next 600 ms to select, hold Previous to go back | Two keys had to do four things | `hold`, `gate`, `case-5`, `case-6`, `gesture-ownership` | On-screen controls and Back |
| A hold belongs to one key and starts after the paint | A held key must not confirm a rating by accident | `reversal`, `case-1` to `case-4`, `case-15`, `case-18`, `n1` | No key can act. `stale` checks the same transitions for touch |
| A key and another input cancel each other | One gesture, one owner | `chord`, `case-3`, `case-7` to `case-10`, `n3` | Keys are ignored during a touch. `fingers` keeps the several-finger checks |
| A key that is still settling does not act | The SDK publishes a change after 5 ms | `settling`, `n2`, `n3` | No key can act |
| A key used to leave does not reach Apps | Apps repeats a held key | `case-11`, `case-12`, `case-14` | Leaving uses a finger. `leaving` checks the finger and Power Confirm |
| Physical Back works with a finger on the glass | Back always had to work | `physical-back`, `case-17`, `case-18` | The X4 Pro has no such key. The header arrow and the edge swipe are Back |

Still required and still checked: touch ownership across a return, rotation,
repaint and hidden samples (`touch-back`, `case-14` to `case-17`, now `stale` and
`fingers`), Power Confirm while leaving (`case-13`, now `leaving`), the screenshot
keys (`chord`, now `system-keys`), visible text (`text`) and retry after a failed
exit (`lifecycle`, now `leaving`).

One behavior changed on purpose. A key that is held while the reader leaves with
a finger is not waited for. The launcher then treats that key as it treats any held key.

## Check on the device

1. Complete touch-only sessions in portrait: both study modes, ratings, repeat,
   reading, Help, About, Continue after reopening, and leaving. Other orientations
   are not part of this milestone. See the M4.1 port record on its own branch.
2. Press and hold each side key on every screen. Nothing may change or repaint.
3. Check corner taps, quick taps just after a refresh, slow taps, two fingers and
   the edge swipe. Note any tap that has to be repeated.
4. With a finger down, open and close the light panel. Lifting the finger must do
   nothing.
5. Check Power, double Power, Home, the screenshot keys and sleep on a rated
   answer. Then reopen 不说.
6. Set short Power to refresh the screen. Press it with a finger on Continue, then
   lift the finger. The rating must stay unconfirmed.
7. Check that the first-open notice is readable and does not touch the controls,
   also with the installed UI fonts.
