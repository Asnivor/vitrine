# NIB and NBZ

Raw 1541 disk reads, as a nibbler made them: the C64 Preservation Project's format, read by nibtools'
`nibread`. `nib.{h,cpp}` turn one into a `GcrDisk` (`floppy/media/gcr_disk.*`), as a G64 would be.

**NIB:**
- **The header** is 256 bytes:
  - "MNIB-1541-RAW", then a version byte;
  - from offset $10, a pair per track read: the half-track (2 for track 1) and its density. The density's low
    two bits are the speed zone; flags sit above them.
- **The tracks** follow, 8K each, in the header's order: GCR bytes as the drive's electronics framed them,
  starting after a sync.

8K is more than a revolution. To find the track:
- First, a sector header (a sync, then $52) is looked for again 94-106% of the nominal length on: the distance
  is the revolution. Headers are framed afresh after each sync, so this holds where a slipped bit spoils the
  byte matching.
- Failing that:
  - The read is compared with itself shifted by each length within 6% of the zone's nominal length (6250 to
    7692 bytes at 300 rpm).
  - The length whose shift matches best is the revolution, if at least 60% of the bytes match.
- It is cut starting at a sync, so the seam, where the read meets itself a revolution later, falls in the gap
  before that sync.

Special tracks:
- A track read with no sync byte at all (unformatted) is left empty: the drive reads noise there.
- A track read all sync (a "killer" track) becomes a ring of 1 bits.
- A track that doesn't repeat keeps its nominal length from the start of the read.

**NBZ** is a whole NIB compressed with LZ77, in the stream format of Marcus Geelnard's Basic Compression
Library:
- a marker byte;
- then literals, or the marker followed by a length and an offset, each in 7-bit groups;
- the marker followed by 0 stands for the marker byte itself.

It has no signature. A file is taken as an NBZ when its first 256 bytes decompress to a NIB header.

## Where it comes from

This is Vitrine's own code, written from the formats' descriptions (nibtools' documentation and file layout,
and the Basic Compression Library's stream format). The revolution finding is our own and is not nibtools'
algorithm. No code is taken from nibtools or the BCL.

## Tests

`src/devices/storage/floppy/formats/nib/tests/nib_tests.cpp`:
- LZ77 streams decode;
- a synthetic track tiled past a revolution is cut to its length;
- local dumps from archive.org (DumpClub64's NIB set) read their BAM and directory. They are local only, in
  `tests/data/local/c64/disks/nib`.

## Not yet

- nibtools' finer repairs: weak-bit areas, halftrack alignment, and choosing between two reads.
- Writing NIBs.
