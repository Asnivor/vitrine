# Machine configuration: models, peripherals and presets

Agreed with the user on 2026-12-20 (backlog item 17, decision 51). Every core with a choice of hardware (the Amiga
first, then the CPC, Spectrum, BBC, C64...) needs a way to pick peripherals and configurations per model that stays
deterministic: the same choices, media and input always give the same video and sound.

## The rule

**Hardware is SyncSettings.** Anything that changes what the emulated machine sees (memory, expansions, drives, what
is plugged into a port, ROMs) is a sync setting. That already gives the determinism:

- sync settings are fixed for a core instance: changing one restarts the machine, visibly;
- they are written into every movie and savestate, and a state made with others is refused on load;
- the host keeps per-model values for the keys a core lists (`per_model_sync_keys`), with model defaults
  (`model_sync_defaults`).

Cosmetic choices (the monitor and its bezel, drive sounds, the picture style) stay Settings or Devices options: they
never reach emulation, so they may change at any time.

What is added below is structure on top of that rule; none of it is a second source of truth.

## 1. Groups

`emu::SettingField` gains `group` (empty: the sheet's top). The schema builder sets it for the fields that follow:

```cpp
schema.group("Memory")
    .add_enum("chip_ram", ...)
    .add_enum("slow_ram", ...)
    .add_enum("fast_ram", ...);
schema.group("Ports").add_enum("port1", ...).add_enum("port2", ...);
```

The Machine sheet shows each group as a section with its heading, in schema order. Fields without a group keep
today's look, so cores that set none are unchanged. Suggested groups: Model (model, ROM, video standard), Memory,
Drives, Expansions, Ports, Clock.

## 2. What each model can have

`SettingField` gains `models` (empty: every model), and `SettingOption` the same: the model values a field or option
exists on.

```cpp
schema.add_enum("slow_ram", ...).for_models({"a500", "a2000"});       // the trapdoor / CPU slot
schema.option_models("chip_ram", "2048", {"a500plus", "a600", "a1200", "a4000"});
```

- The sheet hides a field the model hasn't got, and an option it can't take.
- `host::apply_model_defaults` (run whenever the model changes, and on load) puts a value the model can't have back to
  the model's default, so a saved config can never hold an impossible machine.
- `CoreFactory::check(const SettingsValues&)` (new, default: no problems) returns the combinations a core refuses
  beyond that (an A570 with an A590 on the same side slot...), as text for the sheet; `create()` still throws for them.
- Movies and states keep the full JSON as now; playback ignores the hiding (a movie's settings are what they are).

## 3. Ports

What is plugged into a port is a sync setting per port (Amiga: mouse, joystick, two- or three-button stick, CD32 pad,
nothing; the four-player adapter as a parallel-port setting). The controller definition is built in `create()` from
them, so a movie's input log columns follow the setting stored in its header. Swapping ports (Shift+F1) stays the
host's input mapping, not a hardware change.

## 4. Presets

`CoreFactory::presets()` (new, default empty) lists named configurations:

```cpp
struct MachinePreset {
  std::string id;           // "a500-a501"
  std::string label;        // "Amiga 500 with the A501 (1 MB)"
  std::string description;  // one line for the sheet
  std::map<std::string, SettingValue> values;  // the model and whatever differs from the model's defaults
};
```

- The Machine sheet's first row is a Preset picker. Choosing one sets those values (the model's defaults for the rest
  of its per-model keys) and restarts, as any sync change does. When the values match no preset it reads "Custom".
- The launcher's model picker can offer a model's presets under it.
- A preset never exists in a movie or state: only the values it set do, so renaming or removing a preset breaks
  nothing.
- Later: a game remembers its preset (keyed by the media's hash, like the swapped joystick ports), applied before the
  machine starts, never under a running one.

Amiga presets to start with: A500 (512K), A500 + A501 (1 MB), A500 Plus, A600, A2000, "WHDLoad" (A600, 2 MB Fast RAM,
hard disk), and the A1200/A4000 once AGA is offered. Since added: the CD32, the CDTV, and (2026-12-22) "Amiga 500 with
the A570" (the CD drive setting, Expansions, on the A500 and A500 Plus).

## 5. No silent changes

A medium that needs other hardware (a WHDLoad pack on Kickstart 1.3, an AGA game on an ECS machine) never changes the
machine by itself. The core refuses it with a structured reason, `emu::MediaNeedsConfig{preset id, message}` (thrown
from `MediaBay::add`, derived from `std::runtime_error` so existing callers still show the message); the GUI offers
"Restart as <preset> with this medium", and does so as a new instance (a recording in progress is stopped first, as
any restart does).

## Order of work

1. Schema: `group`, `models` on fields and options, the builder calls; `apply_model_defaults` clamping; unit tests in
   `tests/unit/emu` and `tests/unit/host`.
2. The Machine sheet: section headings, hidden fields and options, the `check()` problems.
3. Presets: the factory call, the sheet's picker, the launcher.
4. The Amiga converted (groups, model limits, port devices, presets), then `MediaNeedsConfig` for WHDLoad.
5. Other cores as they are touched (the CPC's expansions and light guns, the Spectrum's interfaces). Presets added 2026-12-21: the ZX
   Spectrum (each model; the 48K with Interface 1, the +D or the Multiface One; the 128 and +3 with their Multifaces)
   and the Amstrad CPC (each model; the 464 with the Magnum Light Phaser; the 6128 with the FD-1, 576K or the M4
   Board); then the C64 (its models, a 512K REU, a GEOS setup, a second SID), the BBC Micro (its models, the 8271, the
   6502 Second Processor, the Music 5000, speech), the Atari 8-bits (each model, 1050 drives), the MSX (each model) and
   the Archimedes (each model, Arthur and RISC OS 2 variants); then the Dragon and CoCo, Electron, Oric, SAM Coupé,
   VIC-20, C16/Plus 4 and PET (each model, and their common expansions). `tests/integration/preset_tests.cpp` checks every core's
   presets apply and are recognised.
   Then (2026-12-21) every other core with models: `emu::model_presets` makes one preset a model from the model
   setting's own labels (the maker's name put in front where a label lacks it), and each core adds its common
   expansions after them (the MTX's FDX and Silicon Disc, the Sord M5's EM-5 and FD-5, the ZX81's Larken LDOS, the
   C128 in 80 columns, the Atom's Colour Card, the Enterprise's EXDOS, the SVI-328 and Laser 310 with disks, the
   Sorcerer's Micropolis drives, the TRS-80's Expansion Interface, the Colour Genie's disk controller, the TI-99's
   disk controller, the MZ-700 and MZ-80K with floppies, the MC-10's 16K pack, the Aquarius's Quick Disk, the
   SC-3000's SF-7000, the PC-8801mkII SR's 24 kHz monitor, the TVC's HBF). A preset that only repeats a model's
   defaults is left out (the ZX81 and the 8K-ROM ZX80 come with 16K): it would never be recognised as itself. The
   Einstein (no models) has its one- and two-drive presets; the Adam and PV-2000 have none.
