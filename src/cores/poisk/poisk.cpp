// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/poisk/poisk.h"

#include "cores/poisk/keyboard.h"
#include "cores/poisk/machines.h"
#include "cores/shared/matrix_keyboard.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores {
namespace poisk {

std::vector<devices::TapeBlock> no_other_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Poisk's and the MS 1502's tapes are WAV or CSW recordings");
}

std::vector<std::uint8_t> load_firmware(const emu::CoreCreateParams& params, const std::string& id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != bytes) {
    throw std::runtime_error("This machine needs its firmware (" + id + "): see the firmware manager.");
  }
  return *std::move(data);
}

} // namespace poisk

namespace {

using namespace vitrine::emu;

class PoiskFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"poisk",
                                "",
                                "Poisk",
                                "Poisk",
                                "Sergey Svishchev, Vitrine contributors",
                                "Two Soviet home computers that run a PC's programs: the Poisk of Kiev, which draws a "
                                "CGA's text itself, and the "
                                "Elektronika MS 1502 of Kiev's NPO Mikroprotsessor.",
                                "Elektronmash",
                                1989};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"poisk1", "KR1810VM88 (Intel 8088), 5 MHz", "Its own: 640x200, 320x200 in 4 colours", "Loudspeaker",
         "128K to 640K, 32K video", "5.25\" floppy disk (KR1818VG93, a WD1793), cassette"},
        {"ms1502", "KR1810VM88 (Intel 8088), 5.33 MHz", "KR1809VG6 (Motorola 6845), as IBM's CGA", "Loudspeaker",
         "96K or 608K, 32K video", "5.25\" floppy disk (KR1818VG93, a WD1793), cassette, cartridge"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "poisk1",
                      {{"poisk1", "Poisk"}, {"ms1502", "Elektronika MS 1502"}});
      schema
          .add_enum("rom_poisk", "ROM", "The versions of 1991 have the later keyboard.", "1991",
                    {{"1991", "1991"}, {"1991-2", "1991, second"}})
          .for_models({"poisk1"});
      schema
          .add_enum(
              "disk_rom", "Disk ROM", "The disk card's.", "3.02",
              {{"b504", "The maker's (B504)"}, {"3.02", "3.02 (Moscow, 1991)"}, {"3.04", "3.04 (V. Rusakov, 1992)"}})
          .for_models({"poisk1"});
      schema
          .add_enum("test_cartridge", "Test cartridge", "One of the maker's own, which starts instead of a disk.",
                    "none", {{"none", "None"}, {"ram", "Memory"}, {"io", "Input and output"}, {"board", "Main board"}})
          .for_models({"poisk1"});
      schema
          .add_enum("rom_ms1502", "ROM", "5.33 starts a disk by itself; the maker's own do when @ is typed.", "5.33",
                    {{"5.0", "5.0 (5 October 1989)"},
                     {"5.2", "5.2 (22 March 1991)"},
                     {"5.21", "5.21 (12 October 1992)"},
                     {"5.31", "5.31 (12 October 1992)"},
                     {"5.33", "5.33 (1 August 1993)"}})
          .for_models({"ms1502"});
      schema.add_bool("basic_cartridge", "BASIC cartridge", "It starts when no disk does.", true)
          .for_models({"ms1502"});
      schema
          .add_enum("ram_poisk", "RAM", "128K is on the main board; the rest is on cards.", "512",
                    {{"128", "128K"}, {"512", "512K"}, {"640", "640K"}})
          .for_models({"poisk1"});
      schema
          .add_enum("ram_ms1502", "RAM", "96K is on the main board; the rest is on a card.", "608",
                    {{"96", "96K"}, {"608", "608K"}})
          .for_models({"ms1502"});
      schema.add_enum("drives", "Disk drives", "Both are of 80 tracks, as the machines had, or of a PC's 40.", "720",
                      {{"720", "80 tracks (720K)"}, {"360", "40 tracks (360K)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The machine's loudspeaker.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      struct File {
        const char* id;
        const char* description;
        std::size_t bytes;
        bool required;
        const char* sha1;
      };
      static constexpr File kFiles[] = {
          {"poisk.bios-1991", "Poisk: ROM of 1991", 0x2000, true, "de202e1f7422d585a1385a002a4fcf9d756236e5"},
          {"poisk.bios-1991-2", "Poisk: ROM of 1991, second", 0x2000, false,
           "3e477962be3cea09662cb2e3ad9966ad01c7455d"},
          {"poisk.disk-3.02", "Poisk: disk card ROM 3.02 (Moscow, 1991)", 0x800, true,
           "50876fe4f5f4f32a242faa70f9154574cd315ec4"},
          {"poisk.disk-b504", "Poisk: disk card ROM, the maker's (B504)", 0x800, false,
           "95117c40fd9f624fee08ccf37f615b16ff249688"},
          {"poisk.disk-3.04", "Poisk: disk card ROM 3.04 (V. Rusakov, 1992)", 0x800, false,
           "9fe7e0ab2242e50394d1162cf1a619b6f2994bfb"},
          {"poisk.test-ram", "Poisk: memory test cartridge", 0x2000, false, "ce2554eae8f0d2b6d482890dd198cf7e2d29c655"},
          {"poisk.test-io", "Poisk: input and output test cartridge", 0x2000, false,
           "7267970ee27e3ea1d972bee8e74b17bac1051619"},
          {"poisk.test-board", "Poisk: main board test cartridge", 0x2000, false,
           "f2d1a6c90e4708bcc56186b2fb906fa852667084"},
          {"poisk.ms1502-5.2", "MS 1502: ROM 5.2 (22 March 1991)", 0x4000, false,
           "8a4d556473b5e0e59b05fab77c79c29f4d562412"},
          {"poisk.ms1502-characters", "MS 1502: characters", 0x2000, false, "6766d275467672436e91ac2997ac6b77700eba1e"},
          {"poisk.ms1502-basic", "MS 1502: BASIC cartridge", 0x8000, false, "003f872e12f00800e22ab6bbc009d36bfde67b9d"},
          {"poisk.ms1502-5.0", "MS 1502: ROM 5.0 (5 October 1989)", 0x4000, false,
           "16a304e8de69ec4d8b92acda6bf28454c361a24f"},
          {"poisk.ms1502-5.21", "MS 1502: ROM 5.21 (12 October 1992)", 0x4000, false,
           "04b0b09e0b86d9648a83352cc1590eb8963833e0"},
          {"poisk.ms1502-5.31", "MS 1502: ROM 5.31 (12 October 1992)", 0x4000, false,
           "6f38977c22f9cc6c2bc6f6e53edc4048ca6b6721"},
          {"poisk.ms1502-5.33-low", "MS 1502: ROM 5.33 (1 August 1993), first half", 0x2000, false,
           "81da44eec2e52cf04b1fc7053502270f51270590"},
          {"poisk.ms1502-5.33-high", "MS 1502: ROM 5.33 (1 August 1993), second half", 0x2000, false,
           "d6f6d7cc2183abc77fbd9cd59132de5766f7c458"},
      };
      std::vector<FirmwareRequirement> list;
      for (const File& file : kFiles) {
        list.push_back({file.id, file.description, file.required, {{file.sha1, file.bytes, file.description}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(poisk::ms1502_keys());
    bindings.merge(MatrixKeyboard::bindings(poisk::poisk_keys()));
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return params.sync_settings.get_string("model") == "ms1502" ? poisk::make_ms1502(params)
                                                                : poisk::make_poisk1(params);
  }
};

} // namespace

const emu::CoreFactory& poisk_factory() {
  static const PoiskFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
