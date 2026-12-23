# The SD card

What the firmware is built to do with a card, and what has and has not been shown.

**Disclaimer:** Nemesis is free software, given as it is, with no warranty of any kind. You use it at your own risk. Keep a copy of your SD card: a power cut during a save, or a failing card, can lose data, and installing other firmware on your device is your own choice. The makers accept no liability for lost data or for damage to cards or devices.

## The aim

On a healthy card: **a save either completes, or the previous version stays, and the card stays readable on a computer.**

That is what the design aims at and what the tests below check. It is not a guarantee, and it does not mean a card can never be corrupted. The SD specification gives no protection to data being written when the power goes, and a card can simply fail. A sector of a folder or of the FAT holds many files' records, so if a cut destroys a whole sector of those, or the flash page around it, no scheme of files on FAT can save what it held. What the firmware does is make sure it never makes things worse itself.

## The rules

**Starting up writes nothing.** The firmware mounts the card, lists what is on it and reads what it needs. A card that is only ever played from stays as it came, but for the index. The folders it needs are made at the first save. The preset index is rebuilt in memory. It goes to the card with the next save, or by itself: once the check below has passed, nothing plays and no key or knob has moved for 0.8 s (`Card::keepIndex`). So only the first start with new presets on the card reads all their files. It is tried once after each start of the card, says nothing when it fails, and is left out when less than about 580 KB is free, which songs need more. The one exception inside the start: a preset replace that a power cut stopped half way is finished at the next start, after the check below. A card that has never been saved to has an empty library.

**The whole file system is checked before the first write after a start**, and again after a fault or a card put back (`firmware/src/storage/CardCheck.cpp`). FatFs believes the FAT: a cluster marked free is free, whatever a folder says. So a damaged card gets more damaged by healthy firmware. The check reads every FAT entry, every folder and every chain, shares no code with FatFs, and writes nothing. (The second copy of the FAT is not read: it may be behind the first, and nobody plays from it.) The main loop runs it from the first picture on, two reads of the card a pass, also while the song plays; a write that comes before it is done does the rest at once, so a save never waits for more than the check, and usually for none of it.

- Refused: a FAT entry outside the volume, a file running through a free cluster, two files sharing a cluster, a file cut short, a backup boot sector that describes a different volume, a volume bigger than the card, the hard-error flag.
- Also refused, because the check only reads FAT32: FAT12 and FAT16, which is how cards of 2 GB and less can come. They still play, and the start and every save ask for FAT32.
- Allowed, because they are harmless and a power cut can leave them: lost clusters, a chain longer than its file, a second FAT behind the first, the clean-shutdown flag being off.

One thing is cleared rather than refused: old data after a folder's end mark. Readers never see it, but a new file overwrites the mark and it would come to life as entries, so it is zeroed before the first write. Up to 16 clusters of it; more than that is refused.

A refused card keeps playing. Saves fail with the reason on the screen, and it needs a disk check on a computer. **The firmware never repairs or formats anything.**

The map of the clusters is 256 KB, enough for 2 million. A volume with more of them in use is walked once per 2 million, so a card of any size is checked, and 512 GB at 64 KB clusters takes four walks when it is full, one when it is nearly empty. The check also counts the free clusters and hands FatFs the first: FatFs trusts no FSInfo and would look for one from the start of the FAT, a sector at a time.

**What is wrong with the card is said when it is found out:** at the start, when a card is taken out, and when a save fails (`Card::problem`, `Card::news`). Once each, not at every stop.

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

The slider on the side of a card is read by the slot, not by the card, and nothing in the stock pin list says this slot has a switch for it. So a card with the slider at LOCK is written to all the same.

**A file the firmware did not make is not written over.** A slot, or the kept work, whose files are not songs this build can read counts as somebody else's (another firmware's songs, a newer Folly's), and a save there is refused. A file that does not read beside one that does is a damaged save of ours, and the next save replaces it. Takes, exports and new presets only ever get a name that is free. The other names inside `MY FOLLY` (`PRESETS/INDEX.PIX`, `PRESET.JNL`, `CRASH.DBP`, `KEPT.DBP`, `LIGHT.TXT`, `MIDI.TXT`) are the firmware's own and are replaced.

**What a computer leaves for itself is not read:** names that begin with a dot, and hidden and system files. A Mac puts a `._NAME.KIT` beside each `NAME.KIT`. They sort first, and 16 of them used to fill the kit bank.

**A fault stops all writing until the card has been started again** (`sd_diskio.c`, `Card::beginWrite`). A failed or timed-out transfer is aborted so it cannot land late. A write the card turned down, which only shows in the status after it, counts as failed. FatFs is told the card is write-protected, and it is mounted again so it holds nothing it cannot write. Reading goes on. The next save, or the next keep of the work, starts the card again as at power-on: the card itself, the volume, and the whole-file-system check before anything is written. So one fault costs one save, and trying again takes as long as the check does. A card that gives a fault three starts in a row, with nothing written whole in between, is left alone, and the screen says to check it on a computer.

**A card can be taken out and put back.** The detect switch is believed once it has said the same for 50 ms, so a knock does nothing. A card put in, the same one or another, is started again within a second or two: saves, songs and presets work, and samples are read by their names. New samples on it are listed at the next power-on.

**Every save is read back from the card before it counts.**

**What a release brings is all in `/FOLLY`, and nothing of the player's is ever written there** (`shipped()` in `Card.cpp`, `tools/make_sd_content.py`). So an update replaces that folder whole, and dragging it over is safe. The player's: `/MY FOLLY` (songs, sounds, settings, kits), `/Sample`, `/PHRASES`. A card from before 2026-12-22 has the release's files among those. With a `/FOLLY` beside them the old ones are passed over: a preset with the number of one in `/FOLLY`, `PHRASES/FACTORY`, and a kit or a sample of the same name. A library sound the board itself wrote is the player's and wins (older builds could save over one; the board's files all carry one date, `byTheBoard`). Without a `/FOLLY` they are used as before.

**`/MY FOLLY` was `/CATHODE`** until 2026-12-23. The first start with a card that has the old folder checks the whole card, then renames it, once (`Card::settleHome`): with the preset journal, the only write a start makes. A power cut inside the rename leaves two names on one folder, and the next start takes the old one away. A card that will not take the name goes on under the old one, and the next start tries again. With both folders on it (an older build was on the card since, or a backup was copied on), the songs in `/CATHODE` move to their own row or the first free one; its kept work, sounds and kits stay there. `testOldFolder` cuts the power at every write of it.

**Projects** are two files taken in turn, `PROJn.DBP` and `PROJn.BAK`. A save first reads the newest file all the way through, then overwrites the older one (or the newest, if it turns out damaged), and a mark at the end of the file counts the saves. The newest whole file is the project, so it may be either name, and a load says so if it had to fall back on the older one. UNDO never touches a saved song. No song is ever renamed: FatFs's rename is two directory writes, and a power cut between them leaves two names on one chain, which is exactly what the check refuses.

**What is written is the song without its performers.** A card on the table and a held TEMP write into the song in memory, so a save and the work file are written from a copy on which both have gone home (`app/Performers.h`): what plays does not move and the card stays down. A load and a new song do the same in memory first, clear the table, and drop what still waited for a bar line; UNDO of the load brings the song back as it was, with its cards on it. `ctest -R performers` holds every table card and random sets to it.

**The work in memory** is kept too, in `WORK.DBP` and `WORK.BAK`, written and checked exactly as a project's two files are, with the row of PROJECTS it came from and whether it was edited. It is written when nothing plays and no key or knob has moved for 0.8 s, and only if something changed; never while TEMP is held, never to a slot. While it plays (`DBOY_KEEP_PLAYING`, on by default) a changed song is copied into memory every 20 s at most, in the first 0.8 s without a hand on it, and written in 4 KB pieces, one a pass of the main loop. So a power cut costs what changed since then: about the last 20 s, more if the hands never rested or TEMP was held, and nothing after a STOP. The next start loads it. SHIFT held at power-on starts the demo set instead and leaves the files alone. Two keeps would write over them, so the device remembers which kept work it loaded or wrote last. The first keep over any other one (the card came in after the start, SHIFT was held, another card) first copies that song into the first free slot and says so, unless a slot holds it already (`keepEarlierWork`). With every slot taken it goes to `KEPT.DBP`. If neither file holds up, the demo set loads and the screen says so. The whole-card check runs at start-up, writing nothing, so that the first keep does not stall a set. With `DBOY_CRASH_GUARD`, a crash restarts into this song and adds a line to `CRASH.TXT`. A second crash within a minute of that start may be the song's doing: it is copied to `CRASH.DBP`, where no keep reaches it (put on a computer as a `PROJn.DBP`, it loads), and the demo set starts.

**The instrument's own brightness** (`DBOY_DIM` builds) is `MY FOLLY/LIGHT.TXT`: two lines, `SCREEN 1`-`10` and `KEYS 0` or `1` (1: dim). It belongs to the unit, not to a song. Written when nothing plays; a line that does not read changes nothing.

**The knock somebody left** (`DBOY_KNOCK` builds, `app/Knock.h`) is `MY FOLLY/KNOCK.TXT`: `NEXT`, then a line a hit, up to 16: ms from the first, lane, how hard (`375 2 100`). It is the last rhythm of three hits or more that was played on the evening shore, written once stopped when the page is left. The next start opens on the shore and shows it, once, without a sound; the first key ends that, and the file then says `HEARD`. With no such file (a new card) `FOLLY/KNOCK.TXT`, when the release has one, is knocked the same way, and heard. A file with a line that does not read is passed over in silence.

**What the player has found** (`DBOY_FINDS` builds, `app/Finds.h`) is `MY FOLLY/FINDS.TXT`: a line for each thing, its id and the name of the song it was found in (`2 NIGHT BUS`). It belongs to the unit, not to a song: no load or UNDO changes it. Written once stopped, when there is something new. An id this build does not know is kept and written back; a line that is not one is left out. Id 64 is not a find: it says the shore's last picture has been seen (builds with `DBOY_KNOCK` too).

Deleting a project removes both files, the older one first: a power cut between the two leaves the project as it was, and never the save before it in its place. There is no copy on the card, because keeping one would mean a rename. The undo is a copy in memory, made from what a load would give, so a sample no longer on the card stays lost: the message says so at the delete. It is gone with the power, or once another song is saved to that slot, and only the last deleted song is kept. A project that cannot be read takes one press more and has no undo.

**Presets** are replaced where they lie. The old bytes go to `MY FOLLY/PRESET.JNL`, are read back, and stay until the new ones have been read back. The next start keeps whichever of the two is whole.

**Kits** are kept over the one of their name without a rename: the new kit goes whole to `MY FOLLY/KITS/<name>.NEW` and is read back, then over `<name>.KIT`, and the `.NEW` goes. A power cut leaves one of the two whole. A start reads the `.NEW` when the kit itself does not read, and writes nothing; the next keep of that name writes the kit first if the `.NEW` is all there is of it.

**The D-cache.** No line of a buffer stays in the cache while the DMA works on it, and a buffer is invalidated after a read too, because the core fetches ahead. See the comment at the head of the driver's functions. This is the rule a card lost a folder to: one dirty line of the scratch buffer, evicted on top of a FAT sector the DMA had just delivered, written back by FatFs. Three clusters in use looked free, and a recording then landed on the folder.

**FatFs** is R0.16 with patches 1 and 2 and one change of ours, marked in `ff.c`: a folder's new cluster is cleared before the FAT that links it is written. Upstream does it the other way round, and a cut between the two leaves a folder running into old data. It reads no FSInfo: the free space comes from the FAT. Nothing that can format or relabel a card is compiled in.

## What has been shown

`tests/storage` (in `tools/check_all.sh`) runs the real `sd_diskio.c`, `bsp_driver_sd.c`, FatFs and `Card.cpp` on a modelled card, DMA and cache, and an independent reader of the image judges the result.

- The cache rules: dirty lines evicted during transfers, lines fetched ahead. Each rule is also taken away, and that run has to fail. The old driver, run by hand on the same workload, fails every time.
- Failed, hung, rejected and late transfers: reported, and nothing is written until the card is started again. After each of 60 refused writes across a save, the next save works without a restart.
- A start writes nothing, byte for byte.
- A power cut across each kind of save, with the sector at the cut torn at a random word (once more inside a word, where a refusal is allowed), or the last acknowledged sector lost, and a second cut during the repair: no save lost, and the card goes on saving. A naive save goes through the same sweep and has to lose projects, so the sweep is known to see them.
- A wider attack on an earlier state of this code, 1.2 million cuts with every sector, 22 ways of tearing and second cuts: with the sector at the cut landing or not, and up to 8 acknowledged sectors lost, nothing was lost. It found the folder fault above. A tear inside a sector can cost a refusal: the card then needs a computer's disk check, though no save was lost. Tearing a whole sector or flash page of a folder or the FAT does lose saves, as the promise above says.
- Every row of the table above (`testStrangeCards` and what follows it): the message, and that not a byte changed on a card that is refused. The big cards are whole ones in address space, formatted as a computer would, empty and with only their last 400 clusters free, and damage in those is found.
- The check refuses the real damaged card, passes a card macOS formatted and filled, and still refuses the damaged card with its bad entries made to look valid.

## What has been shown on the board

`soak ROUNDS` in `tools/board_script.py` runs `board/CardSoak` through the debug mailbox, with the sequencer playing so the cache stays under load. On one new 32 GB SanDisk card, FAT32 at 32 KB clusters, holding 2,996 files, on 2026-10-31:

| Rounds | File writes | File reads | Project saves | Preset saves | Full card checks | Data | Errors | Audio overruns | Worst block |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 300 | 300 | 514 | 37 | 18 | 4 | 39 MB | 0 | 0 | 42.7% |
| 3,000 | 3,000 | 5,468 | 375 | 187 | 46 | 348 MB | 0 | 0 | 46.5% |

The check took 6 to 8 s on that card, at 3.75 MHz. At 24 MHz with flow control, the default since 2026-12-22, in pieces and without the second FAT, it takes 1.7 s (K10, the development card), and 300 rounds (39 MB) gave 0 errors and 0 overruns (`docs/BOARD_TESTING.md` log, K7R). The 3,000-round soak has not been repeated at 24 MHz. All of it with steady power.

## What has not been shown

The power-cut results above are from the model. **Power cuts have not been tested on real hardware or real cards.** A rig with switched power across several card models was planned and dropped (2026-10-31): the firmware is free, and the disclaimer above covers what remains. So nobody knows how often a real card loses a folder or FAT sector in a cut, and a model's torn sector may not be what a real card does.

Also open:

- Any card but the ones in use here. How long the check takes on a big full one: 512 GB has 32 MB of file table to read, some 4 seconds, and then its folders four times over (an estimate). `docs/BOARD_TESTING.md`, "Cards as strangers bring them".
- How long the check takes on a full or slower card, and whether a slow first save needs a message of its own.
- Whether a power-fail warning (PVD) can be read on this board.

