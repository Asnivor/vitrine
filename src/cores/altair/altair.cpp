// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the Altair 8800 and the IMSAI 8080 have in common for the frontend: their models, settings and ROMs. See
// docs/altair.md.

#include "cores/altair/altair.h"

#include "cores/altair/s100_machine.h"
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

class AltairFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"altair",
                                "",
                                "Altair",
                                "Altair 8800 and IMSAI 8080",
                                "Vitrine contributors",
                                "The first home computers, with their front panels: an 8080 on the S-100 bus, a serial "
                                "terminal, and 8-inch disks with BASIC and CP/M.",
                                "MITS",
                                1975};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Intel 8080A, 2 MHz", "a serial terminal (Heath H19), 80x24 characters", "the terminal's beeper",
         "4K to 64K on S-100 cards", "four 8\" hard-sectored disk drives (88-DCDD), 300K"},
        {"imsai8080", "", "", "", "", "four 8\" disk drives (FIF), 243K"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "MITS' Altair has its own serial board and disks, IMSAI's 8080, which followed it, others.",
                      "altair8800", {{"altair8800", "Altair 8800"}, {"imsai8080", "IMSAI 8080"}});
      schema.add_enum("ram", "Memory", "The RAM on S-100 cards.", "64",
                      {{"4", "4K"}, {"8", "8K"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "64K"}});
      schema.add_enum("start", "At power-on",
                      "A board can start the computer by itself: from the disk if there is one, or its monitor. "
                      "Otherwise it waits for the front panel's switches.",
                      "itself", {{"itself", "Starts by itself"}, {"panel", "Waits for the front panel"}});
      schema.add_int("sense", "Switches A8 to A15 at power-on",
                     "Programs read them at port FF: MITS' BASIC chooses its terminal by them, 0 for this one.", 0, 0,
                     255);
      H19Console::add_sync_settings(schema);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      H19Console::add_settings(schema);
      schema.add_bool("panel", "Show the front panel", "Its lamps and switches, below the terminal's picture.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      H19Console::add_firmware(list);
      list.push_back({"altair.turnmon",
                      "Altair 8800: turnkey monitor",
                      true,
                      {{"7007516178017ede524ea497f05f726249a666f5", 256, "MITS Turnmon"},
                       {"125c76216954b681721fff84a3aca05094b21a28", 256, "MITS Turnmon, another version"}}});
      list.push_back({"altair.dbl",
                      "Altair 8800: disk boot loader",
                      true,
                      {{"def83ce7bbf16960a87228d6ce94b192a2012c97", 256, "MITS disk boot loader 4.1"},
                       {"24f940ad70ad2829e1bc800c6790b6e993e6ebf6", 256, "MITS disk boot loader, an earlier one"}}});
      list.push_back({"altair.imsai_monitor",
                      "IMSAI 8080: monitor 1.0",
                      false,
                      {{"cee70984aefec98974629d20d06808a654bd41c2", 1920, "IMSAI monitor 1.0"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return H19Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return altair::create_s100_machine(params);
  }
};

} // namespace

const emu::CoreFactory& altair_factory() {
  static const AltairFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
