// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What Heath's computers have in common for the frontend: their models, settings and ROMs. See docs/heathkit.md.

#include "cores/heathkit/heathkit.h"

#include "cores/heathkit/console.h"
#include "cores/heathkit/h89.h"
#include "cores/heathkit/keyboard.h"

#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

class HeathkitFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Heathkit ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"heathkit",
                                "",
                                "Heathkit",
                                "Heathkit H88 and H89",
                                "Vitrine contributors",
                                "Heath's computers in kit form: the All-in-One, a Z80 computer built into its H19 "
                                "terminal, with HDOS and CP/M on hard-sectored disks.",
                                "Heath",
                                1979};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80, 2.048 MHz, and another in the terminal", "Motorola 6845, 80x25 characters",
         "the terminal's beeper", "16K to 64K", "5.25\" hard-sectored disks (H-17), 100K"},
        {"h88", "", "", "", "", "two cassette recorders (300 baud)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The H88 is the All-in-One with a cassette interface, the H89 the same with a disk controller.",
                      "h89", {{"h88", "H88"}, {"h89", "H89"}});
      schema.add_enum("ram", "Memory", "The H88 was sold with 16K, the H89 with 48K.", "model",
                      {{"model", "As sold"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "64K"}});
      schema.add_bool("auto_boot", "Start from the disk by itself",
                      "A switch the H89's monitor reads. Off, it waits for a command: B starts the disk.", false);
      schema.add_bool("memory_test", "Test the memory at power-on", "A switch the monitor reads. The test never ends.",
                      false);
      heathkit::Console::add_sync_settings(schema);
      schema.add_bool(
          "accelerate", "Accelerate cassette loading",
          "While a program waits for the tape's next character, the tape is moved on to it. Off, a tape loads "
          "in real time.",
          true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      heathkit::Console::add_settings(schema);
      schema.add_int("tape_volume", "Tape volume", "The recording as it plays.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      heathkit::Console::add_firmware(list);
      list.push_back({"heathkit.mtr89",
                      "Heathkit H89: MTR-89 monitor",
                      true,
                      {{"ac6c6c1344ee4e09fb60d53c85c9b761217fe9dc", 2048, "Heath 444-62"}}});
      list.push_back({"heathkit.h17",
                      "Heathkit H89: disk ROM",
                      true,
                      {{"0c0ee95d7cb1a760f924769e10c0db1678f2435c", 2048, "Heath 444-19"}}});
      list.push_back({"heathkit.mtr88",
                      "Heathkit H88: MTR-88 monitor",
                      false,
                      {{"bcc1569ad9da7babf0a4199cab96d8cd59b2dd78", 2048, "Heath 444-40"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return heathkit::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return heathkit::create_h89(params); }
};

} // namespace

const emu::CoreFactory& heathkit_factory() {
  static const HeathkitFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
