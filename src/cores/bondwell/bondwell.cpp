// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bondwell/bondwell.h"

#include "cores/bondwell/bondwell14.h"
#include "cores/bondwell/bondwell2.h"
#include "cores/bondwell/keyboard14.h"
#include "cores/bondwell/keyboard2.h"
#include "cores/cpm/mono_screen.h"

#include <map>
#include <span>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "bw14",
               {{"bw2", "Bondwell 2"}, {"bw12", "Bondwell 12"}, {"bw14", "Bondwell 14"}});
    s.add_enum("rom", "Bondwell 2 ROM", "The version of the Bondwell 2's start-up ROM.", "2.0",
               {{"2.0", "2.0"}, {"1.2", "1.2"}});
    s.add_enum("characters", "Characters", "The character ROM of the 12 and the 14. The German one has ä, ö, ü and ß.",
               "international", {{"international", "International"}, {"german", "German"}});
    s.add_enum("printer", "Printer", "What it prints is kept in a file.", "parallel",
               {{"none", "None"}, {"parallel", "Parallel port"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Amber");
    s.add_int("sound_volume", "Sound", "The volume of the loudspeaker.", 60, 0, 100);
    return s;
  }();
  return schema;
}

class BondwellFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto model = [](const char* id, const char* name, const char* description) {
      return MachinePreset{id, name, description, {{"model", SettingValue(std::string(id))}}};
    };
    return {model("bw2", "Bondwell 2", "A laptop with an LCD of 80 columns and a 3.5-inch drive, for CP/M 2.2."),
            model("bw12", "Bondwell 12", "64K, an amber screen of 80 columns and two drives of 180K, for CP/M 2.2."),
            model("bw14", "Bondwell 14", "The 12 with 128K and two drives of 360K, for CP/M Plus.")};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"bondwell",
                                "Bondwell",
                                "Bondwell",
                                "Bondwell",
                                "Vitrine contributors",
                                "Bondwell's portable computers for CP/M: the 12 and the 14, with an amber screen, two "
                                "disk drives and a converter that lets them speak, and the 2, a laptop.",
                                "Bondwell",
                                1984};
    return kInfo;
  }
  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == "bw2"; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Light : emu::LcdDots::None;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"bw2", "Zilog Z80A, 4 MHz", "LCD of 640 by 200 dots (OKI MSM6255)", "None", "64K",
         "3.5-inch disk drives, 360K (WD2797)"},
        {"bw12", "Zilog Z80A, 4 MHz", "80 columns by 25 (Motorola 6845)", "8-bit converter (Motorola MC1408)", "64K",
         "Two 5.25-inch disk drives, 180K (NEC uPD765A)"},
        {"bw14", "Zilog Z80A, 4 MHz", "80 columns by 25 (Motorola 6845)", "8-bit converter (Motorola MC1408)", "128K",
         "Two 5.25-inch disk drives, 360K (NEC uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"bondwell.14.rom",
         "Bondwell 12 and 14 start-up ROM",
         true,
         {{"eefe5ad6b1ef77a1caf0af743b74de5fa1c4c19d", 4096, "bw14boot.ic41", S::Ideal}}},
        {"bondwell.14.font",
         "Bondwell 12 and 14 character ROM",
         true,
         {{"50132b759a6d84c22c387c39c0f57535cd380411", 4096, "bw14char.ic1", S::Ideal}}},
        {"bondwell.14.font.german",
         "Bondwell 14 character ROM, German",
         false,
         {{"5a0b2f47c66fe8db6f58d348ac29074a4db51258", 4096, "gcrd.bin", S::Ideal}}},
        {"bondwell.2.rom",
         "Bondwell 2 start-up ROM 2.0",
         false,
         {{"a3e2ba4edd50ff8424bb0675bdbb3b9f13c04c9d", 4096, "bw2-20.ic8", S::Ideal}}},
        {"bondwell.2.rom12",
         "Bondwell 2 start-up ROM 1.2",
         false,
         {{"430b232631eee9b715151b8d191b7eb9449ac513", 4096, "bw2-12.ic8", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == "bw2") {
      return bondwell::make_bondwell_2(params);
    }
    return bondwell::make_bondwell_14(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto bindings = bondwell::Keyboard14::bindings();
    bindings.merge(MatrixKeyboard::bindings(bondwell::keyboard2_rows()));
    return bindings;
  }
};

} // namespace

const CoreFactory& bondwell_factory() {
  static const BondwellFactory factory;
  return factory;
}

} // namespace vitrine::cores
