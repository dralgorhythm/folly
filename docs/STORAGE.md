# The SD card

**Disclaimer:** Folly is free software, given as it is, with no warranty of any kind. You use it at your own risk. Keep a copy of your SD card: a power cut during a save, or a failing card, can lose data, and installing other firmware on your device is your own choice. The makers accept no liability for lost data or for damage to cards or devices.

## The aim

On a healthy card: **a save either completes, or the previous version stays, and the card stays readable on a computer.**

This is an aim, not a guarantee. The SD specification does not protect data being written when the power goes, and a sector of a folder or of the FAT holds
many files' records: a cut that destroys a whole one can lose saves.

## Before anything is written

**A normal start writes nothing.** Folders are made at the first save. The exceptions: a preset replace that a power cut stopped is finished and an old
`/CATHODE` folder is renamed `/MY FOLLY` (both after the card check), a crash is written down, and the test files `NEMRUN.TXT` and `NEMSOAK.TXT` ask for
writes.

**The whole file system is checked before the first write after a start**, and again after a fault or a card put back (`firmware/src/storage/CardCheck.cpp`):
FatFs believes the FAT, so healthy firmware makes a damaged card worse. The check shares no code with FatFs and writes nothing. The main loop runs it two
reads a pass. A song's SAVE pressed before it is done waits, says so, and saves what plays when the check is over; while nothing plays the check then gets
12 ms a pass. Whatever takes the song or its slot away first (a load, PASTE, a delete, UNDO) saves at once. Any other write does the rest of the check at once.

- Refused: whatever makes allocation dangerous (`CardFault` in `CardCheck.h` lists it), and FAT12 and FAT16, which the check does not read.
- Allowed, because a power cut can leave them and they do no harm: lost clusters, a chain longer than its file, a second FAT behind the first (it is not
  read), the clean-shutdown flag being off.
- Cleared: old data after a folder's end mark, up to 16 clusters of it (more is refused). A new file overwrites the mark, and the old data would come to life
  as entries.

A refused card keeps playing, and saves fail with the reason on the screen. **The firmware never repairs or formats anything**, and nothing that can is
compiled in.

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
| More than 65,536 folders | Plays what reads, writes nothing | TOO MANY FILES |
| Slow | Waits up to a second for each transfer; the specification allows a card half that | |

The slot has no known switch for the slider on a card's side: a card with the slider at LOCK is written to all the same.

## Every write

- **Every save is read back from the card before it counts.**
- **A fault stops all writing until the card has been started again** (`sd_diskio.c`, `Card::beginWrite`). A failed or timed-out transfer is aborted so it
  cannot land late; a write the card turned down, which only shows in the status after it, counts as failed. Reading goes on. The next save starts the card as
  at power-on, whole check included. After three such starts in a row with nothing written whole in between, the card is left alone.
- **A song that still has the firmware's name** (DEMO, NEW SONG, a Starter's) gets one of two words with its first tape (`app/SongNames.h`). It follows from the song and the
  names on the card, so a song whose tape was written just before a power cut finds that tape again (`SongLoads::foundAgain`).
- **A slot holds two saves**, the newest and the one before; the next save goes over the older. PROJECTS' VERSION opens the older one, as a change over the newest, which
  the next save then leaves as the save before. A save that would write what the newest already holds writes nothing.
- **No file of the player's is replaced by a rename.** FatFs's rename is two directory writes, and a power cut between them leaves two names on one chain, which the check
  refuses.
- **A file the firmware did not make is not written over.** A slot, or the kept work, whose files are not songs this build can read counts as somebody else's,
  and a save there is refused. A file that does not read beside one that does is a damaged save of ours, and the next save replaces it. Takes, exports and new
  presets only get a free name. The other names inside `MY FOLLY` (`PRESETS/INDEX.PIX`, `PRESET.JNL`, `CRASH.DBP`, `KEPT.DBP`, the `.TXT` files below) are the
  firmware's.
- **A file of the player's is deleted only by the player**, in FILES on SOUNDS, one WAV at a time (`Card::dropFile`), and never before the card's check. Moving one deletes the old file only once the copy has read back the same (`Card::copySome`).
- **What a computer leaves for itself is not read:** names that begin with a dot, and hidden and system files. A Mac puts a `._NAME.KIT` beside each
  `NAME.KIT`, and they sort first.
- **A release is all in `/FOLLY`, and nothing of the player's is ever written there** (`shipped()` in `Card.cpp`, `tools/make_sd_content.py`), so an update
  replaces that folder whole. The player's: `/MY FOLLY` (songs, sounds, settings, kits), `/Sample`, `/PHRASES`. A library sound the board itself wrote is the
  player's and wins (`byTheBoard`: the board's files all carry one date).
- **No line of a buffer stays in the D-cache while the DMA works on it**, and a buffer is invalidated after a read too, because the core fetches ahead. A
  dirty line evicted on top of a FAT sector the DMA has just delivered, and written back by FatFs, makes clusters in use look free.
- The card's detect switch is believed once it has said the same for 50 ms.
- **FatFs** is R0.16 with patches 1 and 2 and one change of ours, marked in `ff.c`: a folder's new cluster is cleared before the FAT that links it is written,
  or a cut between the two leaves a folder running into old data. It reads no FSInfo.

## Songs

**A project** is two files taken in turn, `PROJn.DBP` and `PROJn.BAK`. A save reads the newest all the way through, then overwrites the older one (or the
newest, if it is damaged); a mark at the end of the file counts the saves. The newest whole file is the project, and a load says so if it fell back on the
older one.

**Deleting** removes both files, the older one first, so a power cut between the two never brings back the save before. The undo is only in memory.

**What is written is the song without its performers** (`app/Performers.h`): a card on the table and a held TEMP write into the song in memory, so a save is
made from a copy on which both have gone home. `ctest -R performers` holds every table card to it.

**When a stored value changes its meaning:**

- **A file that 1.0 or a later release saved always opens, and plays what it played.** A change of meaning converts it at load. A change to what a sound's values
  mean moves `kSoundsNow` (`ProjectFile.cpp`), for songs and kits; one to a song's steps or Grounds moves `kStepsNow`. A preset has no such mark.
- A file from before 1.0 that would play otherwise is refused, not misread. The song in memory stays, PROJECTS says SLOT UNREADABLE, and the next save there
  replaces the file.
- A value a file doesn't have loads at the value that leaves the sound as it was, never at 0: a sound's and COLOUR's values carry their count, and a lane
  effect's record says `kNoValue` where its effect has no knob.
- An older build does not know a newer song's meaning, and what it saves is lost for good. Never go back to an older build with songs a newer one saved.

**A song of a slot keeps its changes on its own tape.** A load over a song that came from a slot and has changes no save holds writes it to `LEFTn.DBP` and
`LEFTn.BAK`, taken in turn, never over `PROJn`'s two (`Card::beginLeft`). Until it is on the card the kept work is still that song, so no moment has neither.
It names the save it was made from: once the slot holds another save it is ignored. A delete takes both.

- Changes made to the saved song do not go over the changes the tape already has: with notes written they take a free slot, without them they are not saved.
- A tape of the firmware's own (a Starter, the DEMO, NEW SONG) that the player wrote notes into takes the first free slot. What counts as written is one
  function (`app/NotesMark.h`). Any other such tape is only in UNDO, until the power goes, as is any song with every slot taken.

**A sample a song names and the card lacks** stays in the song: its lane is silent and says so, a save names it again, and it plays once the file is back.
PROJECTS counts them on the tape before a load, and shows the lanes that play in the song, its key and its Worlds. All of it is read from the song's own file (`songTells`, `ProjectFile.cpp`), once the row has rested: a save holds no summary, so any older song tells the same.

**The work in memory is kept too**, in `WORK.DBP` and `WORK.BAK`, written and checked as a project's two files are. Never while TEMP is held or a recording
runs, and never to a slot.

- Stopped: written when something changed and nothing has moved for 0.8 s, on the panel or over MIDI. A controller that never rests puts that off for 4 s at
  most.
- Playing: a changed song is copied in memory every 20 s at most, in the first 0.8 s without a hand on it, and written 4 KB a pass of the main loop. So a
  power cut costs about the last 20 s, more if the hands never rested.
- The next start loads it. SHIFT held at power-on starts the demo set instead and leaves the files alone.
- The first keep over a kept work the device did not load or write itself (another card, a start with SHIFT) first saves that song as a load would have
  (`keepEarlierWork`), or, with every slot taken, to `KEPT.DBP`.
- A crash restarts (`board/CrashGuard.h`) into this song and adds a line to `CRASH.TXT`. A second crash within a minute may be the song's doing: it is copied
  to `CRASH.DBP` and the demo set starts.
- `KEPT.DBP` and `CRASH.DBP` load once renamed `PROJn.DBP` on a computer.

## Settings, presets and kits

**Five small files belong to the unit, not to a song**, and are written only while nothing plays. No load or UNDO of a song changes them, and a line that does
not read is passed over.

| In `MY FOLLY` | Builds with | What it holds |
|---|---|---|
| `MIDI.TXT` | all | which controller turns which knob (`docs/MIDI.md`) |
| `CABLES.TXT` | all (`app/Wires.h`) | how the MIDI and SYNC sockets are used, a line a setting: its name on screen and the number of its choice from 0 (`RATE IN 1`). A setting without a line is as a new instrument has it |
| `LIGHT.TXT` | all (`board/Dimmer.h`) | `SCREEN 1` to `10`, `KEYS 0` or `1` (1: dim), `PHONES 0` to `46` (dB up from -40; no line: 0 dB) |
| `KNOCK.TXT` | all (`app/Knock.h`) | `HEARD`, written once the release's `FOLLY/KNOCK.TXT` (`content/KNOCK.TXT`, a rhythm: `NEXT`, then a line a hit: ms from the first, lane, how hard, `375 2 100`) has been knocked. With no such file, a start knocks it on the evening shore |
| `FINDS.TXT` | all (`app/Finds.h`) | a line for each thing found: its id and the song it was found in (`2 NIGHT BUS`). An id this build does not know is kept. Id 64 says the shore's last picture has been seen |

**Presets** are replaced where they lie. The old bytes go to `MY FOLLY/PRESET.JNL`, are read back, and stay until the new ones have been read back. The next
start keeps whichever of the two is whole.

**The preset index** is rebuilt in memory. It goes to the card with the next save, or by itself once the check has passed, nothing plays and no key or knob
has moved for 0.8 s (`Card::keepIndex`): one try after each start of the card, silent when it fails, and not when less than about 580 KB is free, which songs
need more.

**Kits**: the new kit goes whole to `MY FOLLY/KITS/<name>.NEW` and is read back, then over `<name>.KIT`, and the `.NEW` goes. A start reads the `.NEW` when
the kit itself does not read, and writes nothing; the next keep of that name writes the kit first if the `.NEW` is all there is of it.

## What has been shown

`tests/storage` (in `tools/check_all.sh`) runs the real driver, FatFs and `Card.cpp` on a modelled card, DMA and cache, and an independent reader judges the
image: the cache rules, faulty transfers, a start that writes nothing, a power cut across each kind of save and a second one during the repair, and every row
of the table of cards above.

- By hand, 1.2 million cuts with 22 ways of tearing and up to 8 acknowledged sectors lost: no save lost. A tear inside a sector can cost a refusal, and the
  card then needs a disk check on a computer.
- On the board, with steady power, `soak ROUNDS` in `tools/board_script.py` with the sequencer playing, on one 32 GB SanDisk card with 2,996 files: 3,000
  rounds at 3.75 MHz and 300 at 24 MHz, the default, with 0 errors and 0 audio overruns. The check takes 1.7 s at 24 MHz.

## What has not been shown

- **Power cuts have not been tested on real hardware or real cards.** A model's torn sector may not be what a real card does.
- Other cards than the ones in use here, and the time of the check on a big full one: an estimated 4 seconds for the 32 MB of file table on 512 GB, and then
  its folders four times over (`docs/board_checks/cards-as-strangers-bring-them.md`).
- Whether a power-fail warning (PVD) can be read on this board.
