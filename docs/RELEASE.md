# Making a release

What goes out is two packages from one commit: the zip a player copies to their card, and the website, which offers that zip and the manual.
Everything up to "Publish" happens on your own machine and can be undone.

## What goes in one

Releases go by milestone, never by date. Each has a GitHub milestone with a goal of one line.

| Number | What is in it | When it ships |
|---|---|---|
| 1.0.1 | fixes only | at once for a crash, a lost song or an install that fails; smaller fixes wait for the next release |
| 1.1 | one headline (a World, an engine or an effect) with its presets and songs, and the fixes since | when its milestone is empty |
| 2.0 | a change so big that players learn Folly again | when the owner says so |

- **`main` never waits for a release.** What isn't finished moves to the next milestone. If the headline is stuck and fixes wait, they ship as a fix release.
- **A fix release holds no half-made feature.** It is made from `main` while `main` has only fixes since the last tag. After that, branch from the tag and
  cherry-pick the fixes, each merged to `main` first.
- **Songs, kits and presets saved by any release from 1.0 on open in every later one** and play what they played (`docs/STORAGE.md`). The other way is not promised:
  the notes of each release say that a song saved in it may lose something in an older one.
- **The way out:** the checks below, an hour's run on the board, then the owner plays it and says go.

## Before

1. `main` is green, and the board has run a build of it: `docs/BOARD_TESTING.md`. Only options whose log row there says pass are on.
2. **The version** is `docs/VERSION.txt`. Change it last, in the pull request the release is made from: until that version is out, a site built from `main` offers no download. After a change, run `tools/make_install_page.py`.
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

In this order, because the install page links to the release's zip and its source by the tag:

1. Tag the commit the packages were made from: `v` and the version, such as `v1.0`.
2. Make that tag's release on GitHub, with `folly-VERSION-install.zip` and `folly-source.zip` as its files. It is public from then on.
3. Run the workflow "publish the site" (`.github/workflows/site.yml`) on `main`, with the tag as what to build. It finds the release, so the pages offer the download.
4. Open the site, press the download, and play a note in Online Folly. The address without its last slash has to work too.
5. Register Folly on rackears.io.

The same workflow puts `main` online at any time, with nothing filled in. Until the version in `docs/VERSION.txt` has a release with its install zip, the site says so and offers no download.
An earlier site comes back by running the workflow with its tag.
