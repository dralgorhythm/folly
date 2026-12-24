# Making a release

What goes out is two packages from one commit: the zip a player copies to their card, and the website, which offers that zip and the manual. Everything
here can be done and undone on your own machine. Only the last section reaches the public, and it is the owner's.

## Before

1. `main` is green, and the board has run a build of it: `docs/BOARD_TESTING.md`. Only options whose log row there says pass are on.
2. **The version** is `docs/VERSION.txt`, and everything reads it from there. After a change, run `tools/make_install_page.py`.
3. **The manual.** Take the `draft` line out of `web/manual/manual.md`. `python3 web/tools/make_manual_page.py --release` lists the pictures that have gone stale, and
   `--shots` draws them again. `web/tools/make_readme_pictures.py` does the same for the README's. (Words cannot be missing by then: a new knob, message or gesture with none fails its own pull request.)
4. **The credit's wording** follows how much of the code is still Nemesis's: run the count in `docs/RELEASE_LICENSING.md` (d) again.
5. **How much there is of everything.** `tools/card_counts.py write` puts today's presets, samples, kits, Starters, cards and phrases where the docs name a number.
6. Commit all of it. A package made with uncommitted changes says so, and `release_check.py` refuses it.

## Make

Needs the Arm GNU toolchain CI uses, 14.2 (`ARM_GNU_ROOT`; `tools/arm_check.py` fetches it into `~/.cache/folly-arm`, and another version gives another image), a C++ compiler,
Emscripten at the version in `.github/workflows/ci.yml`, node, Chrome (`CHROME=`), poppler's `pdfinfo`, and `zip`. In a clean clone, in this order:

```sh
tools/check_all.sh                                                               # everything: host, ARM, WASM, the site in Chrome
tools/make_install_zip.sh                                                        # the card's package
emcmake cmake -S web -B build-web && cmake --build build-web -j8                 # the web version
python3 web/tools/make_data.py                                                   # its presets and wavetables
tools/make_manual.sh                                                             # the manual as a PDF
python3 web/tools/film.py                                                        # the films and sounds on the start page (needs ffmpeg)
tools/make_site_zip.sh folly-website.zip                                         # the site, with all of that in it
git archive --prefix=folly/ -o folly-source.zip HEAD                             # the source of these binaries
```

## Check

```sh
tools/release_check.py web/www/downloads/folly-$(cat docs/VERSION.txt)-install.zip folly-website.zip
```

It holds both packages to one commit, the bootloader's format, the licences, notices and sample credits, and the name. The image is made the same every time: a second clone, or
the source zip unpacked, gives the same CRC. That is worth doing once per release, because it proves the source zip is complete.

Then install the zip on a card by its own `INSTALL.txt`, on the board. `NEMDIAG.TXT` (an empty file of that name at the card's root, then STOP) says which `commit` runs, and so does
every line of `/MY FOLLY/CRASH.TXT`.

## Publish (the owner's step)

The site goes up first: `README.md` links to it, and is the first thing anyone sees when the repository opens. Its download link is the repository's latest release, so make that in the same hour.
The packages may only go out together with their source (`docs/RELEASE_LICENSING.md` b): either the repository is public and the commit is tagged, or `folly-source.zip` is offered
beside the downloads and LICENSES.txt, the manual and the credits page point there. The repository's address is printed in all three, and it still has "nemesis" in it. After that: upload the site by its
`HOSTING.txt`, and register Folly on rackears.io.
