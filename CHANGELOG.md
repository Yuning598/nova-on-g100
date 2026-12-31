# DC-G100 fork changes

## v0.1.0-beta.1 · 2026-12-31

**Original DC-G100, build 1.31 only.** Based on [MrJoshMurray/nova-on-g100 at 1dce2e6](https://github.com/MrJoshMurray/nova-on-g100/commit/1dce2e6c27916318be96f74f4b6643ed37189e71) with [NOVA at a9cc1b0](https://github.com/frxncyyy/nova/commit/a9cc1b0e83dbb9e46ed2e8461c1ce703b6fa3fb1). The 1.30 binary and shared LUT pack are unchanged.

- Ignore stale input and display state after a power-switch restart. Cancel pending Fn1 opens when live view stops.
- Release the display if the active menu loses its buffer or index information.
- Redraw the menu when either buffer changes. Limit cache maintenance to the affected lines, including the final EVF row.

**Verification:** startup and basic menu use on one 1.31 camera; film colour changes observed in live view. Eleven offline ARM tests passed. The GCC 16.2.0 build matched the application used on the camera byte for byte.

**Still to check:** JPEG output, video recording, LiveND and long sessions. Camera power saving can still blank the display while the menu is open.
