# Open questions for the user

Decisions the work has reached that are the user's to make. Each entry says what was found, the options, and
what was done meanwhile, so the work can go on. Once answered, the answer goes into the decisions log in
[README.md](README.md) and the entry is struck through here.

| # | Raised | Question | Meanwhile |
|---|---|---|---|
| 1 | 2026-10-30 | **SAM Coupé Lemmings: fetch a non-TOSEC re-dump?** TOSEC's SDF of Lemmings is a bad dump (a track is missing), so it stops at "19 Loading error" ([samcoupe.md](samcoupe.md)). A good EDSK exists outside TOSEC (World of SAM and similar). Fetching from non-TOSEC sources needs your say-so. | Left as a known bad dump; nothing fetched. |
| 2 | 2026-10-30 | **The Pentagon's TR-DOS start (backlog 11) needs TR-DOS 5.04T** (and the Pentagon ROM pair Fuse uses), from outside TOSEC. Fetch it, and make starting in TR-DOS the Pentagon's behaviour? | Not fetched; the Pentagon still starts in 128 BASIC. |
| 3 | 2026-10-30 | **The DISCiPLE's inhibit button: wire it as a control?** The PAL equations make control-latch bit 4 inhibit only while the button is pressed, but the manual describes the button alone disabling the interface; which a user expects is unclear, and no test software depends on it. Options: a "DISCiPLE Inhibit" controller button (held), a latching menu toggle, or leave it out. | Left unwired (the machine-side logic exists). |
