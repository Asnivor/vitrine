// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What Heath's computers have in common for the frontend: their models, settings and ROMs. See docs/heathkit.md.

#include "cores/heathkit/heathkit.h"

#include "cores/heathkit/h8.h"
#include "cores/heathkit/h89.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/h19_keyboard.h"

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
    static const CoreInfo kInfo{
        "heathkit",
        "",
        "Heathkit",
        "Heathkit H8, H88 and H89",
        "Vitrine contributors",
        "Heath's computers in kit form: the H8 with its octal front panel, and the All-in-One, a Z80 "
        "computer built into its H19 terminal, with HDOS and CP/M on hard-sectored disks.",
        "Heath",
        1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80, 2.048 MHz, and another in the terminal", "Motorola 6845, 80x25 characters",
         "the terminal's beeper", "16K to 64K", "5.25\" hard-sectored disks (H-17), 100K"},
        {"h8", "Intel 8080A, 2.048 MHz, and a Z80 in the terminal", "", "the front panel's beeper and the terminal's",
         "", "two cassette recorders and 5.25\" hard-sectored disks (H-17), 100K"},
        {"h88", "", "", "", "", "two cassette recorders (300 baud)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The H8 is a computer in its own case, with a front panel. The H88 is the All-in-One with a cassette "
          "interface, the H89 the same with a disk controller.",
          "h89", {{"h8", "H8"}, {"h88", "H88"}, {"h89", "H89"}});
      schema.add_enum("ram", "Memory", "The H88 was sold with 16K, the H89 with 48K. The H8 has 64K here.", "model",
                      {{"model", "As sold"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "64K"}});
      schema.add_bool(
          "auto_boot", "Start from the disk by itself",
          "A switch the H8's XCON-8 and the H89's monitor read. Off, they wait for a command: 1 on the H8's "
          "panel or B on the H89's terminal.",
          false);
      schema.add_bool("memory_test", "Test the memory at power-on", "A switch the monitor reads. The test never ends.",
                      false);
      schema
          .add_enum("h8_monitor", "Monitor ROM",
                    "XCON-8 starts disks and runs CP/M. PAM-8 is the first one, for tapes.", "xcon8",
                    {{"xcon8", "XCON-8"}, {"pam8", "PAM-8"}})
          .for_models({"h8"});
      schema
          .add_enum("console", "Serial board", "The H8-4's 8250, or the 8251 beside the H8-5's cassette interface.",
                    "h8-4", {{"h8-4", "H8-4"}, {"h8-5", "H8-5"}})
          .for_models({"h8"});
      H19Console::add_sync_settings(schema);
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
      H19Console::add_settings(schema);
      schema.add_bool("panel", "Show the front panel", "The H8's digits and lamps, below the terminal's picture.",
                      true);
      schema.add_int("tape_volume", "Tape volume", "The recording as it plays.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      H19Console::add_firmware(list);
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
      list.push_back({"heathkit.xcon8",
                      "Heathkit H8: XCON-8 monitor",
                      false,
                      {{"965244277a3a8039a987e4c3593b52196e39b7e7", 4096, "Heath 444-70"}}});
      list.push_back({"heathkit.pam8",
                      "Heathkit H8: PAM-8 monitor",
                      false,
                      {{"0e170077b6086be4e5cd10c17e012c0647688c39", 1024, "Heath 444-13"},
                       {"72421102b881706877f50537625fc2ab0b507752", 1024, "Heath 444-13, PAM-8GO"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return H19Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return params.sync_settings.get_string("model") == "h8" ? heathkit::create_h8(params)
                                                            : heathkit::create_h89(params);
  }
};

} // namespace

const emu::CoreFactory& heathkit_factory() {
  static const HeathkitFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
