# TT030 and Falcon030: progress

A working note for whoever carries on; it goes when the work is done. Branch `cl/falcon`.

- First built at 6896369. Since then, corrected and waiting for a build: MMU table walks judged by the user's function code
  (`table_walk.h`; EmuTOS's bus error, TOS 4's bombs), the 5380's acknowledge, the TT's ROM wait states, the Falcon's
  one-plane pixel on the mono monitor and stale rows on VGA, the DSP host port's time for each byte, and the DSP's carry and
  overflow, which every arithmetic instruction lost.
- To try with that build: Papa Was, Silicon, ATS and Dream Dimension; the TT diagnostic's RAM, floppy and SCSI tests; SCSI
  disks; program and .st floppies; TOS 4.00 and 4.01; the TV and mono monitors; typed loading; states of both; sound over a
  whole run; speed on a quiet machine (1.5 times real time at least); pmdoom and BadMooD.
- Then: a debug build, the whole suite, the status paragraphs of `docs/atari030.md` and `docs/falcon030.md`.
- Not to be done: a hard disk driver of our own, or a host folder as a drive.
