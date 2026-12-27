# Making a release

What goes out is two packages from one commit: the zip a player copies to their card, and the website, which offers that zip and the manual. Everything
here can be done and undone on your own machine. Only the last section reaches the public, and it is the owner's.

## Before

1. `main` is green, and the board has run a build of it: `docs/BOARD_TESTING.md`. Only options whose log row there says pass are on.
   The last change before that build is the order of the sound's code in flash: `tools/board_cost.py BUILD --order`, in a pull request of its own (0.6 to 1.9 points of a block,
   modelled). It ages in a few merges, so after the release `firmware/platform/code_order.ld` is emptied again.
2. **The version** is `docs/VERSION.txt`, and everything reads it from there. After a change, run `tools/make_install_page.py`.
3. **The manual and its pictures.** In a clean clone they need two host programs and the site's data first:
   ```sh
   cmake -S tests -B tests/build && cmake --build tests/build -j8 --target render_shots film_lessons
   python3 web/tools/make_data.py
   ```
   Take the `draft` line out of `web/manual/manual.md` (the `---` under it may stay). `python3 web/tools/make_manual_page.py --release` lists the pictures that have gone stale,
   and `--shots` draws them again. `web/tools/make_readme_pictures.py` draws the README's (`CHROME=` says where Chrome is). Words cannot be missing by then: a new knob, message or
   gesture with none fails its own pull request.
4. **The credit's wording** follows how much of the code is still Nemesis's: `tools/nemesis_share.py` counts it. Put the figures in `docs/RELEASE_LICENSING.md` (d).
5. **How much there is of everything.** `tools/card_counts.py write` puts today's presets, samples, kits, Starters, cards and phrases where the docs name a number.
6. Commit all of it. A package made with uncommitted changes says so, and `release_check.py` refuses it.

## Make and check

In a clean clone, with a C++ compiler, cmake, node, Chrome (`CHROME=`), ffmpeg, poppler's `pdfinfo` and `zip`:

```sh
tools/make_release.sh
```

It fetches the two compilers CI uses (`tools/arm_check.py`, `tools/ci_emsdk.sh`) unless `ARM_GNU_ROOT` and an `emcmake` on the PATH are there already; another version of either gives
another image. It stops at the first step that fails and says why. The order matters: the checks test the firmware, the web version, the package and the PDF they find, and a clean clone has none. Practised on
2026-12-26 on four cores, at `c2ccb49ea`:

| Step | Time |
|---|---|
| Emscripten, 1.6 GB, the first time (the ARM compiler was there already) | 32 s to 2 min |
| the firmware, the web version and its data | 2 min |
| the card's package and the PDF | 1 min |
| `tools/check_all.sh` | 13 min |
| the site's films, the site, the source package and the check of both | 1 min 15 s |
| the card's package again, from the source package | 1 min |

`tools/release_check.py` holds both packages to one commit, the bootloader's format, the licences and notices, a credit for every sample, and the name. The last step unpacks
`folly-source.zip` and makes the card's package from it: the same bytes, which proves that the source is complete.

Then install the zip on a card by its own `INSTALL.txt`, on the board. `NEMDIAG.TXT` (an empty file of that name at the card's root, then STOP) says which `commit` runs, and so does
every line of `/MY FOLLY/CRASH.TXT`.

## Publish (the owner's step)

The site goes up first: `README.md` links to it, and is the first thing anyone sees when the repository opens. Its download link is the repository's latest release, so make that in the same hour.
The packages may only go out together with their source (`docs/RELEASE_LICENSING.md` b): either the repository is public and the commit is tagged, or `folly-source.zip` is offered
beside the downloads and LICENSES.txt, the manual and the credits page point there. The repository's address is printed in all three, and it still has "nemesis" in it. After that: upload the site by its
`HOSTING.txt`, and register Folly on rackears.io.
