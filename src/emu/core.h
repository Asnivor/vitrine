// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/settings.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::emu {

struct CoreInfo {
  std::string id;           // short, stable, lower-case: "testcore", "zxspectrum"
  std::string system_id;    // BizHawk's VSystemID where one exists ("ZXSpectrum"): movie Platform
                            // header and input-log mnemonic overrides
  std::string system;       // the system emulated: "ZX Spectrum"
  std::string name;         // display name of the core: Vitrine's cores go by their system's name
  std::string authors;
  std::string description;  // one or two sentences for the launcher
  std::string maker;        // who made the system: shown on the start screen ("Sinclair")
  int year = 0;             // the year the family's first machine went on sale; 0: none (the jukebox)
  bool on_launcher = true;  // false: reached only by id (the CLI, --core), as testcore is
};

// A firmware image a core needs. Declared by the core, resolved by the host's firmware manager
// (plan §14.1). Resolution is not implemented yet.
struct KnownDump {
  std::string sha1;   // lower-case hex
  std::uint64_t size = 0;
  std::string label;
  enum class Status { Ideal, Acceptable, Bad } status = Status::Ideal;
};

struct FirmwareRequirement {
  std::string id;  // "zx.rom48"
  std::string description;
  bool required = true;
  std::vector<KnownDump> known_dumps;
};

// Returns the firmware's bytes, or nullopt if it could not be resolved.
using FirmwareProvider = std::function<std::optional<std::vector<std::uint8_t>>(std::string_view firmware_id)>;
// An id that begins so asks for a copy-protected disc's subchannel file (.sbi, .lsd) by the disc's names, the surest
// first: "subcode:SCES-02835 20001012|My Game (Europe)|SCES-02835". A core may ask for one whenever a disc is put in.
inline constexpr std::string_view kSubcodeFirmware = "subcode:";
// Artwork for a game: what was printed behind its display, or on a sheet before its tube. None ships with Vitrine; the
// user puts it in the screen artwork folder (docs/screen-artwork.md).
struct ArtworkItem {
  std::string id;                 // MAME's name for the game, "gnw_ball", which its file usually has too
  std::string title;              // "Ball"
  std::string model;              // the core's model that it is for; empty for a game on a cartridge
  std::vector<std::string> names; // what else a file may be called: "AC-01"
  std::string set;                // the one file that MAME has for many games, "vectrex", with a picture called `id`
  std::string adds;               // "The printed background"
};
// An id that begins so asks for the artwork's file: "artwork:gnw_ball". A core may ask whenever a cartridge is put in.
// "artwork:?My Game" asks for one by the name of a cartridge that the core doesn't know.
inline constexpr std::string_view kArtworkFile = "artwork:";
using MessageSink = std::function<void(std::string_view message)>;

// Only valid during CoreFactory::create(): a core copies what it needs and keeps no references.
struct CoreCreateParams {
  const SettingsValues& sync_settings;
  const SettingsValues& settings;
  // True whenever a movie is involved. A core must then avoid anything that trades determinism for
  // speed. (All Vitrine cores should be deterministic regardless; this mirrors BizHawk's flag.)
  bool deterministic = true;
  FirmwareProvider firmware;
  MessageSink message = {};
};

// One emulated machine. Created by its CoreFactory with fixed SyncSettings, booted with no media.
//
// Rules for implementers (see docs/development.md): run_frame() must not allocate, throw or do I/O, and
// must be deterministic. Virtual dispatch stops here - nothing inside a core is virtual per cycle.
class Core {
public:
  virtual ~Core() = default;

  [[nodiscard]] virtual const ControllerDefinition& controller() const = 0;

  virtual FrameResult run_frame(const InputFrame& input, RunFlags flags) = 0;
  [[nodiscard]] virtual VideoView video() const = 0;
  [[nodiscard]] virtual AudioView audio() const = 0;
  // Exact frame rate in Hz.
  [[nodiscard]] virtual Rational refresh_rate() const = 0;

  [[nodiscard]] virtual FrameCounters counters() const = 0;
  virtual void reset_counters() = 0;

  // Saves or loads the complete machine state, including the frame counters.
  virtual void sync_state(StateArchive& archive) = 0;

  // Cosmetic settings may change at any time. The session also puts them once when it has made the core.
  virtual void put_settings(const SettingsValues& settings) = 0;

  template <class S>
  [[nodiscard]] S* service() {
    return static_cast<S*>(query_service(S::kId));
  }

protected:
  // Return a pointer to the object implementing the service's interface, or nullptr.
  [[nodiscard]] virtual void* query_service(ServiceId) { return nullptr; }
};

// A named machine configuration (docs/machine-configuration.md): the model and the sync settings that differ from its
// defaults. Choosing one only sets those values; movies and states hold the values, never the preset.
struct MachinePreset {
  std::string id;          // "a500-a501"
  std::string label;       // "Amiga 500 with the A501 (1 MB)"
  std::string description; // one line for the machine's sheet
  std::map<std::string, SettingValue> values;
};

// One preset a model, from the sync schema's enum `key` (its options in order): labelled as the option is, with
// `maker` in front for labels that don't name the maker ("Thomson " + "TO7"), and an id made from the option's value
// ("TO7/70" -> "to7-70", "II+" -> "iiplus"). A core adds its expansions' presets after these.
[[nodiscard]] inline std::vector<MachinePreset>
model_presets(const SettingsSchema& sync, std::string_view key = "model", std::string_view maker = {}) {
  std::vector<MachinePreset> presets;
  const SettingField* field = sync.find(key);
  if (field == nullptr) {
    return presets;
  }
  for (const auto& option : field->options) {
    std::string id;
    for (const char c : option.value) {
      if (c >= 'A' && c <= 'Z') {
        id += static_cast<char>(c - 'A' + 'a');
      } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        id += c;
      } else if (c == '+') {
        id += "plus";
      } else if (!id.empty() && id.back() != '-') {
        id += '-';
      }
    }
    std::string label = std::string(maker) + option.label;
    presets.push_back({std::move(id), label, "The " + label + ".", {{std::string(key), SettingValue(option.value)}}});
  }
  return presets;
}

// What a model is built from, for its page on the start screen and the search there ("6502"). A core gives a row for all
// its models (`models` empty), then rows for those that differ: a row's empty strings leave what came before. A part is
// named as its maker marked it, with the common part it behaves as in brackets ("MOS 6510 (a 6502), 0.985 MHz").
struct ModelParts {
  std::string_view models;  // values of the model setting, separated by "|"
  std::string_view processor;
  std::string_view video;
  std::string_view sound;   // empty for a silent machine
  std::string_view memory;
  std::string_view media;
};

// How to take a machine's start-up screen: settings that get it there sooner (a PC with little memory to test), and
// the frames to let pass first, for one whose picture keeps still during a long test.
struct StartupHint {
  std::map<std::string, SettingValue> sync;
  std::uint64_t frames = 0;
};

class CoreFactory {
public:
  virtual ~CoreFactory() = default;

  [[nodiscard]] virtual const CoreInfo& info() const = 0;
  [[nodiscard]] virtual const SettingsSchema& sync_schema() const = 0;
  [[nodiscard]] virtual const SettingsSchema& settings_schema() const = 0;
  [[nodiscard]] virtual std::span<const FirmwareRequirement> firmware() const { return {}; }
  [[nodiscard]] virtual std::span<const ArtworkItem> artwork() const { return {}; }

  // Default host bindings: control name -> binding text, e.g. {"P1 Fire", "Z, Pad1 A"}. Host input
  // names are the host's (see host/input/binding.h): SDL key names ("Z", "Left Shift", "Return"),
  // "Pad<n> <button>" and "Mouse <button>". Avoid F-keys: they are the host's hotkeys.
  [[nodiscard]] virtual std::map<std::string, std::string> default_bindings() const { return {}; }

  // The sync settings each model keeps its own value of (the host remembers them per model), and a
  // model's defaults for them where they differ from the schema's. `model` is the value of the
  // core's "machine" or "model" setting. E.g. the joysticks fitted, which differ between machines.
  [[nodiscard]] virtual std::vector<std::string> per_model_sync_keys() const { return {}; }
  [[nodiscard]] virtual std::map<std::string, SettingValue> model_sync_defaults(std::string_view /*model*/) const {
    return {};
  }

  [[nodiscard]] virtual StartupHint startup_hint(const SettingsValues& /*sync*/) const { return {}; }

  // Whether a model shows its picture on liquid crystals, LEDs or lamps of its own rather than on a tube, which has a
  // beam's lines, a phosphor mask and a curved glass.
  [[nodiscard]] virtual bool flat_screen(std::string_view model) const {
    static_cast<void>(model);
    return false;
  }

  // Whether each pixel of a model's picture is one dot of a liquid crystal panel, and what shows between the dots.
  [[nodiscard]] virtual LcdDots lcd_dots(std::string_view model) const {
    static_cast<void>(model);
    return LcdDots::None;
  }

  // Every core of a real machine has these.
  [[nodiscard]] virtual std::span<const ModelParts> parts() const { return {}; }

  // Named configurations, in the order they are offered.
  [[nodiscard]] virtual std::vector<MachinePreset> presets() const { return {}; }
  // Combinations of sync settings this core refuses beyond what each model can have (the schema says that), each
  // as a sentence for the machine's sheet; create() throws for them too.
  [[nodiscard]] virtual std::vector<std::string> check(const SettingsValues& /*sync*/) const { return {}; }

  // Throws on failure (missing firmware, invalid settings combination...).
  [[nodiscard]] virtual std::unique_ptr<Core> create(const CoreCreateParams& params) const = 0;
};

} // namespace vitrine::emu
