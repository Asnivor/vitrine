# Media queues and archives

**Status:** implemented, 2026-10-13. Requested by the user: a game that swaps tapes or disks during play
needs every one of them available at once, or a movie of it cannot be reproduced.

## The problem

Each MediaBay slot held one medium. A multi-load tape on two cassettes, or a game on four disk
sides, meant the user ejecting and inserting files mid-game. Each swap was logged in the movie by
SHA-1, but nothing guaranteed the other media were at hand when the movie or a savestate was played
back. The ZX core's own "Insert Next/Previous Tape/Disk" controls did nothing.

BizHawk loads all of a game's media up front (an archive or an XML bundle) into a list per media
type. Its Next/Previous controls move through that list, and a movie records them like any other
input.

## The design

**One queue per slot.** A slot holds an ordered list of media, and at most one of them is inserted.
- *Add* appends a medium. If nothing is inserted, the added medium goes in.
- *Select* inserts an entry, or ejects (the entry stays in the queue).
- *Remove* drops an entry, ejecting it if it is in.
- The machine's own controls ("Insert Next Tape", ...) select the neighbouring entry. They are
  input, so movies record them and nothing else is needed.

**Writes stay with their disk.** Each disk entry keeps its own written tracks, so swapping to side B
and back finds side A as the machine left it. A savestate holds the written tracks of every disk in
the queue.

**Savestates check the whole queue.** The state records each slot's queue (by hash) and which entry
is in. It loads into a session whose queue starts with the same media. If the session's queue is
longer (the state is from before a medium was added, as when rewinding past it), the later entries
are dropped, as the timeline moves back: a recording movie drops its later events in the same way,
and a playing movie adds them again when it reaches their frame. A state that needs media the
queue lacks is refused, saying which.

**Movies log queue changes.** `Media.txt` gains `add`, `select` and `remove` events. The old
`insert` (add, then select it) and `eject` keep their meaning, so existing movies still play.
Recording from here writes the current queues at frame 0.

**Double-sided images.** On a machine with single-sided drives (the +3), a double-sided image adds
two entries, "(side A)" and "(side B)", as BizHawk does.

**Snapshots** have no queue: a snapshot is applied the moment it is added.

## Archives

A medium can be a file inside a zip, as in BizHawk, or in a 7z, RAR, LHA or tar archive, or packed alone by gzip, bzip2 or xz
(`common/archive_reader.h`: miniz for zips, libarchive for the others). A slot that takes an archive's own extension gets
it whole: the Amiga's hard disk slot makes a disk from a WHDLoad pack's `.lha`. The host reads the archive and offers its
entries to the slot:
- Entries whose extensions the slot accepts are added in name order, so a zip of "Disk 1 Side A",
  "Disk 1 Side B"... fills the queue in sequence.
- Texts (`.txt`) are left out when there is anything else for the slot: a readme beside a game is no program.
- A group of files that only makes sense together is offered to the core first
  (`MediaBay::merge_files`). The ZX core packs KryoFlux and HxC per-track stream files into one
  disk this way.
- An archive that holds nothing for the slot but other archives (and texts and pictures) is looked into one level
  deeper. The files are then named `inner.zip/file`.
- A recording in AIFF or FLAC counts as an archive with one WAV in it (`common/recording_file.h`), so every tape slot that
  takes a WAV takes them as well. A slot with `flac` among its own extensions gets the file itself.
- The extra files that a Macintosh puts into its zips (`__MACOSX`, `._name`) are left out.
- An archive with a password is refused. RAR archives in several volumes aren't joined.
- A medium from an archive is named `archive.zip|entry`, BizHawk's notation. Movies use the same
  notation as their path hint, so playback can find the entry again.

## Where it lives

| Layer | What |
|---|---|
| `emu::MediaBay` | `add`, `select`, `remove`, `queue`, `current`, `merge_files` |
| `cores/zxspectrum` | queues for the tape and disk slots, per-entry disks, the Next/Previous controls, state v2 |
| `host::Session` | the queue mirror (image, SHA-1, path per entry); the movie events |
| `host` `media_files` | reading plain files and zip entries; `archive.zip|entry` paths |
| `frontend` media screen | each slot's queue: insert, eject, remove, add more |
| automation | `media.add`, `media.select`, `media.remove`, `media.queue`; `media.insert` and `media.eject` as before |

## Media sets

Several tapes or disks chosen at once (the file picker takes Ctrl/Shift-clicks for a slot with a
queue; files dropped together count too) go in as a set: `host::load_media_set`.
- **Their own order.** The media are sorted by name as a person reads it (numbers as numbers, case
  aside: "Disk 2" before "Disk 10", "Side A" before "Side B"), then by path, never in the order a
  picker or a drop gave them. The same files always make the same queue.
- **No duplicates.** A medium already in the slot's queue (same SHA-1) is not added again, nor one
  chosen twice.
- **The first goes in.** Unless only adding, the first medium in order is inserted (selected, if it
  was queued already); the rest follow it in the queue.
- **Logged like any change.** Every step is a Session add, insert or select, so a recording movie
  logs it and playback rebuilds the same queue.
- A slot without a queue (a snapshot) takes only the first.

## Recent files

Every file put in a slot (Insert…, Add to queue…, a drop, or the list itself) goes to the top of
that slot's recent list: `host::RecentMedia`, kept in the config per core and slot
(`cores/<core>/recent/<slot id>`), newest first, a dozen at most, one entry per file. A set chosen
together is one entry (its paths in name order, one per line), shown by what its names share and
how many files ("10 Computer Hits 5  ·  8 files"). The media
sheet's **Recent** button opens a slot's list (it is open by default while the slot is empty); a
click inserts the file as Insert… would, × forgets it. Files that can't be found are left out of
the list shown but kept, for a drive that is unplugged for now.

## Writing media back (decision 20, 2026-10-19)

A disk the machine writes to (a game saving, a disk formatted) can be saved to its own file. The option is
**Write changed disks back to their files** (Settings › Vitrine, `host.write_back`) and is **off by default**:
BizHawk never wrote media back, and changes otherwise stay in the machine and its savestates.

- **The core** says what changed: `emu::MediaBay::written(slot, index)` gives a queue entry the machine has written
  to, as a file in a format the core can write (bytes and extension), or nothing.
- **The Session** pairs it with the file it came from: `Session::written_media()` gives each written entry with its
  name and path. An entry that shares its file with others (a file split into a disk's sides) is left out, as it
  can't be written back as one.
- **The frontend** (`App::keep_written_media`) saves it:
  - every two seconds while the machine runs;
  - when the machine stops or another starts;
  - never while a movie records or plays (the disk would no longer be the one the movie names).

  The save goes over the source file when the format is the same, after a one-time copy of the original as
  `<file>.bak`. Otherwise it goes beside the source as `<name> (written).<ext>`: an archive's entry, or a NIB whose
  tracks are written as a G64. Only a change is written; the first save says so in a notice.
- **Every core with a disk drive:**
  - **The C64:** D64 and D71 are written as their sectors (`to_d64`, `to_d71`), G64, G71, NIB and NBZ as the
    tracks themselves (`to_g64`), and D81 as its sectors.
  - **The others** go through `devices::write_disk_image`, which writes a disk in its own format where Vitrine can
    (DSK as an Extended DSK, TRD, SCL as a TRD, MGT, IMG, D81, SSD, DSD, ADFS), else in the machine's own:
    - the +3 and the CPC: an Extended DSK;
    - TR-DOS: a TRD;
    - the +D and the SAM: an MGT;
    - the BBC: an SSD, or a DSD for two sides.

    So an IPF, UDI, HFE, SCP or other flux image comes back as the machine's own format, beside the original.
- **Tapes** recorded on are written back too (below).

### Nothing is lost quietly (2026-12-22)

A plain sector image (MGT, IMG, TRD, OPD, D40/D80, D81, SSD, DSD, ADFS, JVC, VDK, and the raw images of the MSX,
Spectravideo, Adam, SF-7000, FD-5, SDX, Enterprise and Microbee) has no place for an unreadable or deleted sector, or one more
than usual. These writers used to put zeros there and say nothing. Now `checked_disk` reads the image back and compares every
sector with the disk:

- **All there:** saved as before.
- **Something missing:** an Extended DSK, beside the original and never over it, with a notice. A D64 or D71 becomes a G64
  or G71 the same way.
- **Single density** (the BBC Micro's DFS): the Extended DSK writer has no FM, so the disk isn't saved and a notice says so. Its changes
  are still in savestates.

The file is written beside the original and then put in its place, so a crash or a full disk leaves the old one whole.
The Sorcerer's and the TRS-80's JV1 writers don't have the check yet.

### Recording tapes (decision 20, built 2026-10-20)

**Record Tape** (BizHawk's name; also a ● Record button on the tape panel and in Media) records on every core with
a deck: the Spectrum and the SAM (MIC, port &FE bit 3), the CPC (the PPI's cassette write bit), the C64 (the 6510
port's bit 3, with the datasette's PLAY sense held down) and the BBC. The BBC writes through its 6850 ACIA: while
recording, the Serial ULA's bit clock takes each byte from the ACIA at 1200 or 300 baud (as its divider says), frames
it as its word select says, and sends each bit as its tones (a 1 two cycles of 2400 Hz, a 0 one of 1200 Hz, the
carrier while idle), which pace the OS as the real ACIA does.

- **The deck** (`devices/storage/tape/deck`) gets RECORD: with PLAY, it stops playing and takes the machine's tape
  output (the Spectrum's MIC, the CPC's cassette write bit, the C64's 6510 port bit 3, the BBC's ULA) as level
  changes timed by the CPU's cycles, in tape T-states, as any block's periods are. STOP ends the recording.
- **What is recorded** becomes a block of its own (pulses, marked as recorded), put in at the head's place: before
  the current block if the head is at its start, else after it. The rest of the tape stays (a recording made on
  the blank stretch after a program, not over it).
- **Savestates hold the recordings.** A tape is media: its blocks aren't in a state, only the deck's place. So
  each tape entry keeps its image's blocks as loaded (`pristine`) and its recorded blocks with their places, as
  `GcrDisk` and `FluxDisk` keep their written tracks. A state saves the recorded blocks and, on loading, puts them
  back into the pristine list. A state from before a recording brings back the tape without it.
- **Written back** (`written()`), a recorded tape is a file beside the original:
  - the C64's as a TAP of the whole tape (its pulses);
  - the others' as a CSW v2 (Z-RLE) of the whole tape's pulses, which the Spectrum, CPC, SAM and BBC emulators
    read.

  The original's structure (TZX blocks, UEF chunks) isn't kept in it: the pulses are what was recorded.
- **A blank tape** (2026-10-29): Record with no tape in puts in a new, empty one first: the deck's
  `TapeDeckStatus::blank_tape()` (an empty CSW on the Spectrum, CPC, SAM and BBC; an empty TAP on the C64), saved as
  `userdata/tapes/Blank tape <date and time>.<ext>` and inserted (`App::insert_blank_tape_if_empty`). The Media
  screen shows the deck while it is empty, with Record alone.
- **Tests:** the deck's recording, places and states, and a CSW round trip (`devices/storage/tape/tests`); the
  Spectrum ROM's SA-BYTES recorded, written as a CSW and loaded back with LD-BYTES on a fresh machine (`zx_tests`).
  The BBC's `*SAVE` recorded and `*LOAD`ed back from the written CSW (`bbc_boot_tests`).


