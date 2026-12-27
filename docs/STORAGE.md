# The SD card

**Disclaimer:** Folly is free software, given as it is, with no warranty of any kind. You use it at your own risk. Keep a copy of your SD card: a power cut during a save, or a failing card, can lose data, and installing other firmware on your device is your own choice. The makers accept no liability for lost data or for damage to cards or devices.

## The aim

On a healthy card: **a save either completes, or the previous version stays, and the card stays readable on a computer.**

This is an aim, not a guarantee. The SD specification does not protect data being written when the power goes, and a sector of a folder or of the FAT holds many files' records: a cut that destroys a whole one can lose saves.

## The rules

**A normal start writes nothing.** Folders are made at the first save. The exceptions: a preset replace that a power cut stopped is finished and an old `/CATHODE` folder is renamed `/MY FOLLY` (both after the card check),
a crash is written down, and the test files `NEMRUN.TXT` and `NEMSOAK.TXT` ask for writes.

**The preset index** is rebuilt in memory. It goes to the card with the next save, or by itself once the check has passed, nothing plays and no key or knob has moved for 0.8 s (`Card::keepIndex`):
one try after each start of the card, silent when it fails, and not when less than about 580 KB is free, which songs need more.

**The whole file system is checked before the first write after a start**, and again after a fault or a card put back (`firmware/src/storage/CardCheck.cpp`). FatFs believes the FAT, so healthy firmware makes a damaged card worse.
The check reads every FAT entry, folder and chain, shares no code with FatFs, and writes nothing. The main loop runs it two reads a pass; a write that comes sooner does the rest at once.

- Refused: a FAT entry outside the volume, a file running through a free cluster, two files sharing a cluster, a file cut short, a backup boot sector that describes a different volume, a volume bigger than the card,
  the hard-error flag. Also FAT12 and FAT16 (cards of 2 GB and less), which the check does not read.
- Allowed, because a power cut can leave them and they do no harm: lost clusters, a chain longer than its file, a second FAT behind the first (it is not read), the clean-shutdown flag being off.
- Cleared: old data after a folder's end mark, up to 16 clusters of it (more is refused). A new file overwrites the mark, and the old data would come to life as entries.

A refused card keeps playing, and saves fail with the reason on the screen. **The firmware never repairs or formats anything.**

The check's map is 256 KB, enough for 2 million clusters. A volume with more in use is walked once per 2 million: 512 GB at 64 KB clusters takes four walks when full.

What is wrong with the card is said once, when it is found out (`Card::problem`, `Card::news`):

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

The slider on a card's side is read by the slot, not by the card, and the stock pin list has no switch for it. A card with the slider at LOCK is written to all the same.

**A file the firmware did not make is not written over.** A slot, or the kept work, whose files are not songs this build can read counts as somebody else's, and a save there is refused. A file that does not read beside one that does
is a damaged save of ours, and the next save replaces it. Takes, exports and new presets only get a free name. The other names inside `MY FOLLY` (`PRESETS/INDEX.PIX`, `PRESET.JNL`, `CRASH.DBP`, `KEPT.DBP`, the `.TXT` files below) are the firmware's.

**What a computer leaves for itself is not read:** names that begin with a dot, and hidden and system files. A Mac puts a `._NAME.KIT` beside each `NAME.KIT`, and they sort first.

**A fault stops all writing until the card has been started again** (`sd_diskio.c`, `Card::beginWrite`). A failed or timed-out transfer is aborted so it cannot land late; a write the card turned down, which only shows in the status after it,
counts as failed. The volume is mounted again write-protected, and reading goes on. The next save starts the card as at power-on, whole check included. After a fault three starts in a row, with nothing written whole in between, the card is left alone.

**Every save is read back from the card before it counts.** The card's detect switch is believed once it has said the same for 50 ms.

**A release is all in `/FOLLY`, and nothing of the player's is ever written there** (`shipped()` in `Card.cpp`, `tools/make_sd_content.py`), so an update replaces that folder whole. The player's: `/MY FOLLY` (songs, sounds, settings, kits),
`/Sample`, `/PHRASES`.
A library sound the board itself wrote is the player's and wins (`byTheBoard`: the board's files all carry one date).

**Projects** are two files taken in turn, `PROJn.DBP` and `PROJn.BAK`. A save reads the newest all the way through, then overwrites the older one (or the newest, if it is damaged); a mark at the end of the file counts the saves.
The newest whole file is the project, and a load says so if it fell back on the older one. No song is ever renamed: FatFs's rename is two directory writes, and a power cut between them leaves two names on one chain, which the check refuses.

**When a stored value changes its meaning:**

- Until the first release an old file is refused, not misread: a change to what a sound's values mean moves `kSoundsNow` (`ProjectFile.cpp`), which refuses songs and kits; one to a song's steps or Grounds moves `kStepsNow`. The song in memory stays,
  PROJECTS says SLOT UNREADABLE, and the next save there replaces the file. From the release on it converts. A preset has no such mark.
- A value a file doesn't have loads at the value that leaves the sound as it was, never at 0: a sound's and COLOUR's values carry their count, and a lane effect's record says `kNoValue` where its effect has no knob.
- An older build does not know a newer song's meaning, and what it saves is lost for good. Never go back to an older build with songs a newer one saved.

**Deleting a project** removes both files, the older one first, so a power cut between the two never brings back the save before. The undo is a copy in memory of the last song deleted.

**A song of a slot keeps its changes on its own tape.** A load over a song that came from a slot and has changes no save holds writes it to `LEFTn.DBP` and `LEFTn.BAK`, taken in turn, never over `PROJn`'s two (`Card::beginLeft`).
Until it is on the card the kept work is still that song, so no moment has neither. It names the save it was made from: once the slot holds another save it is ignored. A delete takes both.

- Changes made to the saved song do not go over the changes the tape already has: with notes written they take a free slot, without them they are not saved.
- A tape of the firmware's own (a Starter, the DEMO, NEW SONG) that the player wrote notes into takes the first free slot. What counts as written is one function (`app/NotesMark.h`). Any other such tape is only in UNDO, until the power goes, as is any song with every slot taken.

**What is written is the song without its performers** (`app/Performers.h`): a card on the table and a held TEMP write into the song in memory, so a save is made from a copy on which both have gone home. `ctest -R performers` holds every table card to it.

**The work in memory is kept too**, in `WORK.DBP` and `WORK.BAK`, written and checked as a project's two files are. Never while TEMP is held or a recording runs, and never to a slot.

- Stopped: written when something changed and nothing has moved for 0.8 s, on the panel or over MIDI. A controller that never rests puts that off for 4 s at most.
- Playing: a changed song is copied in memory every 20 s at most, in the first 0.8 s without a hand on it, and written 4 KB a pass of the main loop. So a power cut costs about the last 20 s, more if the hands never rested.
- The next start loads it. SHIFT held at power-on starts the demo set instead and leaves the files alone.
- The first keep over a kept work the device did not load or write itself (another card, a start with SHIFT) first saves that song as a load would have (`keepEarlierWork`), or, with every slot taken, to `KEPT.DBP`.
- A crash restarts (`board/CrashGuard.h`) into this song and adds a line to `CRASH.TXT`. A second crash within a minute may be the song's doing: it is copied to `CRASH.DBP` and the demo set starts.
- `KEPT.DBP` and `CRASH.DBP` load once renamed `PROJn.DBP` on a computer.

**Five small files belong to the unit, not to a song**, and are written only while nothing plays. No load or UNDO changes them, and a line that does not read is passed over.

| In `MY FOLLY` | Builds with | What it holds |
|---|---|---|
| `MIDI.TXT` | all | which controller turns which knob (`docs/MIDI.md`) |
| `CABLES.TXT` | all (`app/Wires.h`) | how the MIDI and SYNC sockets are used, a line a setting: its name on screen and the number of its choice from 0 (`RATE IN 1`). A setting without a line is as a new instrument has it |
| `LIGHT.TXT` | `DBOY_DIM` | `SCREEN 1` to `10`, `KEYS 0` or `1` (1: dim) |
| `KNOCK.TXT` | all (`app/Knock.h`) | the last rhythm of three hits or more played on the evening shore: `NEXT`, then a line a hit, up to 16, with ms from the first, lane, how hard (`375 2 100`). The next start shows it once, and the file then says `HEARD`. With no such file, the release's `FOLLY/KNOCK.TXT` is knocked |
| `FINDS.TXT` | all (`app/Finds.h`) | a line for each thing found: its id and the song it was found in (`2 NIGHT BUS`). An id this build does not know is kept. Id 64 says the shore's last picture has been seen |

**Presets** are replaced where they lie. The old bytes go to `MY FOLLY/PRESET.JNL`, are read back, and stay until the new ones have been read back. The next start keeps whichever of the two is whole.

**Kits** are replaced without a rename: the new kit goes whole to `MY FOLLY/KITS/<name>.NEW` and is read back, then over `<name>.KIT`, and the `.NEW` goes. A start reads the `.NEW` when the kit itself does not read, and writes
nothing; the next keep of that name writes the kit first if the `.NEW` is all there is of it.

**The D-cache.** No line of a buffer stays in the cache while the DMA works on it, and a buffer is invalidated after a read too, because the core fetches ahead. One dirty line, evicted on top of
a FAT sector the DMA had just delivered and written back by FatFs, once made three clusters in use look free and cost a card a folder.

**FatFs** is R0.16 with patches 1 and 2 and one change of ours, marked in `ff.c`: a folder's new cluster is cleared before the FAT that links it is written, or a cut between the two leaves a folder running into old data.
It reads no FSInfo. Nothing that can format or relabel a card is compiled in.

## What has been shown

`tests/storage` (in `tools/check_all.sh`) runs the real `sd_diskio.c`, `bsp_driver_sd.c`, FatFs and `Card.cpp` on a modelled card, DMA and cache, and an independent reader of the image judges the result.

- The cache rules. Each is also taken away, and that run has to fail.
- Failed, hung, rejected and late transfers: reported, and nothing is written until the card is started again. A start writes nothing, byte for byte.
- A power cut across each kind of save, with the sector at the cut torn, or the last acknowledged sector lost, and a second cut during the repair: no save lost, and the card goes on saving.
- Once, by hand, 1.2 million cuts with 22 ways of tearing and up to 8 acknowledged sectors lost: no save lost. A tear inside a sector can cost a refusal, and the card then needs a disk check on a computer.
- Every row of the table above (`testStrangeCards` and what follows it): the message, and that not a byte changed on a card that is refused.
- The check refuses a real damaged card and passes one macOS formatted and filled.

On the board, `soak ROUNDS` in `tools/board_script.py` runs `board/CardSoak` with the sequencer playing. On one 32 GB SanDisk card, FAT32 at 32 KB clusters, 2,996 files, at 3.75 MHz: 3,000 rounds, 348 MB, 375 project saves, 187 preset saves
and 46 whole-card checks with 0 errors and 0 audio overruns. At 24 MHz, the default, 300 rounds (39 MB) gave the same, and the check takes 1.7 s (it was 6 to 8). All with steady power.

## What has not been shown

**Power cuts have not been tested on real hardware or real cards.** A model's torn sector may not be what a real card does.

Also open:

- Other cards than the ones in use here, and the time of the check on a big full one: 512 GB has 32 MB of file table to read, some 4 seconds, and then its folders four times over (an estimate). The check: `docs/board_checks/cards-as-strangers-bring-them.md`.
- Whether a power-fail warning (PVD) can be read on this board.
