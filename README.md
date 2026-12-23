# Folly

Free firmware for the Randomwaves Drumboy Pro, based on Nemesis by Ulf Sandfrost, with a web version that runs the same code in a browser. Beta 2.

Folly is an independent project, not made or supported by Randomwaves.

It plays ten lanes of synth, drum and sampler sounds, with a step sequencer, a tracker, song mode, line-in recording, slicing, and export of a song to WAV, stems and MIDI.

## Install

Follow `docs/INSTALL.txt`. You need the release package and your Drumboy's SD card. Keep a backup of the card: the installer deletes the original firmware file from it.

## Build and check

`tools/check_all.sh` runs the host tests, the website tests in headless Chrome, and the ARM build. The firmware needs the Arm GNU toolchain (`ARM_GNU_ROOT`) and the web version needs Emscripten. See `docs/BRINGUP.md` for flashing and for what only the board can prove.

Worlds, effects, Starters, cards, engines, kits and presets are open collections, with more to come. To add your own, start with `CONTRIBUTING.md`.

To change something, start with `docs/CHANGING.md`: what to edit for each kind of change, and the check that proves it. How a change goes in is `docs/WORKFLOW.md`. What has changed since Nemesis, with the numbers before and after, is `docs/IMPROVEMENTS.md`.

A comment that cites `design L12` or `design 14.3` means a row of `docs/DESIGN.md`.

CI (`.github/workflows/ci.yml`) runs `tools/check_all.sh --quick` (the host tests and the preset files), the ARM build, and the WASM build with the website tests in headless Chrome on every push and pull request to `main`. Making a release: `docs/RELEASE.md`.

## Licence

GPL 3 or later: see `LICENSE`. Parts by other people keep their own licences: see `THIRD_PARTY_NOTICES.md`. There is no warranty of any kind.
