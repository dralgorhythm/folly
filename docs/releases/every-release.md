@NOTES@

## Install or update

Download **`folly-@VERSION@-install.zip`** below, and follow [all the steps](https://fouronthefjord.org/folly/install.html) or the `INSTALL.txt` inside. It takes about ten minutes.

1. **Copy your whole SD card to a computer first.** The installer removes the firmware file that is on the card, and your copy is the way back.
2. If the card has a `FOLLY` folder, delete it. Never delete `MY FOLLY`: it holds your songs, sounds and settings.
3. Put the `.bin` file and the `FOLLY` folder at the top level of the card.
4. Switch on, and wait for about 20 seconds.

Songs, kits and presets saved in any version since 1.0 open in this one. The other way is not promised: a song saved in @VERSION@ may lose something in an older version.

To go back to the original firmware, put your old firmware file at the top of the card and switch on.

## Know this first

- Songs and kits made with the original firmware don't open in Folly. They stay on the card, unchanged, and your samples work in both.
- The card must be FAT32 with a Master Boot Record. Cards over 32 GB are usually sold as exFAT, which the Drumboy can't read.
- SYNC IN takes pulses of 3.3 volts. A modular system sends more, and that can damage your Drumboy. Use a stereo plug in MIDI OUT.
- There is no warranty of any kind.

If something breaks, [tell us](https://github.com/dralgorhythm/folly/issues/new/choose) the version and what you pressed.

## The files

- `folly-@VERSION@-install.zip` is for your card.
- `folly-source.zip` is the source this version was made from. It makes the same install zip, byte for byte.

Folly builds on the original firmware by Randomwaves and on Nemesis by Ulf Sandfrost. It is free software under the GNU GPL, version 3 or later, and `LICENSES.txt` in the zip names everybody whose work is in it. It is an independent project, not made or supported by Randomwaves.
