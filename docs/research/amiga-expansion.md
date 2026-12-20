# Amiga: peripherals, drive sounds, AGA, CD32 and CDTV (research, 2026-12-20)

Three web research passes for the Amiga core, condensed. Nothing here is decided until it moves into
[amiga.md](../amiga.md), the [backlog](../backlog.md) (items 17 to 20) or the decisions log. Claims marked
*unverified* need checking against their source before code depends on them.

## Licences of the references

| Source | Licence | Use |
|---|---|---|
| WinUAE, FS-UAE, libretro-uae (PUAE) | GPL-2.0-only | **Excluded**: never read for code, not even as a reference |
| Amiberry | claims GPL-3.0, but derives from WinUAE | **Treat as excluded** |
| UAE drive sound samples (in WinUAE, FS-UAE, Amiberry, PUAE; one in vAmiga as `drive_snatch_uae`) | no author or licence stated | Excluded |
| vAmiga core | MPL-2.0 | Vendored already |
| Main_MiSTer `support/minimig/akiko_cd32.cpp`, `cdtv_cd.cpp` | GPL-3.0-or-later | The CD32's and CDTV's drives as the MiSTer core runs them: the real protocol, seek table, spin-up; ported for Akiko |
| vAmigaTS | GPL-3.0 | Real-hardware photo tests: the accuracy oracle |
| MAME `amiga/` drivers, `akiko.cpp`, `cr511b.cpp` | BSD-3-Clause | Functional reference (MAME's Amiga drivers are all `MACHINE_NOT_WORKING`) |
| MAME `bus/amiga/` (a570, a590, action_replay, zorro cards), `dmac.cpp`, `gayle.cpp` | GPL-2.0-or-later | Usable as reference under GPL-3.0-or-later |
| MiSTer Minimig-AGA (`agnus*.v`, `denise.v`, `akiko.v`, `cdtv_bridge.v`, `cdda.v`) | GPL-3.0-or-later per file | RTL reference, incl. recent native CD32/CDTV work |
| lhasa | ISC | Vendored (`external/lhasa`) for WHDLoad packs |

## Peripherals

What vAmiga 6.0b1 already has: chip, slow, fast and Zorro III RAM; CPUs 68000 to 68040 and an FPU; its own
autoconfig hard disk controller (four units) and Gayle IDE; two- and three-button joysticks (FIRE2/3 through POTGO);
serial null modem, loopback and MIDI. Not there: the CD32 pad (vAmiga issue #1014 asks for it), analogue sticks,
light pens, parallel-port devices, freezers, the A570/CDTV, RTG.

Recommended order for games and demos: memory settings; two- and three-button sticks; the CD32 pad (a 74LS165 shift
register clocked on pin 6, read on pin 9, pad mode while pin 5 is low); the four-player parallel adapter (Commodore's
Amiga Mail "4play.txt": sticks 3 and 4 on the parallel data lines, fire on BUSY/POUT; about 24 games tagged at
MobyGames, about 54 listed on Aminet's FourPlayerGames, Dyna Blaster first); a CPU and Fast RAM profile; more hard
disk units; the Action Replay MK II/III (user ROM; medium to hard); a null-modem link between two machines (needs two
machines in lockstep). Skip: named HD controllers and accelerators, RTG, network and sound cards, samplers, genlocks,
tablets, printers. Sources: winuae.net/emulated-hardware-expansions, fs-uae.net/docs/options,
aminet.net/package/docs/misc/FourPlayerGames_EN, mobygames.com/attributes/attribute/1088,
wiki.icomp.de/wiki/4_Player_Adapter, docs.kernel.org/input/devices/amijoy.html.

## Drive sounds

The 3.5-inch set is cut from Morn's Amiga 2000 recording (Wikimedia Commons, CC BY-SA 4.0), the only Amiga drive
recording in Commons' "Amiga floppy drive" category. The only other free Amiga recording found is asiekierka's
Amiga 600 pack (CC0, OpenGameArt and Freesound; lossy OGG from a tablet's microphone): its insert and eject are now
used. micropolis's 3.5" insert and take-out (Freesound 637057/637058, CC0, drive not named) are a fallback. No free
recording of the empty drive's polling click or of a real spin-down exists: the click is played as the head steps it
is (vAmiga counts them), the spin-down stays the slowed motor. A recording of a real drive released as CC0 would be the
best improvement.

## AGA (A1200, A4000)

**The vendored vAmiga (6.0b1) already has AGA:** Alice (`AgnusRevision::AGA`: FMODE fetch widths for bitplanes and
sprites, BSCAN2/SSCAN2, 64-bit prefetch, 2 MB chip RAM, AGA DDF, AGA blitter idle cycles) and Lisa (`DeniseRev::AGA`,
"partially supported": BPLCON3 banks, LOCT, PF2OF, BRDRBLNK/BRDSPRT, BPLCON4, CLXCON2, the 256-colour 24-bit
palette, HAM8, 8-plane dual playfield, wide sprites, SuperHires scroll), Moira's 68EC020 to 68040, and the
`ModelPreset::A1200` and `A4000` presets (`MEM_BUS_WIDTH` 32 on the A1200). Vitrine's `preset_for()` maps only the
OCS/ECS models. Upstream's `v6` branch (6.0b2) adds native ATA/SCSI controllers for the A600, A1200, A3000 and A4000.
Caveat: Moira's 68020 is table-timed (deterministic, not bus-cycle exact); no free emulator does better.

Documentation: the Hardware Reference Manual stops at ECS; the leaked Commodore AA register document, HowToCode's AGA
chapter, EAB threads on FMODE DDF rules and Linux's `amifb.c` fill in most; edge cases are known through vAmigaTS.

## CD32 and CDTV

- **CD32:** Akiko at $B80000 (chunky-to-planar, the CD controller's DMA rings in chip RAM, the 1 KB I2C NVRAM);
  CD audio mixed with Paula; CD+G needs raw R-W subchannel data; a 1 MB ROM (Kickstart 3.1 and the CD32 extended ROM
  at $E00000). Not in vAmiga at all.
- **CDTV:** an ECS A500-class machine with Kickstart 1.3 and a 256 KB extended ROM, the DMAC (390563), the MKE
  CR-511B drive behind a 6525 TPI, an LC6554 front panel/RTC and a 6500/1 for the IR remote. MAME models it (GPL-2.0+
  and BSD-3 parts), marked not working. The **A570** is the same idea for the A500 (CR-512-B, its own ROM).
- **Disc images:** cue/bin (with audio tracks, sometimes as separate files), CHD (libchdr, BSD-3), iso (no audio),
  ccd/img/sub (the only common one with subchannel data). Vitrine has no optical image component yet: a new
  `devices/storage/optical/` would serve later cores too.

## CD drives: images and timing (2026-12-20)

- **Images:** `devices/storage/optical/cd_image` (cue/bin with BINARY or WAVE files, ISO; Mode 1 sectors rebuilt
  with EDC/ECC; Q subcode from the TOC). Checked against Redump's CD32 dumps (local: International Karate +, Fly
  Harder). CD audio needs larger discs with audio tracks (Redump's CD32 set, archive.org `commodore_amiga_cd32`;
  CDTV: `RedumpCommodoreAmigaCDTV`): to fetch when the drive is built. CHD next (libchdr, BSD-3-Clause).
- **Timing matters** (the user, 2026-12-20): games are written against the real drive's speed, so the drive is a
  component of its own (`devices/storage/optical/drives/`), stepped in emulated cycles, never instant:
  - the spin-up from rest and the spin-down after idling;
  - a seek's time by distance (track to track, a full stroke), and the rotational latency to the sector;
  - the read rate: the CD32's drive at double speed (150 sectors a second), the CDTV's CR-511B at single (75);
  - the latency from a play command to the first audio sample, audio at 1x whatever the data speed, and the Q
    subcode's position advancing with it;
  - the drive's status and errors as the controller sees them (Akiko's DMA rings, the CDTV's DMAC/TPI handshake).
  Built (2026-12-20) with Main_MiSTer's figures: spin-up 8.8 s cold, 3.5 s warm; seeks 19-102 sector times by
  distance; TOC packets 1.67 ms apart; a 1 ms command turnaround (docs/amiga.md, The CD32).

## Recommended path (research's)

1. Expose vAmiga's AGA: map the A1200 and A4000, re-vendor 6.0b2 or later for their IDE, pin determinism tests and run
   vAmigaTS's AGA tests. About 1 to 2 weeks.
2. A shared optical disc image component (1 to 2 weeks).
3. CD32 on top of vAmiga through small patches (memory-map hooks, an interrupt, the CD audio mix): Akiko, the CD
   protocol, the pad (4 to 6 weeks plus 1).
4. CDTV, then the A570 (4 to 6 weeks; the front panel and remote modelled at a high level).

Writing our own AGA from MAME or Minimig is ruled out (months, and less accurate than vAmiga). Contributing fixes
upstream to vAmiga is permitted (the embargo covers only TASEmulators and BizHawk) and is the user's call.
