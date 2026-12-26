// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mbc55x/mbc55x.h"

#include "cores/mbc55x/keyboard.h"
#include "cores/mbc55x/machine.h"

#include <map>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

class Mbc55xFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mbc55x",
                                "",
                                "Sanyo MBC-550",
                                "MBC-550",
                                "Phill Harvey-Smith, AJR, Vitrine contributors",
                                "Sanyo's low-priced computers for MS-DOS, with eight colours for every dot of 640x200, "
                                "and a design of their own, not IBM's.",
                                "Sanyo",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Intel 8088, 3.58 MHz", "Hitachi HD46505 (6845), 640x200 in 8 colours", "Loudspeaker",
         "128K to 640K, 32K video", "5.25\" floppy disk (WD1793)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "They differ by their drives.", "mbc555-2",
                      {{"mbc550", "MBC-550 (one drive, 160K)"},
                       {"mbc555", "MBC-555 (two drives, 160K)"},
                       {"mbc555-2", "MBC-555-2 (two drives, 360K)"},
                       {"mbc555-3", "MBC-555-3 (two drives, 720K)"}});
      schema.add_enum("memory", "RAM", "The machine was sold with 128K, and its board takes 256K.", "256",
                      {{"128", "128K"}, {"192", "192K"}, {"256", "256K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("socket", "Monitor socket", "Which of the machine's two the monitor is on.", "colour",
                      {{"colour", "Colour"}, {"monochrome", "Monochrome"}});
      schema.add_bool("half_intensity", "Half intensity",
                      "Switch 2, for the monochrome socket: what has no blue in it is dimmer.", true);
      schema.add_bool("blink", "Blink", "Switch 3, for the monochrome socket: what has red in it blinks.", true);
      schema.add_int("volume", "Volume", "The machine's loudspeaker.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {mbc55x::kFirmwareId,
         "Sanyo MBC-550: ROM 1.20",
         true,
         {{"6e8df0f3868e3fd0229a5c2720d6c01e46815cab", mbc55x::kRomBytes, "ROM 1.20"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(mbc55x::keyboard_rows());
    for (int player = 1; player <= 2; ++player) {
      const std::string stick = "P" + std::to_string(player) + " ";
      const std::string pad = "Pad" + std::to_string(player) + " ";
      for (const char* direction : {"Up", "Down", "Left", "Right"}) {
        bindings[stick + direction] = pad + direction;
      }
      bindings[stick + "Button 1"] = pad + "A";
      bindings[stick + "Button 2"] = pad + "B";
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return mbc55x::make_machine(params); }
};

} // namespace

const emu::CoreFactory& mbc55x_factory() {
  static const Mbc55xFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
