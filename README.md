<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/logo-light.svg">
    <img alt="NOVA" src="docs/images/logo-light.svg" width="420">
  </picture>
</p>

<h3 align="center">Film looks and photo tools for the original Panasonic LUMIX DC-G100</h3>

<p align="center">
  <a href="README_CN.md"><b>简体中文</b></a> ·
  <a href="g100/README.md#install"><b>Install</b></a> ·
  <a href="g100/README.md#use"><b>Use</b></a> ·
  <a href="g100/README.md#if-something-goes-wrong"><b>Help</b></a> ·
  <a href="g100/docs/TESTING-1.30.md"><b>Build 1.30</b></a> ·
  <a href="g100/docs/FINDINGS.md"><b>Technical notes</b></a> ·
  <a href="CHANGELOG.md"><b>Changes</b></a>
</p>

**DC-G100 · build 1.31 · v0.1.0-beta.1**

This fork of [MrJoshua’s DC-G100 port](https://github.com/MrJoshMurray/nova-on-g100/tree/1dce2e6c27916318be96f74f4b6643ed37189e71) focuses on menu input and display stability. It checks that NOVA is still running before handling input, cancels menu opening if live view stops, and redraws the menu if either display buffer changes.

On one DC-G100, the beta started and the menu worked. Film colours appeared in live view. JPEG output, recording and long sessions still need separate checks. See the [11 offline ARM tests](g100/README.md#offline-ui-tests) and [file checksums](g100/SHA256SUMS).

It runs from the SD card and uses the camera's temporary memory only. Nothing is written to flash, and taking the battery out for 30 seconds removes it.

<table>
  <tr>
    <td width="33%"><img src="g100/docs/images/home.png" alt="NOVA home screen with a film loaded"><br><sub><b>Home</b></sub></td>
    <td width="33%"><img src="g100/docs/images/film-shelf.png" alt="Film shelf showing film canisters"><br><sub><b>Film shelf</b></sub></td>
    <td width="33%"><img src="g100/docs/images/fine-tune.png" alt="Fine-tune page with strength, white balance and tone curve"><br><sub><b>Fine-tune</b></sub></td>
  </tr>
</table>

<sub>Screens from the G100 version, captured in an emulator.</sub>

## Which camera do you have?

| Camera | Start here |
|---|---|
| DC-G100, build 1.31 | [1.31 guide](g100/README.md#install) · this beta |
| DC-G100, build 1.30 | [Upstream 1.30 guide](g100/docs/TESTING-1.30.md) · unchanged binary, not tested in this fork |
| DC-G100D | [SodaPromise/nova-on-g100d](https://github.com/SodaPromise/nova-on-g100d). This repository is not for you |

Both DC-G100 builds show "Ver 1.3" in the camera's menu. The loader scripts can tell them apart, and stop before changing anything if the camera does not match.

> [!WARNING]
> **Never use G100D files on a DC-G100, or the other way round.** This fork still contains the original G100D files. On a DC-G100, use only what the [`g100/`](g100/README.md) guides tell you to.

## Features inherited from upstream

- **Film looks** in live view, JPEGs and video, with a film shelf and fine-tuning
- **Your own `.cube` files**, loaded from the card
- **JPEG grain** in three strengths, using the camera's own grain filter
- **Frame guides** on the rear screen and in the viewfinder
- **Touch or buttons**, with a battery level in the menu

See [what works](g100/README.md#what-works) for the details, and the [roadmap](g100/README.md#roadmap) for what might come next.

## Help with testing

**Why does Live LUT say Off when I can see the film?** Film Shelf and Live LUT are separate. A loaded film can colour live view without an additional LUT. To compare, leave Live LUT off and toggle the same film with MENU/SET.

For a reproducible test, note the application version, camera build, screen or viewfinder, and whether the effect appears in live view, a saved JPEG or a recording.

Please do not post Panasonic firmware files or memory dumps.

## What is in this repository

| Folder | Contents |
|---|---|
| [`g100/`](g100/README.md) | Everything for the original DC-G100: files, loaders, source and notes |
| `dist/firmware-v0.913/NOVALUTS.BIN` | Film colours, used by both cameras |
| `developer/` | Shared source from NOVA-on-G100D, needed to build the G100 version |
| Everything else | From NOVA-on-G100D, for the DC-G100D only. See [its README](docs/G100D-README.md) |

## Credits and licence

- [NOVA](https://github.com/frxncyyy/nova) by frxncyyy and contributors
- [NOVA-on-G100D](https://github.com/SodaPromise/nova-on-g100d) by SodaPromise
- [DC-G100 port](https://github.com/MrJoshMurray/nova-on-g100) by MrJoshua
- Build 1.31 stability changes, ARM tests and camera checks by [Yuning598](https://github.com/Yuning598)
- Build 1.30 tested by [riley-martin](https://github.com/riley-martin)

MIT with the Commons Clause: free to use, change and share, but not to sell. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This is an unofficial project, not connected with Panasonic. You use it at your own risk.
