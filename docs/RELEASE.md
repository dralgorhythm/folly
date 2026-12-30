# Making a release

What goes out is two packages from one commit: the zip a player copies to their card, and the website, which offers that zip and the manual.
GitHub builds and checks both, waits for the owner's yes, publishes the zip, and builds the website from its tag (`.github/workflows/release.yml`).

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
  The test `released` plays files that 1.0, 1.1 and 1.2 themselves saved. A release that stores something new adds a folder of its own, saved by its own build (`tests/app/test_released.cpp`), and
  nobody writes a released folder again.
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
6. **The notes**: a file in `docs/releases/`, named by the version (`1.0.1.md`). First what this release is, in a sentence or two; in a 1.1, a section for each new thing;
   then `## Fixed` and `## Known issues`. `tools/release_notes.py 1.0.1` prints them as they will stand on GitHub, inside the frame every release has
   (`docs/releases/every-release.md`: installing, old songs, warnings, files), and says what is out of the format.
7. Merge all of it. A fix release from its own branch needs three things more: its notes on `main`, which is where they are read; `main`'s workflows on the branch
   (`git checkout origin/main -- .github/workflows`), because GitHub lets no workflow tag a commit whose workflows differ; and the workflow CI run by hand on the branch.
   The workflow "release" still starts on `main`: the branch goes in its first field.

## Make, check and publish

1. **Start the workflow "release"** on `main`, with the branch or commit to release (empty: `main`) and "practice" off: in a browser on GitHub, under Actions, or
   ```sh
   gh api -X POST repos/dralgorhythm/folly/actions/workflows/release.yml/dispatches -f ref=main -f 'inputs[ref]=' -f 'inputs[practice]=false'
   ```
   It says at once what would stop it at the end: a version that is out, CI that is not green on that commit, notes that are missing, an approval nobody would be asked for.
2. **It builds**, for about half an hour, with every check, and then waits. The run's page shows the notes and the files' checksums, and holds the files.
3. **Try those very files.** Download them from the run's page, install the zip on a card by its own `INSTALL.txt`, and run the board for an hour. `NEMDIAG.TXT` (an empty file of
   that name at the card's root, then STOP) says which `commit` runs. The run waits up to 30 days; a fault found here means
   rejecting it and starting a new one.
   **It waits, and `main` moves on.** Only a change to a workflow on `main` matters: GitHub then refuses to let the run make the tag. The way out: the owner makes the tag by hand on the
   run's commit (`git push origin COMMIT:refs/tags/v1.0.1`) and approves, or runs the failed job again. Not tried yet. A tag on any other commit stops the run.
4. **The owner approves**, on the run's page or in GitHub's phone app (Review deployments). That is the go: the workflow tags the commit (`v1.0.1`), makes the release with
   `folly-VERSION-install.zip` and `folly-source.zip`, downloads both again to compare them, and publishes the website from the tag.
5. If a job fails after the yes, "Re-run failed jobs" goes on from there, never "Re-run all jobs". For the website, running "publish the site" with the tag does the same.
6. Open the site, press the download, and play a note in Online Folly. The address without its last slash has to work too.

**Practice** is the workflow's default. It does the same, the wait for a yes included, up to a draft that only the owner can see, compares the uploaded files with the built ones, and deletes it. Run one after a change to
the workflow or to a script it uses. A practice of an old tag has to give that release's checksums.

The binaries only go out with their source (`docs/RELEASE_LICENSING.md` b): that is the tag, and `folly-source.zip` beside the download.

### What it needs on GitHub

An environment named `release` (Settings, Environments) with the owner as required reviewer, "Prevent self-review" off, and deployments from `main` only. Without the reviewer, a real
release refuses to start. Only the job behind that approval may write, and it runs nothing from the commit it publishes.

### By hand

`tools/make_release.sh` is what the workflow runs, and it works in a clean clone with a C++ compiler, cmake, node, Chrome (`CHROME=`), ffmpeg, poppler's `pdfinfo` and `zip`. It
fetches the two compilers CI uses, unless `ARM_GNU_ROOT` is set and an `emcmake` is on the PATH; another version of either gives another image. It stops at the first step that fails and says why.
`tools/release_check.py` holds both packages to one commit, the bootloader's format, the licences and notices, a credit for every sample, and the name. The last step makes the card's package
again from `folly-source.zip`: the same bytes, which proves that the source is complete.

## The website alone

The site shows what the download holds. So the workflow "publish the site" (`.github/workflows/site.yml`), with nothing filled in, builds the newest release's tag. To mend the live site between
releases, put the mend on `main`, pick it onto a branch from that tag, and run the workflow with the branch. An earlier site comes back by running it with its tag. `main` goes online only when
it is typed: it may hold things that no release has yet. While the version in the commit's `docs/VERSION.txt` has no release, its site says so and offers no download.
