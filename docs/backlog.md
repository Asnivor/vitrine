# Backlog: requested features not yet scheduled

Ideas from the user, kept here so they aren't lost. Move an item into the implementation plan when
it is scheduled.

| # | Requested | Item | Notes |
|---|---|---|---|
| 1 | 2026-10-12 | **Model chooser on the launcher.** Picking a system shows its models (ZX: 16K, 48K, 128K, +2, +2A, +3, Pentagon...), with the last-used model highlighted. | **Scheduled with the ZX core.** Built generically: any core whose sync settings have a model enum gets the picker. |
| 2 | 2026-10-12 | **Model images** for the chooser. | Look for public-domain or CC0 photos first (e.g. Wikimedia Commons). CC BY and BY-SA are acceptable as shipped data files with attribution in THIRD-PARTY-NOTICES, like the fonts. Check every image's licence before it is committed. |
| 3 | 2026-10-12 | **Monitor overlays**: a period TV for the Spectrum, an Amstrad CTM/GT monitor for the CPC, with CRT-style rounded picture corners. | A presenter pass. The bezel is an image around the picture, plus a corner mask or curvature shader. Per-core default artwork, user-selectable. |
| 4 | 2026-10-12 | **On-screen machine with a working keyboard**, model-dependent. | Clickable or touch keys driving the core's keyboard controls through the input chain's override stage. Pressed keys are highlighted from the input frame. |
| 5 | 2026-10-12 | **Animated datacorder**: a tape deck with reels that turn while the tape plays. | Driven by the tape deck's motor and position state, exposed through a core service (cf. `IDriveLight`). |
| 6 | 2026-10-12 | **VSync-throttle warning** when the display's refresh rate is far from the machine's. | e.g. "This display runs at 32 Hz; the machine will run at 64% speed." |
| 7 | 2026-10-12 | **Rewind capture while racing**: optionally scale the capture interval by speed, or pause capture while unthrottled. | Currently identical to BizHawk: capture per emulated frame, with Toggle Rewind (Shift+F4) to suspend it. Revisit with the ZX core's real numbers. |
| 8 | 2026-10-12 | **Drive sounds**, on/off: the Spectrum +3 and CPC 3" drive (and the tape motor) have distinctive sounds. | A **frontend** option available to any core with disk drives. The core reports drive events (motor on/off, head step and seek with track delta, door) through a service. The host mixes per-hardware sample sets into the output, *after* the machine's audio and outside emulation, so movies, A/V-sync and determinism are unaffected. Each drive type has its own samples (EME-150/156 3", 3.5"...). Source recordings online with a permissive licence (CC0 or public domain preferred; CC BY acceptable as shipped data files with attribution), or record our own. Off in A/V dumps by default (selectable). |
