# Open questions for the user

Decisions the work has reached that are the user's to make. Each entry says what was found, the options, and
what was done meanwhile, so the work can go on. Once answered, the answer goes into the decisions log in
[README.md](README.md) and the entry is struck through here.

| # | Raised | Question | Meanwhile |
|---|---|---|---|
| 1 | 2026-10-30 | **SAM Coupé Lemmings: fetch a non-TOSEC re-dump?** TOSEC's SDF of Lemmings is a bad dump (a track is missing), so it stops at "19 Loading error" ([samcoupe.md](samcoupe.md)). A good EDSK exists outside TOSEC (World of SAM and similar). Fetching from non-TOSEC sources needs your say-so. | Left as a known bad dump; nothing fetched. |
| 2 | 2026-10-30 | **The Pentagon's TR-DOS start (backlog 11) needs TR-DOS 5.04T** (and the Pentagon ROM pair Fuse uses), from outside TOSEC. Fetch it, and make starting in TR-DOS the Pentagon's behaviour? | Not fetched; the Pentagon still starts in 128 BASIC. |
| 3 | 2026-10-30 | **The DISCiPLE's inhibit button: wire it as a control?** The PAL equations make control-latch bit 4 inhibit only while the button is pressed, but the manual describes the button alone disabling the interface; which a user expects is unclear, and no test software depends on it. Options: a "DISCiPLE Inhibit" controller button (held), a latching menu toggle, or leave it out. | Left unwired (the machine-side logic exists). |
| 4 | 2026-10-30 | **Rerun VICE's whole C64 test-program set (`[.testprogs]`, 12 machines at once)?** Claude Code stopped it at 21:40 because the machine was critically low on memory (an MSBuild link of about 2 GB and others were running), and says not to restart it unasked. It checks f331e92 (the `$D01E` clear) against every VIC-II, interrupt and REU test. | spritevssprite checked on its own (all 20 lines match); the C64 and VIC-II unit tests pass. |
| 5 | 2026-10-31 | **The SX-64 needs its own KERNAL (251104-04).** It is the last C64 model in decision 2 not built (a PAL breadbin with a built-in 1541 and no datasette; its KERNAL loads from disk by default). The ROM isn't among the local ones. Fetch it (from where?), or put it in `tests/data/local/firmware/c64` yourself? | Not built; the Drean (PAL-N) was added 2026-10-31. |
