// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ut88/ut88.h"

#include "cores/ut88/keyboard.h"
#include "cores/ut88/led_board.h"
#include "cores/ut88/models.h"
#include "cores/ut88/text_machine.h"

#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr const char* kUt88 = "ut-88";
constexpr const char* kFirstModule = "ut-88-board";
constexpr const char* kMicro80 = "micro-80";
constexpr const char* kRadio99 = "radio-99dm";
constexpr const char* kKristall2 = "kristall-2";

class Ut88Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ut88",
                                "",
                                "UT-88 and Micro-80",
                                "UT-88 and Micro-80",
                                "Vitrine contributors",
                                "The Micro-80 and UT-88, computers that Soviet magazines published for their readers to "
                                "build: an 8080, a page of characters, a monitor in ROM and a tape recorder.",
                                "USSR",
                                1983};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == kFirstModule; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 2 MHz", "discrete logic, 64x32 characters, monochrome",
         "one bit, the tape output", "64K", "cassette"},
        {kUt88, "Soviet KR580VM80A (an Intel 8080), 1.78 MHz", "discrete logic, 64x28 characters, monochrome", "",
         "58K and a quasi-disk of up to 256K", ""},
        {kFirstModule, "Soviet KR580VM80A (an Intel 8080), 1.78 MHz", "six seven-segment digits, LED", "", "1K", ""},
        {kMicro80, "", "", "", "62K and a quasi-disk of up to 512K", "cassette, ROM disk"},
        {kRadio99, "", "", "one-bit speaker", "", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The UT-88 with its display module or its first module alone, the Micro-80, or a later machine "
                      "after the Micro-80.",
                      kUt88,
                      {{kUt88, "UT-88"},
                       {kFirstModule, "UT-88 first module"},
                       {kMicro80, "Micro-80"},
                       {kRadio99, "Radio-99DM"},
                       {kKristall2, "Kristall-2"}});
      std::vector<SettingOption> monitors;
      for (const ut88::Monitor& monitor : ut88::monitors()) {
        monitors.push_back({monitor.id, monitor.label});
      }
      schema.add_enum("monitor", "Monitor",
                      "The program in the ROM. The Micro-80's later one has the ROM disk's command.", "f",
                      std::move(monitors));
      for (const ut88::Monitor& monitor : ut88::monitors()) {
        schema.option_models("monitor", monitor.id, {monitor.model});
      }
      schema.add_enum("quasi_disk", "Quasi-disk",
                      "A memory reached through the stack, which CP/M uses as its disk.", "256",
                      {{"0", "None"}, {"64", "64K"}, {"128", "128K"}, {"192", "192K"}, {"256", "256K"}, {"512", "512K"}})
          .for_models({kUt88, kMicro80})
          .option_models("quasi_disk", "512", {kMicro80});
      schema.add_enum("picture_memory", "Picture memory",
                      "2K as published, or a second memory for the inversion bits as the Micro-80 has, which the UT-88's "
                      "own operating system expects.",
                      "2", {{"2", "2K"}, {"4", "4K"}})
          .for_models({kUt88});
      schema.add_enum("characters", "Characters",
                      "The half of the character ROM in use: Latin and Cyrillic capitals, or the second set.", "first",
                      {{"first", "First set"}, {"second", "Second set"}})
          .for_models({kUt88, kMicro80, kRadio99});
      schema.add_bool("seconds", "Clock interrupt",
                      "The first module's interrupt every second. A program must put its handler at 0038; those that "
                      "don't stop when it comes.",
                      false)
          .for_models({kUt88});
      schema.add_bool("calculator", "Calculator ROM", "2K of floating-point routines at 0800.", false)
          .for_models({kFirstModule});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume",
                     "The sound programs make at the tape output, and the Radio-99DM's speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return ut88::firmware_list(); }

  std::vector<std::string> per_model_sync_keys() const override { return {"monitor"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"monitor", std::string(ut88::find_monitor(model, {}).id)}};
  }

  std::map<std::string, std::string> default_bindings() const override {
    // The first module's keys are some of the keyboard's, with the number pad's for its digits as well.
    auto bindings = ut88::Keyboard::bindings();
    for (const auto& [control, host] : ut88::HexKeypad::bindings()) {
      bindings[control] = host;
    }
    bindings["ROM Switch"] = "PageDown";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == kFirstModule) {
      return ut88::make_led_board(params);
    }
    return ut88::make_text_machine(params);
  }
};

} // namespace

const emu::CoreFactory& ut88_factory() {
  static const Ut88Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
