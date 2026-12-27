# The SD card

What the firmware is built to do with a card, and what has and has not been shown.

**Disclaimer:** Folly is free software, given as it is, with no warranty of any kind. You use it at your own risk. Keep a copy of your SD card: a power cut during a save, or a failing card, can lose data, and installing other firmware on your device is your own choice. The makers accept no liability for lost data or for damage to cards or devices.

## The aim

On a healthy card: **a save either completes, or the previous version stays, and the card stays readable on a computer.**

That is what the design aims at and what the tests below check. It is not a guarantee, and it does not mean a card can never be corrupted. The SD specification gives no protection to data being written when the power goes, and a card can simply fail. A sector of a folder or of the FAT holds many files' records, so if a cut destroys a whole sector of those, or the flash page around it, no scheme of files on FAT can save what it held. What the firmware does is make sure it never makes things worse itself.

## The rules

**A normal start writes nothing.** The firmware mounts the card, lists it and reads what it needs; the folders it needs are made at the first save.
The exceptions, all below: a preset replace that a power cut stopped half way is finished, an old `/CATHODE` folder gets its new name (both after the
card check), and a crash is written down. The test files `NEMRUN.TXT` and `NEMSOAK.TXT` also make a start write. A card that has never been saved to has an empty library.

**The preset index** is rebuilt in memory and goes to the card with the next save, or by itself once the card check has passed, nothing plays and no
key or knob has moved for 0.8 s (`Card::keepIndex`). So only the first start with new presets reads all their files. It is tried once after each start
of the card, says nothing when it fails, and is left out when less than about 580 KB is free, which songs need more.

**The whole file system is checked before the first write after a start**, and again after a fault or a card put back
(`firmware/src/storage/CardCheck.cpp`). FatFs believes the FAT: a cluster marked free is free, whatever a folder says, so healthy firmware makes a
damaged card worse. The check reads every FAT entry, folder and chain, shares no code with FatFs, and writes nothing. (The second FAT is not read: it
may be behind the first, and nobody plays from it.) The main loop runs it from the first picture on, two reads a pass, also while the song plays; a
write that comes sooner does the rest at once.

- Refused: a FAT entry outside the volume, a file running through a free cluster, two files sharing a cluster, a file cut short, a backup boot sector
  that describes a different volume, a volume bigger than the card, the hard-error flag. Also FAT12 and FAT16 (cards of 2 GB and less), which the
  check does not read.
- Allowed, because a power cut can leave them and they do no harm: lost clusters, a chain longer than its file, a second FAT behind the first, the
  clean-shutdown flag being off.
- Cleared: old data after a folder's end mark, up to 16 clusters of it (more is refused). A new file overwrites the mark, and it would come to life as entries.

A refused card keeps playing, and saves fail with the reason on the screen. **The firmware never repairs or formats anything.**

The check's map is 256 KB, enough for 2 million clusters. A volume with more in use is walked once per 2 million: 512 GB at 64 KB clusters takes four
walks when full, one when nearly empty. It also counts the free clusters and hands FatFs the first, which FatFs would otherwise look for from the
start of the FAT, a sector at a time.

**What is wrong with the card is said once, when it is found out:** at the start, when a card is taken out, and when a save fails (`Card::problem`,
`Card::news`).

| The card | What the board does | The message |
|---|---|---|
| None, or taken out while it plays | Plays on; put back, it is used within a second | NO CARD IN THE SLOT |
| Blank, exFAT (how 64 GB and more are sold), NTFS, or a GUID partition table | Plays the demo | FORMAT THE CARD ON A COMPUTER: FAT32, MBR |
| FAT12, FAT16 | Plays from it, writes nothing | the same |
| Does not start | Tries five times in as many seconds | CARD DOES NOT ANSWER: TAKE IT OUT, PUT IT BACK |
| FAT32, 4 GB to 512 GB | Everything | |
| Full | Plays, keeps every song; a deleted song makes room at once | CARD FULL, and the keys that delete a song |
| Locked in its own registers | Plays from it, writes nothing | THE CARD IS LOCKED: NOTHING CAN BE SAVED |
| Damaged | Plays what reads, writes nothing | CARD ERROR: CHECK IT ON A COMPUTER |
| Slow | Waits up to a second for each transfer; the specification allows a card half that | |

The slider on the side of a card is read by the slot, not by the card, and the stock pin list has no switch for it here. So a card with the slider at
LOCK is written to all the same.

**A file the firmware did not make is not written over.** A slot, or the kept work, whose files are not songs this build can read counts as somebody
else's (another firmware's, a newer Folly's), and a save there is refused. A file that does not read beside one that does is a damaged save of ours, and
the next save replaces it. Takes, exports and new presets only get a name that is free. The other names inside `MY FOLLY` (`PRESETS/INDEX.PIX`,
`PRESET.JNL`, `CRASH.DBP`, `KEPT.DBP`, and the unit's own `.TXT` files below) are the firmware's and are replaced; `CRASH.TXT` is added to.

**What a computer leaves for itself is not read:** names that begin with a dot, and hidden and system files. A Mac puts a `._NAME.KIT` beside each
`NAME.KIT`, and they sort first.

**A fault stops all writing until the card has been started again** (`sd_diskio.c`, `Card::beginWrite`). A failed or timed-out transfer is aborted so it
cannot land late; a write the card turned down, which only shows in the status after it, counts as failed. The volume is mounted again, as
write-protected, so FatFs holds nothing it cannot write, and reading goes on. The next save or keep starts the card as at power-on, with the whole
check before anything is written. So one fault costs one save. A card that gives a fault three starts in a row, with nothing written whole in between,
is left alone, and the screen says to check it on a computer.

**A card can be taken out and put back.** The detect switch is believed once it has said the same for 50 ms. A card put in, the same one or another, is
started within a second or two: saves, songs and presets work, and samples are read by their names. New samples are listed at the next power-on.

**Every save is read back from the card before it counts.**

**What a release brings is all in `/FOLLY`, and nothing of the player's is ever written there** (`shipped()` in `Card.cpp`, `tools/make_sd_content.py`),
so an update replaces that folder whole. The player's: `/MY FOLLY` (songs, sounds, settings, kits), `/Sample`, `/PHRASES`. A card from before 2026-12-22
has the release's files among those: with a `/FOLLY` beside them the old ones are passed over (a preset with the number of one in `/FOLLY`,
`PHRASES/FACTORY`, a kit or sample of the same name), without one they are used. A library sound the board itself wrote is the player's and wins
(`byTheBoard`: the board's files all carry one date).

**`/MY FOLLY` was `/CATHODE`** on test cards before the first release. The first start with such a card checks all of it, then renames the folder, once
(`Card::settleHome`; `testOldFolder` cuts the power at every write of it).

**Projects** are two files taken in turn, `PROJn.DBP` and `PROJn.BAK`. A save reads the newest all the way through, then overwrites the older one (or
the newest, if it turns out damaged); a mark at the end of the file counts the saves. The newest whole file is the project, and a load says so if it had
to fall back on the older one. UNDO never touches a saved song. No song is ever renamed: FatFs's rename is two directory writes, and a power cut between
them leaves two names on one chain, which is what the check refuses.

**A song from before #1964 (2026-12-26 07:01Z) is refused, not misread.** Two things changed meaning in place, and the file's version did not move for either: a sound's
values (each sound says which build's they are, `kSoundsNow` in `ProjectFile.cpp`) and a step's note, which is its pitch now and was a position (issue 1935;
`docs/STEP.md`). A file with an older sound, a lane that ends before its `home` byte, or one of the four marks
a build of that day put on an older song it kept (`noOldMark`), does not load: the song in memory stays, PROJECTS says SLOT UNREADABLE and still
shows the name, and the next save there replaces it. The same goes for a kit with an older sound, and a preset from before DRIVE and BITS were as they are.
Until the first release a change to what a sound's values mean moves `kSoundsNow`, which refuses kits too; one to a song's steps or Grounds
gets a mark in META, which no kit has (`kStepsNow`). The first: a lit step under a EUCLID rhythm waits since #2042, and before it flipped that
hit, so a song without the mark that has such a lane is refused; every other song from between the two loads. REACH is gone (#2048: how much wider a World's
RANGE got with ENERGY): its byte reads as 0 and is not used again, so a song that had one loads and its World plays the narrower range. That loss is accepted:
no Starter, card or kit ever wrote it. THIN is a byte of its own at the end of a lane's record, off in a file without it. From the release on it converts. The other way is not guarded: a build from before
the change reads a newer song's lanes on other notes, and what it saves is lost for good. Never go back to an older build with songs a newer one saved.

The mix's four movers (`Project::mixMovers`) are at the end of the effects' section, a song's and a kit's; a file without them has none. A target this build
lacks stays as it is and moves nothing.

A value a file doesn't have loads at the value that leaves the sound as it was, never at 0: a sound's and COLOUR's values carry their count, and a lane
effect's record says `kNoValue` in each place its effect has no knob for. Records from before that hold 0 there. In those of 22 bytes (up to main 0fa1fefe) ROOM's
DIFFUSION, PHASER's STAGES, STUTTER's LUCK and ICE's TONE are given their starting values when such a file loads (`getLaneEffect`). The few songs that
builds of 2026-12-27 saved between #2099 and #2109 (24 bytes, never on a card) are not told apart: an effect's next knob would load at 0 from one.

The mark went from 4 to 5 when a mover's FADE became a reading's GLIDE too, and a sound marked 4 still loads: the FADE of a mover that reads (a World, ENERGY, VEL) is
taken as 0, because it was left over from a wave and nobody heard it. A preset has no such mark: one saved before with a mover on VEL, WHEEL or TOUCH may
glide by the FADE left there. Accepted before the first release.

One exception, accepted before the first release: a sound that still holds an LFO of its own (PRISM, the sampler; gone since #2050) opens and plays without it.

**Deleting a project** removes both files, the older one first, so a power cut between the two never leaves the save before it in its place. The undo is
a copy in memory of the last song deleted, made from what a load would give. It is gone with the power, or once another song is saved to that slot. A
project that cannot be read takes one press more and has no undo.

**A song of a slot keeps its changes on its own tape** (#1864). A load over a song that came from a slot and has changes no save holds writes it to
`LEFTn.DBP` and `LEFTn.BAK`, taken in turn, beside `PROJn`'s two and never over them (`Card::beginLeft`).

- Written like the kept work, in pieces nobody waits for. Until it is on the card the kept work is still that song, so no moment has neither.
- It names the save it was made from. Once the slot holds another save it is ignored, and written over the next time. So a save makes one song of the two
  with one write, and a delete takes both. UNDO of the delete writes the very same save again, and the changes are that song's again.
- PROJECTS loads the changed song first, and the same tape once more loads the saved one. COPY takes the saved one.
- Changes made to the saved one do not go over the changes the tape already has: with notes written it takes a free slot, as below, and without them it
  is NOT SAVED. The kept work's mark says which of the two it came of (`WorkPlace::bits`).
- A tape of the firmware's own (a Starter, the DEMO, NEW SONG) that the player wrote notes into takes the first free slot instead, under its name or that
  with a number, and is the song of that slot from then on: UNDO brings it back as that. What counts as written is one function (`app/NotesMark.h`): steps, notes,
  chords, a changed phrase, a new Ground, the song's slots and what was recorded over them. Knobs, mutes, tempo and a swapped sound do not, and such a tape
  is only in UNDO until the power goes, as is any song with every slot taken. The screen says which.

**What is written is the song without its performers** (`app/Performers.h`). A card on the table and a held TEMP write into the song in memory, so a save
is made from a copy on which both have gone home: what plays does not move. A load and a new song do the same in memory first, clear the table, and drop
what still waited for a bar line; UNDO of the load brings the song back with its cards. `ctest -R performers` holds every table card to it.

**The work in memory is kept too**, in `WORK.DBP` and `WORK.BAK`, written and checked as a project's two files are, with its row of PROJECTS and
whether it was edited.

- Never while TEMP is held or a recording runs, and never to a slot.
- Stopped: written when nothing has moved for 0.8 s, on the panel or over MIDI, if something changed. A controller that never rests puts
  that off for 4 s at most. A card that was out gets the song 0.8 s after it is back; while the song plays, with its next change or at STOP.
- Playing (`DBOY_KEEP_PLAYING`): a changed song is copied in memory every 20 s at most, in the first 0.8 s without a hand on it, and written 4 KB a pass of
  the main loop. So a power cut costs about the last 20 s, more if the hands never rested or TEMP was held, and nothing after a STOP.
- The next start loads it. SHIFT held at power-on starts the demo set instead and leaves the files alone. If neither file reads, the demo set loads and
  the screen says so.
- The device remembers which kept work it loaded or wrote last. The first keep over any other one (another card, a start with SHIFT) first keeps
  of that song what a load would have kept (`keepEarlierWork`): changes to a slot's song beside that slot, a written new song in the first free one. It says so,
  and says when every slot is taken. Then the song is in `KEPT.DBP` alone, one at a time: renamed `PROJn.DBP` on a computer, it loads.
- A crash restarts (`board/CrashGuard.h`) into this song and adds a line to `CRASH.TXT`. A second crash within a minute may be the song's doing: it is
  copied to `CRASH.DBP`, which no keep reaches (renamed `PROJn.DBP` on a computer, it loads), and the demo set starts.

**Five small files belong to the unit, not to a song**, and are written only while nothing plays. No load or UNDO changes them, and a line that does not
read is passed over.

| In `MY FOLLY` | Builds with | What it holds |
|---|---|---|
| `MIDI.TXT` | all | which controller turns which knob (`docs/MIDI.md`) |
| `CABLES.TXT` | all (`app/Wires.h`) | how the MIDI and SYNC sockets are used, a line a setting: its name on screen and the number of its choice from 0 (`RATE IN 1`). A setting without a line is as a new instrument has it |
| `LIGHT.TXT` | `DBOY_DIM` | `SCREEN 1` to `10`, `KEYS 0` or `1` (1: dim) |
| `KNOCK.TXT` | all (`app/Knock.h`) | the last rhythm of three hits or more played on the evening shore: `NEXT`, then a line a hit, up to 16, with ms from the first, lane, how hard (`375 2 100`). The next start shows it once, without a sound, and the file then says `HEARD`. With no such file, `FOLLY/KNOCK.TXT` from the release is knocked, and heard |
| `FINDS.TXT` | all (`app/Finds.h`) | a line for each thing found: its id and the song it was found in (`2 NIGHT BUS`). An id this build does not know is kept. Id 64 says the shore's last picture has been seen |

**Presets** are replaced where they lie. The old bytes go to `MY FOLLY/PRESET.JNL`, are read back, and stay until the new ones have been read back. The
next start keeps whichever of the two is whole.

**Kits** are kept over the one of their name without a rename: the new kit goes whole to `MY FOLLY/KITS/<name>.NEW` and is read back, then over
`<name>.KIT`, and the `.NEW` goes. A power cut leaves one of the two whole. A start reads the `.NEW` when the kit itself does not read, and writes
nothing; the next keep of that name writes the kit first if the `.NEW` is all there is of it.

**The D-cache.** No line of a buffer stays in the cache while the DMA works on it, and a buffer is invalidated after a read too, because the core
fetches ahead (the comments at the head of the driver's functions). A card lost a folder to this once: one dirty line, evicted on top of a FAT sector
the DMA had just delivered and written back by FatFs, made three clusters in use look free.

**FatFs** is R0.16 with patches 1 and 2 and one change of ours, marked in `ff.c`: a folder's new cluster is cleared before the FAT that links it is
written, or a cut between the two leaves a folder running into old data. It reads no FSInfo. Nothing that can format or relabel a card is compiled in.

## What has been shown

`tests/storage` (in `tools/check_all.sh`) runs the real `sd_diskio.c`, `bsp_driver_sd.c`, FatFs and `Card.cpp` on a modelled card, DMA and cache, and an
independent reader of the image judges the result.

- The cache rules: dirty lines evicted during transfers, lines fetched ahead. Each rule is also taken away, and that run has to fail.
- Failed, hung, rejected and late transfers: reported, and nothing is written until the card is started again. After each of 60 refused writes across a
  save, the next save works without a restart.
- A start writes nothing, byte for byte.
- A power cut across each kind of save, with the sector at the cut torn, or the last acknowledged sector lost, and a second cut during the repair: no
  save lost, and the card goes on saving. A naive save goes through the same sweep and has to lose projects, so the sweep is known to see them.
- By hand on an earlier state, 1.2 million cuts with 22 ways of tearing and up to 8 acknowledged sectors lost: no save lost. A tear inside a sector can
  cost a refusal, and the card then needs a disk check on a computer. Tearing a whole sector of a folder or the FAT does lose saves, as said above.
- Every row of the table above (`testStrangeCards` and what follows it): the message, and that not a byte changed on a card that is refused. Damage at
  the end of a 512 GB card is found.
- The check refuses the real damaged card, also with its bad entries made to look valid, and passes a card macOS formatted and filled.

On the board, `soak ROUNDS` in `tools/board_script.py` runs `board/CardSoak` with the sequencer playing. On one 32 GB SanDisk card, FAT32 at 32 KB
clusters, 2,996 files, at 3.75 MHz (2026-10-31): 3,000 rounds, 348 MB, 375 project saves, 187 preset saves and 46 whole-card checks with 0 errors and 0
audio overruns. At 24 MHz, the default since 2026-12-22, 300 rounds (39 MB) gave the same, and the check takes 1.7 s (it was 6 to 8). All with steady power.

## What has not been shown

**Power cuts have not been tested on real hardware or real cards.** The results above are from the model, and a model's torn sector may not be what a
real card does. A rig with switched power was planned and dropped (2026-10-31): the firmware is free, and the disclaimer above covers what remains.

Also open:

- Any card but the ones in use here, and how long the check takes on a big full one: 512 GB has 32 MB of file table to read, some 4 seconds, and then its
  folders four times over (an estimate). The board check is `docs/board_checks/cards-as-strangers-bring-them.md`.
- Whether a slow first save needs a message of its own.
- Whether a power-fail warning (PVD) can be read on this board.
