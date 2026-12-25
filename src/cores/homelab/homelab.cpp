// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HomeLab computers of József and Endre Lukács: the machines are in homelab2.cpp and homelab3.cpp.

#include "cores/homelab/homelab.h"

#include "cores/homelab/common.h"
#include "cores/homelab/keyboard.h"

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

class HomelabFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"homelab",
                                "",
                                "HomeLab",
                                "HomeLab and BraiLab",
                                "Vitrine contributors",
                                "Hungary's computers to build at home, by the brothers József and Endre Lukács, and "
                                "the BraiLab, which speaks, for the blind. BASIC, a Z80 and a cassette recorder.",
                                "Lukács",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr const char* kLaterVideo = "discrete logic, 64x32 characters, black and white";
    static constexpr emu::ModelParts kParts[] = {
        {"homelab2", "Zilog Z80, 4 MHz", "the Z80 itself, 40x25 characters or 320x200 dots, black and white", "beeper",
         "16K or 32K", "cassette"},
        {"homelab3", "Zilog Z80, 3 MHz", kLaterVideo, "beeper", "16K or 48K", "cassette"},
        {"homelab4", "Zilog Z80, 3 MHz", kLaterVideo, "beeper", "16K or 48K", "cassette"},
        {"brailab4", "Zilog Z80, 3 MHz", kLaterVideo, "beeper, Philips MEA 8000 speech", "16K or 48K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The HomeLab 2 was also sold as the Aircomp-16. The later ones have a wider screen, and their "
                      "programs don't run on it.",
                      "homelab4",
                      {{"homelab2", "HomeLab 2"},
                       {"homelab3", "HomeLab 3"},
                       {"homelab4", "HomeLab 4"},
                       {"brailab4", "BraiLab 4"}});
      schema.add_enum("ram", "Memory", "What the board has places for: 32K in the HomeLab 2, 48K in the others.",
                      "full", {{"16", "16K"}, {"full", "All of it"}});
      schema.add_enum("characters", "Characters",
                      "The character ROM. Some owners programmed their own: the other four were found in machines.",
                      "standard",
                      {{"standard", "The model's"}, {"1", "ROM 1"}, {"2", "ROM 2"}, {"3", "ROM 3"}, {"4", "ROM 4"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM's waits are cut short while a tape plays; the memory loaded is identical. Off, a tape "
                      "loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::string(model == "homelab2" ? "16" : "full")}};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("colour", "Screen", "The colour of the monitor's phosphor.", "white",
                      {{"white", "White"}, {"green", "Green"}, {"amber", "Amber"}});
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("speech_volume", "Speech volume", "The BraiLab's voice.", 100, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal as the machine reads it.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = homelab::firmware_list();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return homelab::keyboard_bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return params.sync_settings.get_string("model") == "homelab2" ? homelab::make_homelab2(params)
                                                                  : homelab::make_homelab3(params);
  }
};

} // namespace

const emu::CoreFactory& homelab_factory() {
  static const HomelabFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
