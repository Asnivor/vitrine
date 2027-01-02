// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Amiga core: Vitrine's contract (controls, media, savestates, debugging) around vAmiga's emulation, which
// machine.h wraps. The chips, their timing and the drives are vAmiga's; see docs/amiga.md.

#include "cores/amiga/amiga_core.h"

#include "common/compress.h"
#include "common/hash.h"
#include "cores/amiga/amiga_keyboard.h"
#include "cores/amiga/amiga_media.h"
#include "cores/amiga/machine.h"
#include "cores/amiga/whdload.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace emu;
using amiga::Machine;
using amiga::MachineConfig;
using amiga::Model;

constexpr int kDriveCount = 4;
constexpr std::uint32_t kAddressSpace = 0x1000000; // the 68000's 24-bit bus

// ---- Firmware --------------------------------------------------------------------------------------------------
//
// The Kickstart ROMs, as MAME's sets have them (SHA-1s from MAME's amiga.cpp). The A500, A2000, A500 Plus and A600
// share the files; each model has its usual default.

struct Kickstart {
  const char* setting;
  const char* firmware_id;
  const char* description;
  const char* sha1;
  std::uint64_t size;
  const char* label;
  // The AGA machines' 32-bit ROMs are two 16-bit chips (MAME's sets have them as halves, each byte-swapped): their
  // ids and SHA-1s, or nullptr. The whole image (`sha1`) is taken first.
  const char* hi_id;
  const char* hi_sha1;
  const char* lo_id;
  const char* lo_sha1;
  const char* chips; // the halves' part numbers, for the firmware list
  bool own_model;    // for one model only (the AGA machines' and the A3000's; the others share theirs)
};

constexpr std::array kKickstarts = {
    Kickstart{"1.2", "amiga.kick12", "Kickstart 1.2 (33.180)", "11f9e62cf299f72184835b7b2a70a16333fc0d88", 262144,
              "315093-01", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"1.3", "amiga.kick13", "Kickstart 1.3 (34.5)", "891e9a547772fe0c6c19b610baf8bc4ea7fcb785", 262144,
              "315093-02", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"2.04", "amiga.kick204", "Kickstart 2.04 (37.175)", "c5839f5cb98a7a8947065c3ed2f14f5f42e334a1", 524288,
              "390979-01", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"2.05-299", "amiga.kick205_299", "Kickstart 2.05 (37.299)", "87508de834dc7eb47359cede72d2e3c8a2e5d8db",
              524288, "391388-01", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"2.05-300", "amiga.kick205_300", "Kickstart 2.05 (37.300)", "f72d89148dac39c696e30b10859ebc859226637b",
              524288, "391304-01", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"2.05-350", "amiga.kick205_350", "Kickstart 2.05 (37.350)", "02843c4253bbd29aba535b0aa3bd9a85034ecde4",
              524288, "391304-02", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"3.1", "amiga.kick31", "Kickstart 3.1 (40.63)", "3b7f1493b27e212830f989f26ca76c02049f09ca", 524288,
              "kick40063", nullptr, nullptr, nullptr, nullptr, nullptr, false},
    Kickstart{"3.0-a1200", "amiga.kick30_a1200", "Kickstart 3.0 (39.106), A1200",
              "70033828182fffc7ed106e5373a8b89dda76faa5", 524288, "kick39106.A1200", "amiga.kick30_a1200_hi",
              "999eb81c65dfd07a71ee19315d99c7eb858ab186", "amiga.kick30_a1200_lo",
              "3341108d3a402882b5ef9d3b242cbf3c8ab1a3e9", "391523-01 (U6A), 391524-01 (U6B)", true},
    Kickstart{"3.1-a1200", "amiga.kick31_a1200", "Kickstart 3.1 (40.68), A1200",
              "e21545723fe8374e91342617604f1b3d703094f1", 524288, "kick40068.A1200", "amiga.kick31_a1200_hi",
              "b8800f5f909298109ea69690b1b8523fa22ddb37", "amiga.kick31_a1200_lo",
              "90e331be1970b0e53f53a9b0390b51b59b3869c2", "391773-01 (U6A), 391774-01 (U6B)", true},
    Kickstart{"3.0-a4000", "amiga.kick30_a4000", "Kickstart 3.0 (39.106), A4000",
              "f0b4e9e29e12218c2d5bd7020e4e785297d91fd7", 524288, "kick39106.A4000", "amiga.kick30_a4000_hi",
              "196e9f3f9cad934e181c07da33083b1f0a3c702f", "amiga.kick30_a4000_lo",
              "42fbed3453d1f11ccbde89a9826f2d1175cca5cc", "391513-02 (U175), 391514-02 (U176)", true},
    Kickstart{"3.1-a4000", "amiga.kick31_a4000", "Kickstart 3.1 (40.68), A4000",
              "5fe04842d04a489720f0f4bb0e46948199406f49", 524288, "kick40068.A4000", "amiga.kick31_a4000_hi",
              "24e52b5efc02049517387ab7b1a1475fc540350e", "amiga.kick31_a4000_lo",
              "313c7cbda5779e56f19a41d34e760f517626d882", "kick40068 (U175, U176)", true},
    // The A3000's boot ROM only starts a Kickstart from disk ("SuperKickstart"): the hard disk's DEVS:Kickstart, or the
    // SuperKickstart floppy.
    Kickstart{"1.4-a3000", "amiga.kick14_a3000", "Boot ROM 1.4 (36.16), A3000: Kickstart from a disk",
              "f76316bf36dff14b20fa349ed02e4b11dd932b07", 524288, "390629-02, 390630-02", "amiga.kick14_a3000_hi",
              "d1713d7f31474a5948e6d488e33686061cf3d1e2", "amiga.kick14_a3000_lo",
              "c05c9c52d014c66f9019152b3f2a2adc2c678794", "390629-02 (U182), 390630-02 (U183)", true},
    Kickstart{"2.04-a3000", "amiga.kick204_a3000", "Kickstart 2.04 (37.175), A3000",
              "d82ebb59afc53540ddf2d7187ecf239b7ea91590", 524288, "390629-03, 390630-03", "amiga.kick204_a3000_hi",
              "83bab8e95d378b55b0c6ae6561385a96f638598f", "amiga.kick204_a3000_lo",
              "48f14b31279da6757848df6feb5318818f8f576c", "390629-03 (U182), 390630-03 (U183)", true},
    Kickstart{"3.1-a3000", "amiga.kick31_a3000", "Kickstart 3.1 (40.68), A3000",
              "f8e210d72b4c4853e0c9b85d223ba20e3d1b36ee", 524288, "kick40068.A3000", "amiga.kick31_a3000_hi",
              "6763a2258ec493f7408cf663110dae9a17803ad1", "amiga.kick31_a3000_lo",
              "5f02e97b48ebbba87d516a56b0400c6fc3434d8d", "kick31 (U182, U183)", true},
    Kickstart{"cd32", "amiga.cd32", "Kickstart 3.1 (40.60) and the CD32 ROM",
              "06807db3181637455f4d46582d9972afec8956d9", 1048576, "391640-03", nullptr, nullptr, nullptr, nullptr,
              nullptr, true},
};

// An AGA ROM from its two chips: each 16-bit half byte-swapped, as MAME's sets keep them (ROM_LOAD32_WORD_SWAP), the
// high half's words first in each 32-bit long.
std::vector<std::uint8_t> combine_rom(std::span<const std::uint8_t> hi, std::span<const std::uint8_t> lo) {
  std::vector<std::uint8_t> rom;
  rom.reserve(hi.size() + lo.size());
  for (std::size_t at = 0; at + 1 < hi.size() && at + 1 < lo.size(); at += 2) {
    rom.insert(rom.end(), {hi[at + 1], hi[at], lo[at + 1], lo[at]});
  }
  return rom;
}

// The Kickstart's image: the whole file, else its two chips together.
std::optional<std::vector<std::uint8_t>> load_kickstart(const Kickstart& kickstart, const FirmwareProvider& firmware) {
  if (!firmware) {
    return std::nullopt;
  }
  if (auto rom = firmware(kickstart.firmware_id)) {
    return rom;
  }
  if (kickstart.hi_id != nullptr) {
    const auto hi = firmware(kickstart.hi_id);
    const auto lo = firmware(kickstart.lo_id);
    if (hi && lo) {
      return combine_rom(*hi, *lo);
    }
  }
  return std::nullopt;
}

// The CDTV's extended ROM (cdtv.device 35.9, at 0xF00000): the whole image, or its two chips, 391008-01 on the
// even bytes and 391009-01 on the odd (MAME's ROM_LOAD16_BYTE).
constexpr const char* kCdtvRomId = "amiga.cdtv";
constexpr const char* kCdtvRomSha1 = "7ba40ffa17e500ed9fed041f3424bd81d9c907be";
constexpr const char* kCdtvHiId = "amiga.cdtv_hi";
constexpr const char* kCdtvHiSha1 = "277a1778924496353ffe56be68063d2a334360e4";
constexpr const char* kCdtvLoId = "amiga.cdtv_lo";
constexpr const char* kCdtvLoSha1 = "41b06d1679c6e6933c3378b7626025f7641ebc5c";

// The A570 CD drive's ROM: the CDTV's extended ROM 2.30 (cdtv.device 35.14, with the A570's own a690 module), the
// whole image or the CDTV's two 2.30 chips.
// The Action Replay's ROMs (TOSEC's dumps).
struct Cartridge {
  const char* setting;
  const char* name;
  const char* firmware_id;
  std::vector<KnownDump> dumps;
};

const std::array<Cartridge, 2>& cartridges() {
  static const std::array<Cartridge, 2> kCartridges = {{
      {"ar3",
       "Action Replay MK III",
       "amiga.action_replay3",
       {{"0439d6ccc2a0e5c2e83fcf2389dc4d4a440a4c62", 262144, "3.17"},
        {"3209f58954b73c1b9ab708fd581573d76027d26a", 262144, "3.09"}}},
      {"ar2",
       "Action Replay MK II",
       "amiga.action_replay2",
       {{"14b1f5a69efb6f4e2331970e6ca0f33c0f04ac91", 131072, "2.14"},
        {"76c2900457badf22b742f0af48b78937e8b67694", 131072, "2.12"},
        {"9df22b1d3285b522c223697c83d144d04e961a4a", 131072, "2.05"}}},
  }};
  return kCartridges;
}

constexpr const char* kA570RomId = "amiga.a570";
constexpr const char* kA570RomSha1 = "ed7e461d1fff3cda321631ae42b80e3cd4fa5ebb";
constexpr const char* kA570HiId = "amiga.a570_hi";
constexpr const char* kA570HiSha1 = "549460542269e41036018402e1f6b855fd89092b";
constexpr const char* kA570LoId = "amiga.a570_lo";
constexpr const char* kA570LoSha1 = "03df800f032046fd892f6e7eec08b76d33981e8c";

std::optional<std::vector<std::uint8_t>> load_extended_rom(const FirmwareProvider& firmware, const char* rom_id,
                                                           const char* hi_id, const char* lo_id) {
  if (!firmware) {
    return std::nullopt;
  }
  if (auto rom = firmware(rom_id)) {
    return rom;
  }
  const auto hi = firmware(hi_id);
  const auto lo = firmware(lo_id);
  if (!hi || !lo) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> rom;
  rom.reserve(hi->size() + lo->size());
  for (std::size_t at = 0; at < hi->size() && at < lo->size(); ++at) {
    rom.push_back((*hi)[at]);
    rom.push_back((*lo)[at]);
  }
  return rom;
}

// The A1000's boot ROM (MAME's 252179-01 on the even bytes, 252180-01 on the odd), which loads Kickstart from a disk
// into the writable control store; vAmiga also knows the 8 KB dump of its program.
constexpr const char* kA1000BootId = "amiga.a1000_boot";
constexpr const char* kA1000BootSha1 = "ba93b8b85ca0d83a68225cc33b95050d72d2fdd7";
constexpr const char* kA1000Boot8kSha1 = "c87f9fada4ee4e69f3cca0c36193be822b9f5fe6";
constexpr const char* kA1000BootHiId = "amiga.a1000_boot_hi";
constexpr const char* kA1000BootHiSha1 = "2155b4887f064c5e01e0a2ebb4a0cc2a3e88d9e8";
constexpr const char* kA1000BootLoId = "amiga.a1000_boot_lo";
constexpr const char* kA1000BootLoSha1 = "2c307d02f10ad332a479b50767fd0463efc2844b";

// WHDLoad packs (see whdload.h): WHDLoad itself and the relocation tables its Kickstart emulation needs beside an
// image (Devs:Kickstarts), the user's own files like the ROMs. WHDLoad is from WHDLoad_usr.lha (whdload.de), the
// tables from Aminet's util/boot/skick346.lha. Another WHDLoad version can be chosen as an override.
struct WhdloadFile {
  const char* firmware_id;
  const char* description;
  const char* sha1;
  std::uint64_t size;
  const char* label;
  const char* name; // in Devs:Kickstarts; empty for WHDLoad itself
};

constexpr std::array kWhdloadFiles = {
    WhdloadFile{"amiga.whdload", "WHDLoad (C/WHDLoad), for WHDLoad packs", "72a7099df38d6decef6d7daab8f06fe8ab438d1f",
                162674, "WHDLoad 20.1", ""},
    WhdloadFile{"amiga.whdload_rtb12", "Kickstart 1.2 relocation table for WHDLoad (skick346)",
                "1d1c557f4a0f5ea88aeb96d68b09f41990340f70", 3882, "kick33180.A500.RTB", "kick33180.A500.RTB"},
    WhdloadFile{"amiga.whdload_rtb13", "Kickstart 1.3 relocation table for WHDLoad (skick346)",
                "209c109855f94c935439b60950d049527d2f2484", 4020, "kick34005.A500.RTB", "kick34005.A500.RTB"},
    WhdloadFile{"amiga.whdload_rtb31", "Kickstart 3.1 relocation table for WHDLoad (skick346)",
                "ca2d6e1e2b4883929447a05e29418533723a419c", 5000, "kick40063.A600.RTB", "kick40063.A600.RTB"},
    WhdloadFile{"amiga.whdload_rtb31_a1200", "Kickstart 3.1 (A1200) relocation table for WHDLoad (skick346)",
                "1ad1b55e7226bd5cd66def8370a69f19244da796", 5008, "kick40068.A1200.RTB", "kick40068.A1200.RTB"},
};

// The Kickstart images WHDLoad's Kickstart emulation loads, by the names it looks for.
constexpr std::array<std::pair<const char*, const char*>, 4> kWhdloadKickstarts = {{
    {"amiga.kick12", "kick33180.A500"},
    {"amiga.kick13", "kick34005.A500"},
    {"amiga.kick31", "kick40063.A600"},
    {"amiga.kick31_a1200", "kick40068.A1200"},
}};

std::span<const FirmwareRequirement> amiga_firmware() {
  static const std::vector<FirmwareRequirement> kFirmware = [] {
    std::vector<FirmwareRequirement> list;
    for (const Kickstart& kickstart : kKickstarts) {
      list.push_back(
          {kickstart.firmware_id, kickstart.description, false, {{kickstart.sha1, kickstart.size, kickstart.label}}});
      if (kickstart.hi_id != nullptr) {
        // or its two chips
        list.push_back({kickstart.hi_id,
                        std::string(kickstart.description) + ", high chip",
                        false,
                        {{kickstart.hi_sha1, kickstart.size / 2, kickstart.chips}}});
        list.push_back({kickstart.lo_id,
                        std::string(kickstart.description) + ", low chip",
                        false,
                        {{kickstart.lo_sha1, kickstart.size / 2, kickstart.chips}}});
      }
    }
    list.push_back({kCdtvRomId,
                    "CDTV extended ROM 1.0 (cdtv.device 35.9)",
                    false,
                    {{kCdtvRomSha1, 262144, "391008-01, 391009-01"}}});
    list.push_back({kCdtvHiId, "CDTV extended ROM 1.0, even bytes", false, {{kCdtvHiSha1, 131072, "391008-01"}}});
    list.push_back({kCdtvLoId, "CDTV extended ROM 1.0, odd bytes", false, {{kCdtvLoSha1, 131072, "391009-01"}}});
    list.push_back({kA570RomId,
                    "A570 CD drive ROM (CDTV extended ROM 2.30)",
                    false,
                    {{kA570RomSha1, 262144, "CDTV extended ROM 2.30"}}});
    list.push_back({kA570HiId, "A570 CD drive ROM 2.30, even bytes", false, {{kA570HiSha1, 131072, "2.30 U34"}}});
    list.push_back({kA570LoId, "A570 CD drive ROM 2.30, odd bytes", false, {{kA570LoSha1, 131072, "2.30 U35"}}});
    list.push_back({kA1000BootId,
                    "Amiga 1000 boot ROM",
                    false,
                    {{kA1000BootSha1, 65536, "252179-01, 252180-01"}, {kA1000Boot8kSha1, 8192, "8 KB dump"}}});
    list.push_back(
        {kA1000BootHiId, "Amiga 1000 boot ROM, even bytes", false, {{kA1000BootHiSha1, 32768, "252179-01"}}});
    list.push_back({kA1000BootLoId, "Amiga 1000 boot ROM, odd bytes", false, {{kA1000BootLoSha1, 32768, "252180-01"}}});
    for (const Cartridge& cartridge : cartridges()) {
      list.push_back({cartridge.firmware_id, std::string(cartridge.name) + " ROM", false, cartridge.dumps});
    }
    for (const WhdloadFile& file : kWhdloadFiles) {
      list.push_back({file.firmware_id, file.description, false, {{file.sha1, file.size, file.label}}});
    }
    return list;
  }();
  return kFirmware;
}

struct ModelInfo {
  const char* setting;
  const char* name;
  Model model;
  const char* default_kickstart;
  int chip_ram_kb;
  int slow_ram_kb;
};

constexpr std::array kModels = {
    ModelInfo{"a500", "Amiga 500", Model::A500, "1.3", 512, 512},
    ModelInfo{"a1000", "Amiga 1000", Model::A1000, "1.3", 512, 0},
    ModelInfo{"a500plus", "Amiga 500 Plus", Model::A500Plus, "2.04", 1024, 0},
    ModelInfo{"a600", "Amiga 600", Model::A600, "2.05-350", 1024, 0},
    ModelInfo{"a2000", "Amiga 2000", Model::A2000, "1.3", 512, 512},
    ModelInfo{"a1200", "Amiga 1200", Model::A1200, "3.1-a1200", 2048, 0},
    ModelInfo{"a4000", "Amiga 4000", Model::A4000, "3.1-a4000", 2048, 0},
    ModelInfo{"a3000", "Amiga 3000", Model::A3000, "2.04-a3000", 2048, 0},
    ModelInfo{"a3000t", "Amiga 3000T", Model::A3000, "2.04-a3000", 2048, 0}, // the A3000 in a tower
    ModelInfo{"cd32", "Amiga CD32", Model::CD32, "cd32", 2048, 0},
    ModelInfo{"cdtv", "Commodore CDTV", Model::CDTV, "1.3", 1024, 0},
};

const ModelInfo& model_info(std::string_view setting) {
  for (const ModelInfo& info : kModels) {
    if (setting == info.setting) {
      return info;
    }
  }
  return kModels[0];
}

// "YYYY-MM-DD HH:MM:SS" (1978 to 2077, the years the clock chip and AmigaOS's battclock.resource keep) as seconds
// since 1970, UTC; nothing if it isn't one.
std::optional<std::int64_t> parse_rtc_start(std::string_view text) {
  if (text.size() != 19 || text[4] != '-' || text[7] != '-' || text[10] != ' ' || text[13] != ':' || text[16] != ':') {
    return std::nullopt;
  }
  for (std::size_t index = 0; index < text.size(); ++index) {
    const bool separator = index == 4 || index == 7 || index == 10 || index == 13 || index == 16;
    if (!separator && (text[index] < '0' || text[index] > '9')) {
      return std::nullopt;
    }
  }
  const auto number = [&](std::size_t at, std::size_t digits) {
    int value = 0;
    for (std::size_t index = 0; index < digits; ++index) {
      value = value * 10 + (text[at + index] - '0');
    }
    return value;
  };
  const int year = number(0, 4);
  const int hours = number(11, 2);
  const int minutes = number(14, 2);
  const int seconds = number(17, 2);
  const std::chrono::year_month_day date{std::chrono::year{year},
                                         std::chrono::month{static_cast<unsigned>(number(5, 2))},
                                         std::chrono::day{static_cast<unsigned>(number(8, 2))}};
  if (!date.ok() || year < 1978 || year > 2077 || hours > 23 || minutes > 59 || seconds > 59) {
    return std::nullopt;
  }
  const auto days = std::chrono::sys_days(date).time_since_epoch().count();
  return static_cast<std::int64_t>(days) * 86400 + hours * 3600 + minutes * 60 + seconds;
}

const Kickstart& kickstart_for(std::string_view setting) {
  for (const Kickstart& kickstart : kKickstarts) {
    if (setting == kickstart.setting) {
      return kickstart;
    }
  }
  throw std::runtime_error("Unknown Kickstart version: " + std::string(setting));
}

// ---- The core --------------------------------------------------------------------------------------------------

class AmigaCore final : public Core,
                        private MediaBay,
                        private DriveActivity,
                        private DriveLight,
                        private MemoryDomains,
                        private OnScreenKeyboard,
                        private Debuggable,
                        private Disassembler,
                        private Tracer,
                        private ExecHooks,
                        private SaveRam {
public:
  explicit AmigaCore(const CoreCreateParams& params) {
    const SettingsValues& sync = params.sync_settings;
    const ModelInfo& info = model_info(sync.get_string("model"));
    std::string kickstart_setting = sync.get_string("kickstart");
    if (kickstart_setting == "auto") {
      kickstart_setting = info.default_kickstart;
    }
    // The A1000 can leave Kickstart to its boot ROM, which asks for the Kickstart disk.
    const bool a1000 = info.model == Model::A1000;
    std::optional<std::vector<std::uint8_t>> rom;
    if (!(a1000 && kickstart_setting == "disk")) {
      const Kickstart& kickstart = kickstart_for(kickstart_setting);
      rom = load_kickstart(kickstart, params.firmware);
      if (!rom) {
        throw std::runtime_error(std::string("Missing Amiga firmware: ") + kickstart.description + " (" +
                                 kickstart.firmware_id + ")");
      }
    }
    std::optional<std::vector<std::uint8_t>> boot_rom;
    if (a1000) {
      boot_rom = load_extended_rom(params.firmware, kA1000BootId, kA1000BootHiId, kA1000BootLoId);
      if (!boot_rom) {
        throw std::runtime_error(std::string("Missing Amiga firmware: the Amiga 1000's boot ROM (") + kA1000BootId +
                                 ", or " + kA1000BootHiId + " and " + kA1000BootLoId + ")");
      }
      // Its program is the first 8 KB (the 8 KB dump is just that), which vAmiga mirrors through the ROM's space and
      // takes for a boot ROM (it makes the WOM) only when it is that small.
      if (boot_rom->size() > 8192) {
        boot_rom->resize(8192);
      }
    }

    MachineConfig config;
    config.model = info.model;
    model_ = info.model;
    cd32_ = info.model == Model::CD32;
    // The CD32 has no keyboard as sold; its AUX socket (or an SX-1's or SX32's keyboard port) takes an Amiga one.
    has_keyboard_ = !cd32_ || sync.get_bool("aux_keyboard");
    config.ntsc = sync.get_string("video") == "ntsc";
    config.chip_ram_kb = std::stoi(sync.get_string("chip_ram"));
    config.slow_ram_kb = std::stoi(sync.get_string("slow_ram"));
    config.fast_ram_kb = std::stoi(sync.get_string("fast_ram"));
    if (info.model == Model::A3000) {
      config.cpu_hz = sync.get_string("cpu_speed") == "16" ? 16'000'000 : 25'000'000;
      config.motherboard_ram_kb = std::stoi(sync.get_string("motherboard_ram"));
      config.zorro3_ram_kb = std::stoi(sync.get_string("zorro3_ram"));
      config.scsi_cdrom = sync.get_bool("scsi_cd");
    }
    // The CD32 has no floppy drive.
    config.floppy_drives = info.model == Model::CD32 ? 0 : std::stoi(sync.get_string("drives"));
    config.port1_joystick = sync.get_string("port1") == "joystick";
    // a CD32 pad's seven buttons, or a stick's one to three
    cd32_pads_ = sync.get_string("stick_buttons") == "cd32";
    config.cd32_pads = cd32_pads_;
    const int stick_buttons = cd32_pads_ ? 2 : std::stoi(sync.get_string("stick_buttons"));
    if (a1000) {
      config.kickstart = std::move(*boot_rom);
      if (rom) {
        config.wom_kickstart = std::move(*rom);
      }
    } else {
      config.kickstart = std::move(*rom);
    }
    const std::vector<std::uint8_t>& kickstart_image = a1000 ? config.wom_kickstart : config.kickstart;
    if (info.model == Model::CDTV) {
      auto extended = load_extended_rom(params.firmware, kCdtvRomId, kCdtvHiId, kCdtvLoId);
      if (!extended) {
        throw std::runtime_error(std::string("Missing Amiga firmware: the CDTV's extended ROM (") + kCdtvRomId +
                                 ", or " + kCdtvHiId + " and " + kCdtvLoId + ")");
      }
      config.extended_rom = std::move(*extended);
    } else if (sync.get_string("cd_drive") == "a570" && (info.model == Model::A500 || info.model == Model::A500Plus)) {
      auto extended = load_extended_rom(params.firmware, kA570RomId, kA570HiId, kA570LoId);
      if (!extended) {
        throw std::runtime_error(std::string("Missing Amiga firmware: the A570's ROM (") + kA570RomId + ", or " +
                                 kA570HiId + " and " + kA570LoId + ")");
      }
      config.extended_rom = std::move(*extended);
      config.a570 = true;
    }
    if (info.model == Model::A500 || info.model == Model::A500Plus || info.model == Model::A2000) {
      for (const Cartridge& cartridge : cartridges()) {
        if (sync.get_string("cartridge") == cartridge.setting) {
          auto image = params.firmware ? params.firmware(cartridge.firmware_id) : std::nullopt;
          if (!image) {
            throw std::runtime_error(std::string("Missing Amiga firmware: ") + cartridge.name + " (" +
                                     cartridge.firmware_id + ")");
          }
          config.action_replay = std::move(*image);
        }
      }
    }
    whdload_game_ = static_cast<std::size_t>(sync.get_int("whdload_game"));
    // The version in the ROM's header (word 6); WHDLoad needs 37 (2.04) or later.
    kickstart_version_ = kickstart_image.size() > 13 ? (kickstart_image[12] << 8) | kickstart_image[13] : 0;
    if (params.firmware) {
      for (const WhdloadFile& file : kWhdloadFiles) {
        if (auto bytes = params.firmware(file.firmware_id)) {
          if (*file.name == '\0') {
            whdload_kit_.whdload = std::move(*bytes);
          } else {
            whdload_kit_.kickstarts.emplace_back(file.name, std::move(*bytes));
          }
        }
      }
      for (const auto& [firmware_id, name] : kWhdloadKickstarts) {
        for (const Kickstart& candidate : kKickstarts) {
          if (std::string_view(candidate.firmware_id) == firmware_id) {
            if (auto bytes = load_kickstart(candidate, params.firmware)) {
              whdload_kit_.kickstarts.emplace_back(name, std::move(*bytes));
            }
          }
        }
      }
    }
    const auto rtc_start = parse_rtc_start(sync.get_string("rtc_start"));
    if (!rtc_start) {
      throw std::runtime_error("The Amiga clock's start is not a date and time from 1978 to 2077 (YYYY-MM-DD "
                               "HH:MM:SS): " +
                               sync.get_string("rtc_start"));
    }
    config.rtc_start = *rtc_start;
    drive_count_ = config.floppy_drives;
    machine_ = std::make_unique<Machine>(config);
    // The colour clock over the cycles of a frame: PAL 313 lines of 227 cycles (49.92 Hz), NTSC 263 lines of 227 and
    // 228 alternately (59.83 Hz); Amiga Hardware Reference Manual, chapter 6, and vAmiga's Constants.h.
    refresh_rate_ = config.ntsc ? Rational(3'579'545 * 2, 263 * 455) : Rational(3'546'895, 313 * 227);

    // ---- the controls ----
    for (const amiga::AmigaKey& key : amiga::keys()) {
      if (has_keyboard_) {
        key_buttons_.push_back({controller_.add_button(key.control, "Keyboard"), key.raw_code});
      }
    }
    if (model_ == Model::CDTV) { // its remote's audio keys; its number keys are the keypad's, its pad the mouse
      for (const char* name : {"Remote Stop", "Remote Play", "Remote Rewind", "Remote Forward"}) {
        remote_buttons_.push_back(controller_.add_button(name, "Remote control"));
      }
    }
    // The sticks: P2's in port 2, P1's in port 1 when a stick is there instead of the mouse; the extra buttons only
    // on a two- or three-button stick, so the usual machine's controls (and its movies' input) stay as they were.
    const auto add_stick = [&](const std::string& player, std::vector<std::size_t>& buttons) {
      for (const char* name : {"Up", "Down", "Left", "Right", "Fire"}) {
        buttons.push_back(controller_.add_button(player + " " + name, "Joystick"));
      }
      for (int extra = 2; extra <= stick_buttons; ++extra) {
        buttons.push_back(controller_.add_button(player + " Fire " + std::to_string(extra), "Joystick"));
      }
      // a CD32 pad: Fire is its red button, Fire 2 its blue; then its other five
      if (cd32_pads_) {
        for (const char* name : {"Yellow", "Green", "Forward", "Reverse", "Play"}) {
          buttons.push_back(controller_.add_button(player + " " + name, "Joystick"));
        }
      }
    };
    add_stick("P2", joystick_buttons_);
    if (config.port1_joystick) {
      add_stick("P1", port1_buttons_);
    } else {
      mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
      mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
      mouse_left_ = controller_.add_button("P1 Mouse Left", "Mouse");
      mouse_right_ = controller_.add_button("P1 Mouse Right", "Mouse");
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    if (machine_->has_cartridge()) {
      cartridge_button_ = controller_.add_button("Freeze", "Cartridge");
    }
    // The four-player adapter on the parallel port: two more one-button sticks (Commodore's Amiga Mail IX-1)
    if (sync.get_string("parallel") == "4player") {
      for (const char* player : {"P3", "P4"}) {
        for (const char* name : {"Up", "Down", "Left", "Right", "Fire"}) {
          parallel_buttons_.push_back(controller_.add_button(std::string(player) + " " + name, "Joystick"));
        }
      }
    }

    // ---- media ----
    for (int drive = 0; drive < drive_count_; ++drive) {
      slots_.push_back({"df" + std::to_string(drive), "DF" + std::to_string(drive) + ":",
                        devices::with_flux_extensions({"adf", "adz", "dms", "ipf", "exe", "img"})});
    }
    hard_drive_slot_ = slots_.size();
    slots_.push_back({"dh0", "Hard disk (DH0:)", {"hdf", "hdz", "lha", "lzh"}});
    // more hard disks on the same controller (a WHDLoad pack boots from DH0 only)
    hard_drive_count_ = std::stoi(sync.get_string("hard_disks"));
    for (int unit = 1; unit < hard_drive_count_; ++unit) {
      slots_.push_back({"dh" + std::to_string(unit), "Hard disk (DH" + std::to_string(unit) + ":)", {"hdf", "hdz"}});
    }
    if (machine_->has_cd()) {
      cd_slot_ = slots_.size();
      slots_.push_back({"cd", "CD", {"cue", "chd", "iso"}});
    }

    chip_domain_.emplace("Chip RAM", std::span<std::uint8_t>(machine_->chip_ram(), machine_->chip_ram_size()));
    domains_.push_back(&bus_);
    domains_.push_back(&*chip_domain_);
    bus_.machine_ = machine_.get();
    previous_keys_.assign(key_buttons_.size(), false);
    put_settings(params.settings);
  }

  // ---- Core ----

  const ControllerDefinition& controller() const override { return controller_; }
  [[nodiscard]] Rational refresh_rate() const override {
    // a programmed beam (productivity's 525 lines of 114 DMA cycles) sets its own frame rate
    const auto& scan = machine_->scan();
    return scan.programmed && scan.frame_dma_cycles > 0 ? Rational(scan.dma_hz, scan.frame_dma_cycles) : refresh_rate_;
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  // The monitor (a cosmetic setting): whether it takes the scan (a 15 kHz one shows nothing of productivity's
  // 31 kHz), and its blank while a multisync locks to a new one.
  void put_settings(const SettingsValues& settings) override {
    std::string monitor = settings.get_string("monitor");
    if (monitor == "auto") {
      monitor = model_ == Model::A4000 ? "1942" : model_ == Model::A3000 ? "1950" : "standard";
    }
    // The A3000 has two monitor sockets: the 15 kHz monitors plug into the RGB one, which its display enhancer
    // ("Amber") isn't on, and the multisyncs into the VGA one.
    const bool vga = monitor == "1942" || monitor == "1950" || monitor == "1960";
    display_enhancer_ = model_ == Model::A3000 && vga && settings.get_bool("display_enhancer");
    monitor_.set_scan(monitor == "1942"   ? devices::MonitorScan::c1942()
                      : monitor == "1950" ? devices::MonitorScan::c1950()
                      : monitor == "1960" ? devices::MonitorScan::c1960()
                                          : devices::MonitorScan::standard());
    crop_borders_ = settings.get_string("borders") == "crop";
  }

  VideoView video() const override {
    static const std::vector<std::uint32_t> kBlack(
        static_cast<std::size_t>(amiga::Frame::kWidth) * amiga::Frame::kMaxHeight, 0xFF000000u);
    const auto& scan = machine_->scan();
    VideoView view;
    view.pixels = monitor_.showing() ? machine_->frame() : kBlack.data();
    view.width = amiga::Frame::kWidth;
    view.height = std::max(scan.rows, 1);
    view.pitch = amiga::Frame::kWidth;
    view.virtual_width = 768; // the overscan area at 4:3
    view.virtual_height = 576;
    // the display enhancer sends every line twice, or both fields of an interlaced picture each time: a row is a line
    view.rows_per_line = display_enhancer_ && !scan.programmed ? 1 : scan.rows_per_line;
    if (crop_borders_ && monitor_.showing()) {
      const auto window = machine_->display_window();
      view.used = {window.x, window.y, window.w, window.h};
    }
    return view;
  }

  AudioView audio() const override { return {machine_->audio()}; }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    apply_input(input);
    // A lag frame is one in which the machine read none of its controls (the custom chips' JOYxDAT, POTxDAT and
    // POTGOR, CIA-A's port A and the keyboard's serial register).
    counters_.is_lag = !machine_->run_frame();
    const auto& scan = machine_->scan();
    const bool doubled = display_enhancer_ && !scan.programmed; // 31 kHz from the display enhancer
    monitor_.frame(doubled ? scan.line_centihz * 2 : scan.line_centihz, scan.field_centihz,
                   scan.dma_hz > 0 ? scan.frame_dma_cycles * 1'000'000'000 / scan.dma_hz : 20'000'000);
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    ++counters_.frame;
    return {counters_.is_lag, 0};
  }

  void sync_state(StateArchive& archive) override {
    archive.section("amiga", 7, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      for (int drive = 0; drive < drive_count_; ++drive) {
        disks_[static_cast<std::size_t>(drive)].sync_state(archive, "df" + std::to_string(drive));
      }
      if (archive.section_version() >= 2) {
        disks_[hard_drive_slot_].sync_state(archive, "dh0");
        if (archive.section_version() >= 4) {
          for (int unit = 1; unit < hard_drive_count_; ++unit) {
            disks_[hard_drive_slot_ + static_cast<std::size_t>(unit)].sync_state(archive, "dh" + std::to_string(unit));
          }
        }
        // The controls as last sent to the machine, which is told of changes only (its own side of them is in the
        // snapshot below).
        std::vector<std::uint8_t> keys(previous_keys_.begin(), previous_keys_.end());
        archive.sync_vector("keys_down", keys);
        std::vector<std::uint8_t> latches = machine_->input_latches();
        archive.sync_vector("input_latches", latches);
        archive.sync("reset_down", reset_down_);
        archive.sync("power_down", power_down_);
        if (archive.section_version() >= 5) {
          monitor_.sync_state(archive);
        }
        if (archive.section_version() >= 3 && cd_slot_ != SIZE_MAX) {
          // the CD32's disc and its drive, Akiko's registers and NVRAM (not in vAmiga's snapshot)
          disks_[cd_slot_].sync_state(archive, "cd");
          machine_->sync_cd_state(archive);
          if (archive.section_version() >= 7) {
            machine_->sync_cd_panel(archive);
            archive.sync_array("remote_frames", std::span(remote_frames_));
          }
        }
        if (machine_->has_cartridge()) {
          machine_->sync_cartridge_state(archive);
          archive.sync("cartridge_down", cartridge_down_);
        }
        if (machine_->has_scsi()) {
          // the A3000's SCSI bus isn't in vAmiga's snapshot: the state's own disks first, then what was written to them
          if (archive.is_reading()) {
            attach_current_disks();
            if (cd_slot_ != SIZE_MAX && disks_[cd_slot_].current() != attached_cd_) {
              load_slot(cd_slot_);
            }
          }
          machine_->sync_scsi_state(archive);
        }
        if (archive.is_reading()) {
          if (keys.size() != previous_keys_.size()) {
            throw std::runtime_error("The Amiga state has a different keyboard");
          }
          std::copy(keys.begin(), keys.end(), previous_keys_.begin());
          machine_->set_input_latches(latches);
        }
      }
      // The machine itself, as vAmiga's snapshot (the chips, memory, the drives and the disks in them).
      std::vector<std::uint8_t>& snapshot = snapshot_buffer_; // kept: a fresh one per capture is slow (rewind)
      if (archive.mode() != StateArchive::Mode::Read) {
        machine_->save_state(snapshot);
      }
      if (archive.mode() == StateArchive::Mode::Text) {
        std::uint64_t digest = fnv1a64(std::as_bytes(std::span(snapshot)));
        archive.sync("snapshot_hash", digest);
      } else {
        archive.sync_vector("snapshot", snapshot);
      }
      if (archive.is_reading() && !machine_->has_scsi()) {
        attach_current_disks(); // the snapshot holds none
      }
      if (archive.is_reading() && !machine_->load_state(snapshot)) {
        throw std::runtime_error("The Amiga state could not be restored");
      }
      // What the machine wrote to its hard disks (version 6): vAmiga's snapshot holds only the path of one read from
      // its file, and loading it opens the file afresh; of others nothing, and loading it takes the writes back. Each
      // page: its offset (8 bytes), length (4), then its bytes.
      if (archive.section_version() >= 6 && !machine_->has_scsi()) {
        for (int unit = 0; unit < hard_drive_count_; ++unit) {
          std::vector<std::uint8_t> pages;
          if (archive.mode() != StateArchive::Mode::Read) {
            machine_->hard_drive_pages(unit, [&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
              for (int b = 0; b < 8; ++b) {
                pages.push_back(static_cast<std::uint8_t>(offset >> (8 * b)));
              }
              for (int b = 0; b < 4; ++b) {
                pages.push_back(static_cast<std::uint8_t>(bytes.size() >> (8 * b)));
              }
              pages.insert(pages.end(), bytes.begin(), bytes.end());
            });
          }
          const std::string name = "dh" + std::to_string(unit) + "_written";
          if (archive.mode() == StateArchive::Mode::Text) {
            std::uint64_t digest = fnv1a64(std::as_bytes(std::span(pages)));
            archive.sync(name, digest);
            continue;
          }
          archive.sync_vector(name, pages);
          for (std::size_t at = 0; archive.is_reading() && at + 12 <= pages.size();) {
            std::uint64_t offset = 0;
            std::uint32_t length = 0;
            for (int b = 0; b < 8; ++b) {
              offset |= static_cast<std::uint64_t>(pages[at + static_cast<std::size_t>(b)]) << (8 * b);
            }
            for (int b = 0; b < 4; ++b) {
              length |= static_cast<std::uint32_t>(pages[at + 8 + static_cast<std::size_t>(b)]) << (8 * b);
            }
            at += 12;
            if (at + length > pages.size()) {
              throw std::runtime_error("The Amiga state's hard disk writes are damaged");
            }
            machine_->write_hard_drive(unit, offset, std::span(pages).subspan(at, length));
            at += length;
          }
        }
      }
    });
  }

  // ---- SaveRam: the CD32's NVRAM (games' saves, the language), the CDTV's battery RAM (bookmarks) ----
  [[nodiscard]] std::string save_ram_name() const override {
    return cd32_ ? "CD32-nvram" : model_ == Model::CDTV ? "CDTV-nvram" : "A570-nvram";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return machine_->cd_nvram(); }
  void load_save_ram(std::span<const std::uint8_t> data) override { machine_->set_cd_nvram(data); }

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::OnScreenKeyboard:
      return has_keyboard_ ? static_cast<OnScreenKeyboard*>(this) : nullptr;
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::SaveRam:
      return machine_->cd_nvram().empty() ? nullptr : static_cast<SaveRam*>(this);
    default:
      return nullptr;
    }
  }

private:
  // Stop and Play count when they go down. Rewind and Forward count when they come up again soon, and six times a
  // second while they are held (CDTV Developer Reference Manual).
  void press_remote(std::size_t index, bool down) {
    constexpr std::uint8_t kHeldFrames = 16, kRepeatFrames = 8;
    std::uint8_t& frames = remote_frames_[index];
    const auto key = static_cast<amiga::Machine::RemoteKey>(index);
    if (index < 2) {
      if (down && frames == 0) {
        machine_->press_remote(key, false);
      }
      frames = down ? 1 : 0;
      return;
    }
    if (!down) {
      if (frames > 0 && frames < kHeldFrames) {
        machine_->press_remote(key, false);
      }
      frames = 0;
    } else if (++frames >= kHeldFrames + kRepeatFrames) {
      machine_->press_remote(key, true);
      frames = kHeldFrames;
    }
  }

  void apply_input(const InputFrame& input) {
    for (std::size_t index = 0; index < key_buttons_.size(); ++index) {
      const bool down = input.pressed(key_buttons_[index].button);
      if (down != previous_keys_[index]) {
        machine_->set_key(key_buttons_[index].raw_code, down);
        previous_keys_[index] = down;
      }
    }
    for (std::size_t index = 0; index < remote_buttons_.size(); ++index) {
      press_remote(index, input.pressed(remote_buttons_[index]));
    }
    const auto stick = [&](int port, const std::vector<std::size_t>& buttons) {
      const auto held = [&](std::size_t index) { return index < buttons.size() && input.pressed(buttons[index]); };
      if (cd32_pads_) {
        machine_->set_joystick(port, held(0), held(1), held(2), held(3), held(4), held(5));
        // blue, red, yellow, green, forward, reverse, play
        const auto bit = [&](std::size_t index, int shift) { return held(index) ? 1u << shift : 0u; };
        machine_->set_cd32_buttons(port, static_cast<std::uint8_t>(bit(5, 0) | bit(4, 1) | bit(6, 2) | bit(7, 3) |
                                                                   bit(8, 4) | bit(9, 5) | bit(10, 6)));
        return;
      }
      machine_->set_joystick(port, held(0), held(1), held(2), held(3), held(4), held(5), held(6));
    };
    stick(2, joystick_buttons_);
    if (!port1_buttons_.empty()) {
      stick(1, port1_buttons_);
    } else {
      machine_->set_mouse(1, input.axis(mouse_x_), input.axis(mouse_y_), input.pressed(mouse_left_),
                          input.pressed(mouse_right_));
    }
    if (!parallel_buttons_.empty()) {
      // the data lines: P3's up, down, left, right on bits 0-3, P4's on 4-7; P3's fire on SEL, P4's on BUSY; all
      // pulled low by a closed switch
      const auto held = [&](std::size_t index) { return input.pressed(parallel_buttons_[index]); };
      std::uint8_t data = 0xFF;
      for (std::size_t bit = 0; bit < 4; ++bit) {
        if (held(bit)) {
          data = static_cast<std::uint8_t>(data & ~(1u << bit));
        }
        if (held(5 + bit)) {
          data = static_cast<std::uint8_t>(data & ~(1u << (4 + bit)));
        }
      }
      std::uint8_t status = 0xFF;
      if (held(4)) {
        status = static_cast<std::uint8_t>(status & ~0x04u); // SEL
      }
      if (held(9)) {
        status = static_cast<std::uint8_t>(status & ~0x01u); // BUSY
      }
      machine_->set_parallel(data, status);
    }
    const bool reset = input.pressed(reset_button_);
    if (reset && !reset_down_) {
      machine_->soft_reset();
    }
    reset_down_ = reset;
    if (cartridge_button_) {
      const bool pressed = input.pressed(*cartridge_button_);
      if (pressed && !cartridge_down_) {
        machine_->press_cartridge_button();
      }
      cartridge_down_ = pressed;
    }
    const bool power = input.pressed(power_button_);
    if (power && !power_down_) {
      machine_->hard_reset();
    }
    power_down_ = power;
  }

  // ---- MediaBay ----

  std::span<const MediaSlot> slots() const override { return slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= slots_.size()) {
      throw std::out_of_range("No such media slot");
    }
    if (slot == hard_drive_slot_ && (amiga::is_lha(image) || amiga::is_pack(image))) {
      can_run_whdload(); // refused before it joins the queue
    }
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    const std::size_t index = disks_[slot].add(std::move(name), hash, {std::move(image), {}});
    if (!disks_[slot].current()) {
      select(slot, index);
    }
    return index;
  }

  // A hard disk image of several gigabytes, read from its file as the machine goes (see
  // Machine::attach_hard_drive_file).
  std::optional<std::size_t> add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override {
    if (slot < hard_drive_slot_ || slot >= hard_drive_slot_ + static_cast<std::size_t>(hard_drive_count_)) {
      return std::nullopt;
    }
    const std::size_t index = disks_[slot].add(std::move(name), identity, {{}, path});
    if (!disks_[slot].current()) {
      select(slot, index);
    }
    return index;
  }

  // The unit whose disk is read from its file, if that is what the slot holds.
  std::optional<int> file_unit(std::size_t slot) const {
    if (slot < hard_drive_slot_ || slot >= hard_drive_slot_ + static_cast<std::size_t>(hard_drive_count_)) {
      return std::nullopt;
    }
    const int unit = static_cast<int>(slot - hard_drive_slot_);
    return machine_->hard_drive_file_backed(unit) ? std::optional(unit) : std::nullopt;
  }

  std::optional<std::uint64_t> file_writes(std::size_t slot) const override {
    const auto unit = file_unit(slot);
    return unit ? std::optional(machine_->hard_drive_writes(*unit)) : std::nullopt;
  }

  void file_parts(std::size_t slot,
                  const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& f) const override {
    if (const auto unit = file_unit(slot)) {
      machine_->hard_drive_pages(*unit, f);
    }
  }

  void write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) override {
    if (const auto unit = file_unit(slot)) {
      machine_->write_hard_drive(*unit, offset, bytes);
    }
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot >= slots_.size()) {
      return;
    }
    disks_[slot].set_current(index);
    load_slot(slot);
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot >= slots_.size()) {
      return;
    }
    const bool was_in = disks_[slot].current() == index;
    disks_[slot].remove(index);
    if (was_in) {
      load_slot(slot);
    }
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    return slot < slots_.size() ? disks_[slot].names() : std::vector<std::string>{};
  }

  std::optional<std::size_t> current(std::size_t slot) const override {
    return slot < slots_.size() ? disks_[slot].current() : std::nullopt;
  }

  // A zip's files that make a WHDLoad pack, kept together for the hard disk (see whdload.h).
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const NamedFile> files) const override {
    if (slot == cd_slot_) {
      return devices::optical::cd_bundle_from_files(files); // a cue sheet with its tracks' files
    }
    if (slot == hard_drive_slot_) {
      return amiga::pack_from_files(files);
    }
    return slot < hard_drive_slot_ ? devices::merge_flux_streams(files) : std::nullopt; // a dump's tracks
  }

  // Throws unless this machine can run WHDLoad packs: a WHDLoad preset would fix a Kickstart too old for it.
  void can_run_whdload() const {
    if (kickstart_version_ < 37) {
      throw MediaNeedsConfig("WHDLoad needs Kickstart 2.04 or later: choose a Kickstart of 2.04 or later, or the "
                             "A500 Plus or A600",
                             "whdload");
    }
    if (whdload_kit_.whdload.empty()) {
      throw std::runtime_error("WHDLoad packs need WHDLoad itself: put C/WHDLoad from WHDLoad_usr.lha (whdload.de) "
                               "with the firmware (amiga.whdload)");
    }
  }

  // A WHDLoad pack (LHA, or a zip's files) made into a hard disk that boots into the game.
  std::vector<std::uint8_t> whdload_hdf(std::span<const std::uint8_t> image) const {
    can_run_whdload();
    auto pack = amiga::is_pack(image) ? amiga::unpack_pack(image) : amiga::unpack_lha(image);
    if (!pack) {
      throw std::runtime_error("The WHDLoad pack could not be unpacked");
    }
    if (whdload_game_ == 0) {
      return amiga::whdload_disk(*pack, whdload_kit_).hdf;
    }
    const auto games = amiga::whdload_slaves(*pack);
    if (whdload_game_ > games.size()) {
      std::string held;
      for (std::size_t game = 0; game < games.size(); ++game) {
        held += (game == 0 ? "" : ", ") + std::to_string(game + 1) + " " + games[game].name;
      }
      throw std::runtime_error("The WHDLoad pack has no game " + std::to_string(whdload_game_) + "; it has " + held);
    }
    return amiga::whdload_disk(*pack, whdload_kit_, games[whdload_game_ - 1].slave).hdf;
  }

  // A gzipped image (.adz, .hdz) unpacked; a flux image (an IPF, an SCP...) converted to an
  // extended ADF (see eadf_from_flux); a WHDLoad pack
  // made into a hard disk.
  std::vector<std::uint8_t> prepare(std::span<const std::uint8_t> image) const {
    std::vector<std::uint8_t> data;
    if (is_gzip(image)) {
      auto unpacked = gunzip(image);
      if (!unpacked) {
        throw std::runtime_error("The image could not be unpacked");
      }
      data = std::move(*unpacked);
    } else {
      data.assign(image.begin(), image.end());
    }
    if (devices::is_flux_image(data)) {
      return amiga::eadf_from_flux(devices::load_disk_image(data));
    }
    if (amiga::is_lha(data) || amiga::is_pack(data)) {
      return whdload_hdf(data);
    }
    return data;
  }

  // The hard disks that a state says are in, where others are. They go in as they came; its writes follow.
  void attach_current_disks() {
    for (std::size_t unit = 0; unit < static_cast<std::size_t>(hard_drive_count_); ++unit) {
      if (disks_[hard_drive_slot_ + unit].current() != attached_[unit]) {
        load_slot(hard_drive_slot_ + unit);
      }
    }
  }

  void load_slot(std::size_t slot) {
    const auto* entry = disks_[slot].current_entry();
    if (slot == cd_slot_) {
      // a disc changed as on the real drive: the machine sees the new TOC at its next read
      attached_cd_ = disks_[slot].current();
      machine_->insert_cd(entry == nullptr ? nullptr : devices::optical::cd_from_image(entry->value.bytes));
      return;
    }
    if (slot >= hard_drive_slot_ && slot < hard_drive_slot_ + static_cast<std::size_t>(hard_drive_count_)) {
      // Fitting or removing a drive restarts the machine (see Machine::attach_hard_drive).
      const int unit = static_cast<int>(slot - hard_drive_slot_);
      attached_[static_cast<std::size_t>(unit)] = disks_[slot].current();
      if (entry == nullptr) {
        machine_->detach_hard_drive(unit);
      } else if (!entry->value.file.empty()) {
        if (const auto error = machine_->attach_hard_drive_file(unit, entry->value.file)) {
          throw std::runtime_error("The hard disk image could not be used: " + *error);
        }
      } else if (const auto error = machine_->attach_hard_drive(unit, prepare(entry->value.bytes))) {
        throw std::runtime_error("The hard disk image could not be used: " + *error);
      }
      return;
    }
    const int drive = static_cast<int>(slot);
    if (entry == nullptr) {
      machine_->eject_disk(drive);
      return;
    }
    if (const auto error = machine_->insert_disk(drive, prepare(entry->value.bytes), entry->name)) {
      throw std::runtime_error("The disk image could not be read: " + *error);
    }
  }

  // ---- DriveActivity, DriveLight ----

  std::vector<Drive> drives() const override {
    std::vector<Drive> list;
    for (int drive = 0; drive < drive_count_; ++drive) {
      Drive state;
      state.kind = "3.5inch";
      state.motor = machine_->drive_motor(drive);
      state.disk = disks_[static_cast<std::size_t>(drive)].current().has_value();
      state.steps = machine_->drive_steps(drive); // each step, the empty drive's polling clicks included
      state.cylinder = machine_->drive_cylinder(drive);
      state.step_ms = 3;                          // the Amiga's track-to-track time (trackdisk.device)
      list.push_back(state);
    }
    return list;
  }

  bool light_on() const override {
    for (int drive = 0; drive < drive_count_; ++drive) {
      if (machine_->drive_motor(drive)) {
        return true;
      }
    }
    return false;
  }
  std::string light_label() const override { return "Disk"; }

  // ---- MemoryDomains ----

  class BusDomain final : public MemoryDomain {
  public:
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return kAddressSpace; }
    Endian endian() const override { return Endian::Big; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->poke(static_cast<std::uint32_t>(address), value);
    }
    Machine* machine_ = nullptr;
  };

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &*chip_domain_; }

  // ---- OnScreenKeyboard ----

  std::vector<KeyboardRow> keyboard_layout() const override { return amiga::keyboard_layout(); }
  KeyboardStyle keyboard_style() const override { return {"amiga"}; }

  // ---- Debuggable, Disassembler ----

  std::vector<RegisterValue> registers() const override {
    const amiga::CpuRegisters cpu = machine_->registers();
    std::vector<RegisterValue> list;
    for (int index = 0; index < 8; ++index) {
      list.push_back({"D" + std::to_string(index), cpu.d[index], 32});
    }
    for (int index = 0; index < 8; ++index) {
      list.push_back({"A" + std::to_string(index), cpu.a[index], 32});
    }
    list.push_back({"PC", cpu.pc, 32});
    list.push_back({"SR", cpu.sr, 16});
    list.push_back({"USP", cpu.usp, 32});
    list.push_back({"ISP", cpu.isp, 32});
    return list;
  }
  bool set_register(std::string_view, std::uint64_t) override { return false; }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(machine_->cpu_cycles()); }

  std::string cpu_name() const override { return "68000"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 2;
    std::string text = machine_->disassemble(static_cast<std::uint32_t>(address), length);
    return {std::move(text), length};
  }

  // ---- Tracer, ExecHooks: all fed by the 68000's step hook, which is set only while one of them is ----

  std::string trace_header() const override { return "PC      Instruction                     D0-D7, A0-A7, SR"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_step_hook();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_step_hook();
  }
  // The jukebox's ripper: each instruction's address with the stack pointer (A7, the supervisor's in an interrupt
  // handler), and whether an interrupt has just been taken (the handler's first instruction).
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_step_hook();
    return true;
  }
  void update_step_hook() {
    if (!trace_ && !exec_ && !step_) {
      machine_->set_step_hook({});
      return;
    }
    machine_->set_step_hook([this](std::uint32_t pc, std::uint32_t sp, bool interrupt) {
      if (exec_) {
        exec_(pc);
      }
      if (step_) {
        step_({pc, sp, interrupt});
      }
      if (trace_) {
        const amiga::CpuRegisters cpu = machine_->registers();
        std::string values;
        for (int index = 0; index < 8; ++index) {
          values += std::format(" D{}={:08X}", index, cpu.d[index]);
        }
        for (int index = 0; index < 8; ++index) {
          values += std::format(" A{}={:08X}", index, cpu.a[index]);
        }
        values += std::format(" SR={:04X}", cpu.sr);
        int length = 2;
        trace_({std::format("{:06X}  {}", pc, machine_->disassemble(pc, length)), values});
      }
    });
  }

  struct KeyButton {
    std::size_t button;
    std::uint8_t raw_code;
  };

  std::unique_ptr<Machine> machine_;
  int drive_count_ = 1;
  Rational refresh_rate_{50, 1};
  ControllerDefinition controller_{"Commodore Amiga"};
  FrameCounters counters_{};
  std::vector<KeyButton> key_buttons_;
  std::vector<bool> previous_keys_;
  std::vector<std::uint8_t> snapshot_buffer_; // the machine's snapshot, reused from one state to the next
  std::function<void(const TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::vector<std::size_t> joystick_buttons_;
  std::vector<std::size_t> parallel_buttons_; // P3's and P4's sticks on the four-player adapter
  bool cd32_pads_ = false;                    // the sticks are CD32 pads
  std::vector<std::size_t> port1_buttons_;    // a stick in port 1 (empty: the mouse is there)
  std::size_t mouse_x_ = 0;
  std::size_t mouse_y_ = 0;
  std::size_t mouse_left_ = 0;
  std::size_t mouse_right_ = 0;
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;
  std::optional<std::size_t> cartridge_button_;
  bool cartridge_down_ = false;
  std::vector<std::size_t> remote_buttons_;     // the CDTV's: Stop, Play, Rewind, Forward
  std::array<std::uint8_t, 4> remote_frames_{}; // how long each has been held
  bool reset_down_ = false;
  bool power_down_ = false;
  std::vector<MediaSlot> slots_;
  std::size_t whdload_game_ = 0;  // of a pack with several, counted from 1; 0: its icon's
  amiga::WhdloadKit whdload_kit_; // WHDLoad and the Kickstarts its packs may need, when the firmware has them
  int kickstart_version_ = 0;
  int hard_drive_count_ = 1;
  Model model_ = Model::A500;
  devices::MultisyncTimebase monitor_{devices::MonitorScan::standard()};
  bool cd32_ = false;
  bool crop_borders_ = false;       // a cosmetic setting
  bool display_enhancer_ = false;   // the A3000's, on and in use
  bool has_keyboard_ = true;        // false on a CD32 without a keyboard on its AUX socket
  std::size_t hard_drive_slot_ = 0; // after the floppy drives
  // A queue entry: the image's bytes, or the file a large hard disk image is read from (add_file).
  struct Medium {
    std::vector<std::uint8_t> bytes;
    std::filesystem::path file;
  };
  std::array<MediaQueue<Medium>, kDriveCount + 5> disks_{};        // by slot: floppies, hard disks, CD
  std::array<std::optional<std::size_t>, kDriveCount> attached_{}; // which of each hard disk's queue is in the machine
  std::optional<std::size_t> attached_cd_;
  std::size_t cd_slot_ = SIZE_MAX; // the CD drive, after the hard disks
  BusDomain bus_;
  std::optional<ByteSpanDomain> chip_domain_;
  std::vector<MemoryDomain*> domains_;
};

class AmigaFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "amiga",
        "Amiga",
        "Commodore Amiga",
        "Amiga",
        "Vitrine contributors; emulation by vAmiga (Dirk W. Hoffmann)",
        "Commodore's Amiga 1000, 500, 500 Plus, 600, 2000, 3000, 1200 and 4000, with the OCS, ECS and AGA chipsets, "
        "Kickstart 1.2 to 3.1, up to four floppy drives and a hard disk, which can be a WHDLoad pack.",
        "Commodore",
        1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Motorola 68000, 7.09 MHz", "Commodore Denise and Agnus (OCS)", "Commodore Paula", "512K",
         "3.5-inch disk, hard disk"},
        {"a1000", "", "", "", "256K", ""},
        {"a500plus|a600", "", "Commodore Super Denise and Agnus (ECS)", "", "1M", ""},
        {"a600", "", "", "", "", "3.5-inch disk, hard disk (IDE)"},
        {"a2000", "", "", "", "1M", ""},
        {"a1200", "Motorola 68EC020, 14.19 MHz", "Commodore Lisa and Alice (AGA)", "", "2M",
         "3.5-inch disk, hard disk (IDE)"},
        {"a4000", "Motorola 68040, 25 MHz", "Commodore Lisa and Alice (AGA)", "", "2M",
         "3.5-inch disk, hard disk (IDE)"},
        {"a3000|a3000t", "Motorola 68030, 25 MHz", "Commodore Super Denise and Agnus (ECS), Amber", "", "2M",
         "3.5-inch disk, hard disk (SCSI), CD (SCSI)"},
        {"cd32", "Motorola 68EC020, 14.19 MHz", "Commodore Lisa and Alice (AGA), Akiko", "", "2M", "CD"},
        {"cdtv", "", "", "", "1M", "CD"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const ModelInfo& info : kModels) {
        models.push_back({info.setting, info.name});
      }
      schema.group("Model").add_enum("model", "Model", "Choose the Amiga model.", "a500", models);
      std::vector<SettingOption> kickstarts{{"auto", "Default for the model"}};
      for (const Kickstart& kickstart : kKickstarts) {
        kickstarts.push_back({kickstart.setting, kickstart.description});
      }
      kickstarts.push_back({"disk", "From a Kickstart disk (the boot ROM asks for it)"});
      schema.add_enum("kickstart", "Kickstart", "The Kickstart ROM fitted; the default is the model's usual one.",
                      "auto", kickstarts);
      // The AGA machines' and the A3000's ROMs are their own (a 32-bit bus, their hardware): each is offered on its own
      // model only, and the OCS/ECS ones on the others.
      for (const Kickstart& kickstart : kKickstarts) {
        const std::string setting = kickstart.setting;
        if (setting == "1.3") {
          schema.option_models("kickstart", setting, {"a500", "a1000", "a500plus", "a600", "a2000", "cdtv"});
        } else if (setting == "1.2") {
          schema.option_models("kickstart", setting, {"a500", "a1000", "a500plus", "a600", "a2000"});
        } else if (!kickstart.own_model) {
          schema.option_models("kickstart", setting, {"a500", "a500plus", "a600", "a2000"});
        } else if (setting.ends_with("a3000")) {
          schema.option_models("kickstart", setting, {"a3000", "a3000t"});
        } else if (setting == "cd32") {
          schema.option_models("kickstart", setting, {"cd32"});
        } else {
          schema.option_models("kickstart", setting, {setting.ends_with("a1200") ? "a1200" : "a4000"});
        }
      }
      // The A1000 alone: its boot ROM loads Kickstart from a disk; a Kickstart chosen above is already in its
      // writable control store, as after that disk.
      schema.option_models("kickstart", "disk", {"a1000"});
      schema.add_enum("video", "Video standard", "PAL (50 Hz) or NTSC (60 Hz).", "pal",
                      {{"pal", "PAL"}, {"ntsc", "NTSC"}});
      schema.group("Memory").add_enum("chip_ram", "Chip RAM", "The chip RAM fitted.", "512",
                                      {{"256", "256 KB"}, {"512", "512 KB"}, {"1024", "1 MB"}, {"2048", "2 MB"}});
      schema.add_enum("slow_ram", "Slow RAM", "The trapdoor (\"slow\") RAM at 0xC00000, as the A501 adds.", "512",
                      {{"0", "None"}, {"512", "512 KB"}, {"1024", "1 MB"}, {"1536", "1.5 MB"}});
      // The A500 and A2000 take slow RAM (the A501, the CPU slot's boards); the A500 Plus's and A600's trapdoor cards
      // add chip RAM instead, up to 2 MB with their 8375 Agnus.
      schema.for_models({"a500", "a2000"});
      schema.option_models("chip_ram", "2048", {"a500plus", "a600", "a1200", "a4000", "cd32", "a3000", "a3000t"});
      schema.option_models("chip_ram", "256", {"a500", "a1000", "a2000"});
      schema.option_models("chip_ram", "512", {"a500", "a1000", "a500plus", "a600", "a2000"});
      schema.option_models("chip_ram", "1024", {"a500", "a500plus", "a600", "a2000", "cdtv", "a3000", "a3000t"});
      schema.add_enum("motherboard_ram", "Motherboard fast RAM",
                      "The A3000's 32-bit fast RAM, on its motherboard (below 0x08000000).", "4096",
                      {{"1024", "1 MB"}, {"2048", "2 MB"}, {"4096", "4 MB"}, {"8192", "8 MB"}, {"16384", "16 MB"}});
      schema.for_models({"a3000", "a3000t"});
      schema.group("Processor")
          .add_enum("cpu_speed", "Processor speed", "The A3000's 68030 and 68882: 25 MHz, or the first model's 16 MHz.",
                    "25", {{"25", "25 MHz"}, {"16", "16 MHz"}});
      schema.for_models({"a3000", "a3000t"});
      schema.group("Expansions")
          .add_enum("fast_ram", "Fast RAM",
                    "Fast RAM on an expansion (autoconfig at 0x200000), as WHDLoad likes for "
                    "preloading a game.",
                    "0", {{"0", "None"}, {"1024", "1 MB"}, {"2048", "2 MB"}, {"4096", "4 MB"}, {"8192", "8 MB"}});
      schema.add_int(
          "whdload_game", "Game in a WHDLoad pack",
          "Which game of a WHDLoad pack that holds several (its slaves, in the order of their names) starts; 0 "
          "is the one that the pack's icon starts.",
          0, 0, 32);
      schema.add_enum("cd_drive", "CD drive",
                      "A CD-ROM drive on the expansion port: the A570, which turns an A500 into a CDTV and plays its "
                      "discs (the CDTV's DMAC and single-speed drive, its own ROM, the CDTV's 2.30, at 0xF00000).",
                      "none", {{"none", "None"}, {"a570", "A570"}});
      schema.for_models({"a500", "a500plus"});
      schema.add_enum("cartridge", "Cartridge",
                      "Datel's Action Replay. Its button stops the program: look for cheats, save the game as it is, "
                      "rip its pictures and music. The MK III works with Kickstart 1.3 and 2.04.",
                      "none", {{"none", "None"}, {"ar3", "Action Replay MK III"}, {"ar2", "Action Replay MK II"}});
      schema.for_models({"a500", "a500plus", "a2000"});
      schema.add_enum("zorro3_ram", "Zorro III RAM", "A 32-bit memory board in one of the A3000's Zorro III slots.",
                      "0", {{"0", "None"}, {"16384", "16 MB"}, {"32768", "32 MB"}, {"65536", "64 MB"}});
      schema.for_models({"a3000", "a3000t"});
      schema.group("Drives").add_enum(
          "drives", "Floppy drives", "The floppy drives connected (DF0 is built in; the CDTV's is its external 1011).",
          "1", {{"1", "DF0 only"}, {"2", "DF0 and DF1"}, {"3", "DF0 to DF2"}, {"4", "DF0 to DF3"}});
      schema.for_models({"a500", "a1000", "a500plus", "a600", "a2000", "a1200", "a4000", "cdtv", "a3000",
                         "a3000t"}); // the CD32 has none
      schema.add_enum("hard_disks", "Hard disks",
                      "The hard disk units on the controller: DH0 (which boots, and takes WHDLoad packs) and up to "
                      "three more.",
                      "1", {{"1", "DH0"}, {"2", "DH0 and DH1"}, {"3", "DH0 to DH2"}, {"4", "DH0 to DH3"}});
      schema.add_bool(
          "scsi_cd", "SCSI CD drive",
          "A double-speed CD-ROM drive on the A3000's SCSI bus, at ID 2, where Workbench 3.1's own CD0 driver "
          "(in the Storage drawer) looks for it.",
          false);
      schema.for_models({"a3000", "a3000t"});
      schema.group("Ports").add_enum("port1", "Port 1",
                                     "What is plugged into the first control port: the mouse, or a joystick for "
                                     "two-player games (P1's controls).",
                                     "mouse", {{"mouse", "Mouse"}, {"joystick", "Joystick"}});
      schema.add_enum("parallel", "Parallel port",
                      "What is plugged into the parallel port: nothing, or the four-player adapter that two more "
                      "one-button joysticks (P3 and P4) plug into, as Dyna Blaster, Super Skidmarks or Kick Off 2 use.",
                      "none", {{"none", "Nothing"}, {"4player", "Four-player adapter"}});
      schema.add_enum(
          "stick_buttons", "Joystick buttons",
          "The joysticks' fire buttons: one, as Commodore's and most of the day's, or the two or three of a "
          "Sega-style pad that some later games read (on the POTGO pins), or the CD32's seven-button pad (read "
          "a button at a time through the same pins).",
          "1", {{"1", "One"}, {"2", "Two"}, {"3", "Three"}, {"cd32", "CD32 pad"}});
      schema.add_bool("aux_keyboard", "AUX keyboard",
                      "An Amiga keyboard on the CD32's AUX socket (or the keyboard port of an SX-1 or SX32 "
                      "expansion). Off: the CD32 as sold, with no keyboard.",
                      false);
      schema.for_models({"cd32"});
      schema.group("Clock").add_string(
          "rtc_start", "Clock start",
          "The date and time the battery-backed clock (the A2000's and A500 Plus's) starts at, as "
          "YYYY-MM-DD HH:MM:SS (1978 to 2077). It counts emulated time from there, never the "
          "computer's, so a run repeats.",
          "1990-01-01 00:00:00");
      return schema;
    }();
    return kSchema;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      // The monitor drawn round the picture (cosmetic: the bezel and its tube's mask). Automatic: the A1000's 1080,
      // the 1084S for the A500 and A2000, the later Daewoo 1084S for the A500 Plus and A600, the 1085S for the
      // A1200, the dual-scan 1942 for the A4000 and the 1950 multisync for the A3000.
      schema.add_enum("monitor", "Monitor",
                      "The monitor drawn round the picture, and the scan rates it takes: the 1942 (15 and 31 kHz) and "
                      "the 1950 and 1960 multisyncs show productivity and the other programmed modes; the others, "
                      "15 kHz monitors, show nothing of them.",
                      "auto",
                      {{"auto", "Automatic"},
                       {"1080", "1080"},
                       {"1081", "1081"},
                       {"1084S", "1084S"},
                       {"1084S-D", "1084S-D"},
                       {"1083S", "1083S"},
                       {"1085S", "1085S"},
                       {"1942", "1942"},
                       {"1950", "1950"},
                       {"1960", "1960"},
                       {"CM8833", "Philips CM8833"},
                       {"TV", "TV"}});
      schema.add_bool("display_enhancer", "Display enhancer (A3000)",
                      "The A3000's switch at the back: on, its VGA socket sends the picture at 31 kHz, each line twice "
                      "and an interlaced picture without flicker; off, at 15 kHz as it is. A 15 kHz monitor is on the "
                      "RGB socket, which it doesn't affect.",
                      true);
      schema.add_enum(
          "borders", "Borders",
          "Show: the whole picture a monitor could show, borders and all. Crop: only as much as the program "
          "displays in, larger in the window, following it as it changes (a programmed mode, as "
          "productivity, is always shown whole). Recorded video keeps the whole picture unless Vitrine's "
          "settings say otherwise.",
          "show", {{"show", "Show"}, {"crop", "Crop"}});
      return schema;
    }();
    return kSettings;
  }

  std::vector<std::string> per_model_sync_keys() const override {
    return {"chip_ram", "slow_ram", "stick_buttons", "drives"};
  }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const ModelInfo& info = model_info(model);
    return {{"chip_ram", SettingValue(std::to_string(info.chip_ram_kb))},
            {"slow_ram", SettingValue(std::to_string(info.slow_ram_kb))},
            {"stick_buttons", SettingValue(std::string(info.model == Model::CD32 ? "cd32" : "1"))},
            // two drives, as most Amigas had: an external DF1 on the wedge machines, a second internal one in the
            // big boxes; the CDTV its one external 1011 (the CD32 has none, whatever this says)
            {"drives", SettingValue(std::string(info.model == Model::CDTV ? "1" : "2"))}};
  }

  std::vector<MachinePreset> presets() const override {
    return {
        {"a500",
         "Amiga 500 with the A501",
         "The A500 with its usual 512 KB trapdoor expansion: 1 MB, Kickstart 1.3.",
         {{"model", SettingValue(std::string("a500"))}}},
        {"a500-512k",
         "Amiga 500 (512 KB)",
         "The A500 as it came: 512 KB of chip RAM and nothing in the trapdoor.",
         {{"model", SettingValue(std::string("a500"))}, {"slow_ram", SettingValue(std::string("0"))}}},
        {"a1000",
         "Amiga 1000",
         "The first Amiga: 512 KB of chip RAM (with its front expansion) and Kickstart 1.3 in its writable control "
         "store, as after its Kickstart disk.",
         {{"model", SettingValue(std::string("a1000"))}}},
        {"a500plus",
         "Amiga 500 Plus",
         "The ECS A500 with Kickstart 2.04 and 1 MB of chip RAM.",
         {{"model", SettingValue(std::string("a500plus"))}}},
        {"a600",
         "Amiga 600",
         "The A600 with Kickstart 2.05 and 1 MB of chip RAM.",
         {{"model", SettingValue(std::string("a600"))}}},
        {"a2000",
         "Amiga 2000",
         "The A2000 with Kickstart 1.3, 512 KB chip and 512 KB slow RAM.",
         {{"model", SettingValue(std::string("a2000"))}}},
        {"a1200",
         "Amiga 1200",
         "The AGA A1200 with its 68EC020, Kickstart 3.1 and 2 MB of chip RAM.",
         {{"model", SettingValue(std::string("a1200"))}}},
        {"a4000",
         "Amiga 4000",
         "The AGA A4000 with a 68EC030, Kickstart 3.1 and 2 MB of chip RAM.",
         {{"model", SettingValue(std::string("a4000"))}}},
        {"a3000",
         "Amiga 3000",
         "The A3000 with its 25 MHz 68030 and 68882, ECS, SCSI hard disk, flicker-free 31 kHz picture and "
         "Kickstart 2.04.",
         {{"model", SettingValue(std::string("a3000"))}}},
        {"a3000-superkickstart",
         "Amiga 3000, Kickstart from disk",
         "The first A3000s: a 1.4 boot ROM that loads Kickstart from the SuperKickstart disk in DF0 or the hard disk.",
         {{"model", SettingValue(std::string("a3000"))}, {"kickstart", SettingValue(std::string("1.4-a3000"))}}},
        {"a3000t", "Amiga 3000T", "The A3000 in its tower case.", {{"model", SettingValue(std::string("a3000t"))}}},
        {"cd32",
         "Amiga CD32",
         "The CD32 console: the A1200's AGA chips, Akiko and its double-speed CD drive.",
         {{"model", SettingValue(std::string("cd32"))}}},
        {"cdtv",
         "Commodore CDTV",
         "The CDTV: an A500's chips with 1 MB of chip RAM, Kickstart 1.3, its extended ROM and the DMAC's single-speed "
         "CD drive.",
         {{"model", SettingValue(std::string("cdtv"))}}},
        {"a500-a570",
         "Amiga 500 with the A570",
         "The A500 with the A501 and the A570 CD drive on its expansion port, for CDTV discs.",
         {{"model", SettingValue(std::string("a500"))}, {"cd_drive", SettingValue(std::string("a570"))}}},
        {"a500-replay",
         "Amiga 500 with an Action Replay",
         "The A500 with the A501 and Datel's Action Replay MK III in its expansion port.",
         {{"model", SettingValue(std::string("a500"))}, {"cartridge", SettingValue(std::string("ar3"))}}},
        {"whdload",
         "WHDLoad machine",
         "An A600 with 2 MB of Fast RAM, for games installed to the hard disk (WHDLoad packs).",
         {{"model", SettingValue(std::string("a600"))}, {"fast_ram", SettingValue(std::string("2048"))}}},
    };
  }

  std::span<const FirmwareRequirement> firmware() const override { return amiga_firmware(); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AmigaCore>(params);
  }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings = amiga::default_bindings();
    bindings["Remote Stop"] = "MediaStop";
    bindings["Remote Play"] = "MediaPlayPause";
    bindings["Remote Rewind"] = "MediaTrackPrevious";
    bindings["Remote Forward"] = "MediaTrackNext";
    bindings["Freeze"] = "Page Down"; // the Action Replay's button, as on the C64
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& amiga_factory() {
  static const AmigaFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
