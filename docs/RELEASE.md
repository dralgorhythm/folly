# Making a release

What goes out is two packages from one commit: the zip a player copies to their card, and the website, which offers that zip and the manual.
Everything up to "Publish" happens on your own machine and can be undone.

## Before

1. `main` is green, and the board has run a build of it: `docs/BOARD_TESTING.md`. Only options whose log row there says pass are on.
2. **The version** is `docs/VERSION.txt`. After a change, run `tools/make_install_page.py`.
3. **The manual and its pictures.** In a clean clone they need two host programs and the site's data first:
   ```sh
   cmake -S tests -B tests/build && cmake --build tests/build -j8 --target render_shots film_lessons
   python3 web/tools/make_data.py
   ```
   Take the `draft` line out of `web/manual/manual.md`. `python3 web/tools/make_manual_page.py --release` lists the pictures that no longer match their screen,
   and `--shots` draws them again. `web/tools/make_readme_pictures.py` draws the README's (`CHROME=` says where Chrome is).
4. **The credit's wording** follows how much of the code is still Nemesis's: run `tools/nemesis_share.py` and put the figures in `docs/RELEASE_LICENSING.md` (d).
5. **How much there is of everything.** `tools/card_counts.py write` puts the numbers of presets, samples, kits, Starters, cards and phrases where the docs name them.
6. Commit all of it. `make_release.sh` refuses to start with uncommitted changes.

## Make and check

In a clean clone, with a C++ compiler, cmake, node, Chrome (`CHROME=`), ffmpeg, poppler's `pdfinfo` and `zip`:

```sh
tools/make_release.sh
```

About 20 minutes on four cores. It fetches the two compilers CI uses, unless `ARM_GNU_ROOT` is set and an `emcmake` is on the PATH; another version of either gives
another image. It stops at the first step that fails and says why.

`tools/release_check.py` holds both packages to one commit, the bootloader's format, the licences and notices, a credit for every sample, and the name. The last step unpacks
`folly-source.zip` and makes the card's package from it: the same bytes, which proves that the source is complete.

Then install the zip on a card by its own `INSTALL.txt`, on the board. `NEMDIAG.TXT` (an empty file of that name at the card's root, then STOP) says which `commit` runs.

## Publish (the owner's step)

The packages may only go out together with their source (`docs/RELEASE_LICENSING.md` b): either the repository is public and the commit is tagged, or `folly-source.zip` is offered
beside the downloads and LICENSES.txt, the manual and the credits page point there. They print the repository's address.

Upload the site by its `HOSTING.txt`. Its download link is the repository's latest release, so make that in the same hour. Then register Folly on rackears.io.
