# The 80186 machines: progress

For whoever goes on with this work (branch `cl/i186`). Removed when it is finished.

| Step | State |
|---|---|
| Nimbus, Mindset, Compis, :YES | run their software; see each one's document |
| Nimbus's hard disk: `HDFORM` with the empty list of defects, `FORMAT`, starting from it | to try with the next build |
| On-screen keyboards and bezels in the GUI | to look at |
| Test ROMs of our own | all four, with `tools/testrom/cpu_8086.py`; run with the program of 9ea7d07, their digests from it |
| Debug build, full suite, removal of this file | last |

- MM58174 (`src/devices/rtc/mm58174`) is `cl/pcfam`'s, unchanged: a merge takes either.
- Software is unpacked in `tests/data/local/{nimbus,mindset,compis}` from `i186/mame-sl`; TOSEC's Nimbus games are loose
  files that have to be put on 720K disks.
- The builds are asked for by message; the answers come to `G:\Repos\vitrine-wt\out-i186`.
