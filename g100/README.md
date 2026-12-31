# NOVA for the original DC-G100

[Project home](../README.md) · [简体中文](../README_CN.md) · [Beta changes](../CHANGELOG.md)

An experimental port of NOVA to the **original Panasonic LUMIX DC-G100**, by MrJoshua. It runs from the SD card and uses temporary memory only: nothing is written to the camera's flash, and taking the battery out for 30 seconds removes it.

> **Do not use the G100D installer or its flash files from this repository on a DC-G100.** They are for a different camera. Use only the files named on this page.

## Will it work on my camera?

It is made for one firmware build, known here as **1.31**. That camera shows "Ver 1.3" in its menu, but so do cameras with at least one other build. The loader script checks the camera's code first, and stops before changing anything if it does not match.

For this fork’s 1.31 beta, basic startup and menu operation were checked on one camera. The application and LUT pack are listed in [SHA256SUMS](SHA256SUMS). Run `shasum -a 256 -c g100/SHA256SUMS` from the repository root to verify both files.

There is also a separate **version for build 1.30**, working on one camera. See [NOVA for build 1.30](docs/TESTING-1.30.md). The rest of this page is about 1.31.

## What works

The table below records **upstream** results, not a fresh validation of every feature in this fork.

| Feature | Status |
|---|---|
| NOVA menu, by buttons and touch | Working on the camera |
| Film shelf, fine-tuning and live peek | Working on the camera |
| Film looks in live view, JPEGs and video | Working on the camera |
| Settings saved to the card | Working on the camera |
| Your own `.cube` files | Working on the camera |
| Frame guides and safe area, on the rear screen and in the viewfinder | Working on the camera with 2.39:1 in 16:9 video. Not recorded in the video |
| Battery level in the menu (100, 75, 50, 20 or 5%) | Working on the camera; seen at 20% only |
| JPEG grain: Low, Standard and High | Working on the camera |
| LiveND: averages the frames of a Live View Composite | Included, not tested on the camera yet |
| Video tools, Open Gate | Not included yet |

The interface is in English only, to save memory.

## Install

You need a Mac or Linux computer with Python 3, a spare SD card, and the read tool from [lumix-gx8-usb-service](https://github.com/gavenomix/lumix-gx8-usb-service) at `~/github/lumix-gx8-usb-service`, with its requirements installed. Upstream tested this procedure on macOS. This fork does not bundle the external USB dependency or a machine-specific adapter.

1. Copy `g100/dist/G100DLDR.BIN` and `dist/firmware-v0.913/NOVALUTS.BIN` to the top level of the card. The second file holds the film colours.
2. Unplug USB and take the camera's battery out for 30 seconds.
3. Put the card and battery back. Hold **Fn4 + WB + DISP** while switching on, then plug in USB.
4. From the top of this repository, run:

   ```
   python3 -I g100/g100_ram_loader.py --install
   ```

5. Unplug USB, then switch the camera off and on normally. Wait for "NOVA ready".

NOVA stays available when you switch off and on. Repeat the steps after the battery has been out, or to install a new version.

## Use

| Control | What it does |
|---|---|
| Fn1 | Open NOVA (when you let go), or close it |
| Arrows | Move |
| MENU/SET | Open, or load a film |
| Fn2 | Back |
| DISP | Peek at live view |
| Half-press | Close NOVA and focus |
| Touch | Tap, drag and swipe in the menu |

### Your own `.cube` files

Put them in a folder called `LUTS` at the top level of the card. Names must be 8 characters or fewer, ending in `.CUB`, for example `MYLOOK.CUB`. Files up to 33-point work; 65-point files are too big. They appear in NOVA under **Live LUT**.

### JPEG grain

Open **Fine-tune**, scroll down to **Grain and texture**, and set **Grain (photos)**. It uses the camera's own grain filter, so it affects JPEGs only, not RAW files, live view or video. After switching on, it stays off until you load a film or change the setting. JPEG files are roughly twice as big with grain on.

### Frame guides

Open **Overlays**, choose a guide, then set **Picture shape** to match your photo or video format, such as 16:9 for video. NOVA cannot read the format from the camera yet, so change it when you change format.

The guides stay off in one half-resolution viewfinder mode, shown as **Viewfinder (12)** beside **Display in use** on the About page.

The film name shows for about 4 seconds after start-up or closing NOVA. You can turn it off under **Interface**.

NOVA creates `NOVA.CFG`, `NOVA.NEW` and `NOVA.RUN` on the card.

## If something goes wrong

- **The camera locks up:** take the battery out for 30 seconds. To start without NOVA, take the card out too.
- **The screen goes black while the menu is open:** the camera's own power saving does not see your button presses there. Set **Setup > Economy > Auto LVF/Monitor Off** to a longer time or **OFF** for now.
- **NOVA does not appear:** switch off and on once more. It skips one start if the previous one was interrupted, for example by switching off within a few seconds.
- **"Film needs NOVALUTS.BIN":** that file is missing from the top level of the card.
- **The loader script stops with a mismatch:** your camera has a different build. Nothing has been installed.

## Build

Use `arm-none-eabi-gcc`, Python 3 with the packages in `developer/simulator/requirements.txt`, and [frxncyyy/nova at a9cc1b0](https://github.com/frxncyyy/nova/tree/a9cc1b0e83dbb9e46ed2e8461c1ce703b6fa3fb1). Pass an **absolute path** to that separate NOVA checkout:

```
python3 -I g100/source/build.py /absolute/path/to/nova 131
```

The result is `g100/source/obj/G100DLDR.BIN`. Add `130` to the end of the command to make `G100DL30.BIN` for build 1.30 instead. Most of the code is shared with NOVA and NOVA-on-G100D; `g100/source/` holds only what is different on this camera.

Camera addresses, hooks and pitfalls are in [docs/FINDINGS.md](docs/FINDINGS.md). No Panasonic firmware is included here. Please do not add firmware files or memory dumps.

### Offline UI tests

With the ARM toolchain and [uv](https://docs.astral.sh/uv/) installed, run from the repository root:

```sh
uv run --no-project --python 3.12 --with unicorn==2.1.4 --with pyelftools==0.32 \
  python -I g100/source/build.py /absolute/path/to/nova 131 --test-ui
cmp g100/source/obj/G100DLDR.BIN g100/dist/G100DLDR.BIN
```

Nine tests run on the production ELF. Two use a separate ELF with platform inlining disabled to check buffer replacement and the last viewfinder row. They simulate hardware services, not a complete camera. No USB connection or camera firmware is needed. The comparison checks exact bytes with the reference toolchain (GCC 16.2.0, binutils 2.47); other versions may differ.

## Roadmap

Planned or being looked into. Nothing here is promised, and some of it may turn out not to be possible on this camera.

| Feature | Where it stands |
|---|---|
| Frame guides that follow your photo or video format automatically | For now you set **Picture shape** by hand when you change format |
| LiveND | Included; needs testing on the camera. It does not stop by itself yet, so press the shutter to finish |
| Video tools (bitrate, recording limit, Synchro Scan) | Addresses not found yet |
| Open Gate | Addresses not found yet; may not be possible |
| 1.33x anamorphic desqueeze | New idea, not in NOVA. The aim is a corrected live view for framing; recorded files would still need desqueezing when editing |

## Credits and licence

- NOVA by frxncyyy and contributors
- NOVA-on-G100D by SodaPromise
- DC-G100 port by MrJoshua
- Build 1.31 stability changes and tests by Yuning598

MIT with the Commons Clause (not for sale). See [LICENSE](../LICENSE) and [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

This is an unofficial project, not connected with Panasonic. You use it at your own risk.
