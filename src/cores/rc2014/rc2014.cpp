// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// RFC2795's RC2014 of 2014: a Z80 computer that people build from kits, one module at a time. The Classic and the
// Mini II have 32K of RAM, a switchable 8K ROM and a 68B50 ACIA; the Pro has 64K, a pageable ROM, a Z80 SIO/2 and a
// CompactFlash socket; the Zed has the 512K ROM/RAM module and runs RomWBW. Its screen is a terminal on the first
// serial port, at 115,200 baud. docs/rc2014.md has the details.
//
//   ports (low byte)  10-17  CompactFlash (CS0, 8-bit)        80-83  SIO/2 (A control, A data, B control, B data)
//                     30, 38 pageable ROM: back, toggle      80-81  68B50 ACIA (control, data), decoded on A7-A6
//                     70-73  Zed page registers (78-7B too)  74      Zed paging enable (7C too)
//                     C0     DS1302 clock                     00      digital I/O (lights out, switches in)
//                     98,99  TMS9918A with MSX ports (BE,BF ColecoVision's)   D8,D0  sound card (A0-A2 MSX's)

#include "cores/rc2014/rc2014.h"

#include "common/hash.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/rc2014/memory.h"
#include "cores/rc2014/modules.h"
#include "cores/rc2014/serial.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/terminal_keyboard.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/program/intel_hex/intel_hex.h"
#include "devices/terminal/ascii_terminal/ascii_terminal.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using namespace vitrine::cores::rc2014;
using devices::AsciiTerminal;

constexpr int kCpuHz = 7'372'800;
constexpr int kFrameCycles = kCpuHz / 60;
constexpr std::size_t kRomFileLimit = 0x100000;
// The TMS9918A's dot clock (5.3693175 MHz) against the Z80's: 10,738,635 / 14,745,600.
constexpr std::int64_t kDotNumerator = 10'738'635;
constexpr std::int64_t kDotDenominator = 14'745'600;

// The terminal's picture inside its border, and the picture of the TMS9918A card beside it.
constexpr int kTerminalBorderX = 24;
constexpr int kTerminalBorderY = 9;
constexpr int kTerminalWidth = AsciiTerminal::kWidth + 2 * kTerminalBorderX;   // 688 raw dots
constexpr int kTerminalHeight = AsciiTerminal::kHeight + 2 * kTerminalBorderY; // 258
constexpr int kTerminalVirtualHeight = kTerminalHeight * 480 / AsciiTerminal::kHeight;
constexpr int kLedStrip = 16;
constexpr int kGap = 8;
// The TMS picture side by side: the card's 284 x visible_lines dots scaled to the terminal's dot grid so both keep
// their shape (the terminal's dot is tall; the card's is 16/7 as wide as it is high at 60 Hz).
constexpr int kBothTmsWidth = 698;
constexpr int kBothTmsHeight = 261;

constexpr int kPasteDelayFrames = 200; // let the loading script answer the boot prompt before a program is typed in

// The ANSI colours, black, red, green, yellow, blue, magenta, cyan and white: a PC's, as its terminal programs show them.
constexpr AsciiTerminal::Colours kAnsiColours = {0xFF000000u, 0xFFAA0000u, 0xFF00AA00u, 0xFFAA5500u,
                                                 0xFF0000AAu, 0xFFAA00AAu, 0xFF00AAAAu, 0xFFAAAAAAu};

constexpr std::uint8_t kSwitchBit = 1; // the digital I/O port's bits

enum class Model : std::uint8_t { kClassic, kMini, kPro, kZed };

struct FactoryRom {
  const char* value;
  const char* firmware_id;
  const char* label;
};
constexpr FactoryRom kFactoryRoms[] = {
    {"r0000009", "rc2014.r0000009", "r0000009: BASIC 32K + SCM 9 (ACIA)"},
    {"r0000009plus", "rc2014.r0000009plus", "r0000009plus: BASIC 32K + SCM 9, 128K (ACIA, Plus)"},
    {"00001000", "rc2014.00001000", "00001000: CP/M Monitor (ACIA)"},
    {"r0001000", "rc2014.r0001000", "r0001000: BASIC 32K + CP/M Monitor (ACIA)"},
    {"r0001009", "rc2014.r0001009", "r0001009: BASIC 32K + CP/M Monitor + SCM 9 (ACIA)"},
    {"k0001000", "rc2014.k0001000", "k0001000: BASIC 56K + CP/M Monitor (ACIA)"},
    {"k0000000", "rc2014.k0000000", "k0000000: BASIC 56K (ACIA, 8K)"},
    {"r0000000", "rc2014.r0000000", "r0000000: BASIC 32K (ACIA, 8K)"},
    {"24006000", "rc2014.24006000", "24006000: BASIC + CP/M Monitor (SIO/2, pageable)"},
    {"24886009", "rc2014.24886009", "24886009: BASIC + CP/M + SCM (SIO/2, pageable)"},
    {"r9.r90r9plus", "rc2014.r9.r90r9plus", "r9.r90r9plus: 128K Plus (ACIA)"},
    {"r0881099", "rc2014.r0881099", "r0881099: Mini II CP/M upgrade (SCM 88, ACIA)"},
    {"mini_ii_v1.2", "rc2014.mini_ii_v1.2", "Mini II v1.2 (BASIC loader, SCM)"},
    {"rc_1.512k", "rc2014.rc_1.512k", "RomWBW 2.9.1-pre5 RC_Std (Zed)"},
    {"rc_2.512k", "rc2014.rc_2.512k", "RomWBW 2.9.1-pre5 RC_Std with PPIDE"},
    {"rc_3.512k", "rc2014.rc_3.512k", "RomWBW 2.9.1-pre5 RC_Std with RTC"},
    {"rc_4.512k", "rc2014.rc_4.512k", "RomWBW 2.9.1-pre5 RC_Std with PPIDE and RTC"},
    {"rc_5.512k", "rc2014.rc_5.512k", "RomWBW 2.9.1-pre5 RC_Std with WDC Floppy"},
    {"rc_6.512k", "rc2014.rc_6.512k", "RomWBW 2.9.1-pre5 RC_Std with WDC Floppy and PPIDE"},
    {"rc_7.512k", "rc2014.rc_7.512k", "RomWBW 2.9.1-pre5 RC_Std with WDC Floppy and RTC"},
    {"rc_8.512k", "rc2014.rc_8.512k", "RomWBW 2.9.1-pre5 RC_Std with WDC Floppy, PPIDE and RTC"},
    {"rcz80_std_3_6_0", "rc2014.rcz80_std_3_6_0", "RomWBW 3.6.0 RCZ80 standard"},
    {"rcz180_nat_std_3_6_0", "rc2014.rcz180_nat_std_3_6_0", "RomWBW 3.6.0 RCZ180 native (not for the Z80)"},
};

const FactoryRom* find_rom(std::string_view value) {
  for (const FactoryRom& rom : kFactoryRoms) {
    if (rom.value == value) {
      return &rom;
    }
  }
  return nullptr;
}

std::string default_rom_value(Model model, bool cpm_upgrade) {
  switch (model) {
  case Model::kClassic: return "r0000009";
  case Model::kMini: return cpm_upgrade ? "r0881099" : "mini_ii_v1.2";
  case Model::kPro: return "24886009";
  case Model::kZed: return "rcz80_std_3_6_0";
  }
  return "r0000009";
}

Model model_of(std::string_view value) {
  if (value == "classic") {
    return Model::kClassic;
  }
  if (value == "mini") {
    return Model::kMini;
  }
  if (value == "zed") {
    return Model::kZed;
  }
  return Model::kPro;
}

// What the firmware manager knows of each factory ROM: id, what it is, whether a model needs it, and its file.
struct FirmwareEntry {
  const char* id;
  const char* description;
  bool required;
  const char* sha1;
  std::uint64_t size;
  const char* label;
};
constexpr FirmwareEntry kFirmware[] = {
    {"rc2014.r0000009",
     "RC2014 switchable ROM r0000009 (BASIC 32K ACIA + SCM 9), 64K",
     false, "40a030b931ebe6cca654ce056c228297f245b057", 65536, "R0000009.BIN"},
    {"rc2014.r0000009plus",
     "RC2014 Plus ROM r0000009plus (128K)",
     false, "3c4f9f984475095115e403f6431891ffd1d02ed1", 131072, "R0000009Plus.BIN"},
    {"rc2014.00001000",
     "RC2014 pageable ROM 00001000 (CP/M Monitor ACIA)",
     false, "e5f3b528e972f63cd243bd5057e7e7850436b671", 65536, "00001000.BIN"},
    {"rc2014.r0001000",
     "RC2014 switchable ROM r0001000 (BASIC 32K + CP/M Monitor ACIA)",
     false, "97c204ada65129ef61507faf74e29c8ec7a05064", 65536, "R0001000.BIN"},
    {"rc2014.r0001009",
     "RC2014 switchable ROM r0001009 (BASIC 32K + CP/M Monitor + SCM ACIA)",
     false, "0077ab5e669da6e95ed2f66c9e759067c4236e36", 65536, "R0001009.BIN"},
    {"rc2014.k0001000",
     "RC2014 switchable ROM k0001000 (BASIC 56K + CP/M Monitor ACIA)",
     false, "c1213316746a6e2a7d2030b283f75c4f3a9c177a", 65536, "K0001000.BIN"},
    {"rc2014.k0000000",
     "RC2014 BASIC 56K ACIA (8K Intel HEX)",
     false, "471ca07e1aea7bfc871ddbdf478a46f1dc779447", 19725, "K0000000.hex"},
    {"rc2014.r0000000",
     "RC2014 BASIC 32K ACIA (8K Intel HEX)",
     false, "cb148755ed8de1cd96ed3242ceed4ed957264cec", 19725, "R0000000.HEX"},
    {"rc2014.24006000",
     "RC2014 pageable ROM 24006000 (BASIC + CP/M Monitor SIO/2)",
     false, "ff5b3873abdcbe8ab48f62a9dbdf39314b938e89", 65536, "24006000.BIN"},
    {"rc2014.24886009",
     "RC2014 pageable ROM 24886009 (BASIC + CP/M + SCM88 + SCM9, SIO/2)",
     true, "e9ac663cb85de4e3e041bce444712c00f46b6eb2", 65536, "24886009.BIN"},
    {"rc2014.r9.r90r9plus",
     "RC2014 Plus ROM r9.r90r9plus (128K)",
     false, "4a620f759a5b03b4cbc2c2599a204535ef5f260e", 131072, "R9.R90R9plus.bin"},
    {"rc2014.r0881099",
     "RC2014 Mini II CP/M upgrade ROM r0881099 (SCM 88), 64K",
     false, "c96e9ebd6ce019c264aaea156532fcf807d4c74c", 65536, "R0881099.BIN"},
    {"rc2014.mini_ii_v1.2",
     "RC2014 Mini II ROM v1.2, 128K Intel HEX",
     false, "979352115a7a5e9b7465f8fca138cf378ebcce08", 368687, "Mini II v1.2.HEX"},
    {"rc2014.rc_1.512k",
     "RomWBW RC_Std 2.9.1-pre5 RC2014 kit ROM (Zed), 512K",
     false, "e9c0c79f873eecff9184836025c13915630274c5", 524288, "RC_1.512k.rom"},
    {"rc2014.rc_2.512k",
     "RomWBW RC_Std 2.9.1-pre5 with PPIDE, 512K",
     false, "34541851dc781033b00cdfbe445e1d91811da5c2", 524288, "RC_2.512k.rom"},
    {"rc2014.rc_3.512k",
     "RomWBW RC_Std 2.9.1-pre5 with RTC, 512K",
     false, "2b78bb5ad0595b63c95dc58d48c5144320237362", 524288, "RC_3.512k.rom"},
    {"rc2014.rc_4.512k",
     "RomWBW RC_Std 2.9.1-pre5 with PPIDE and RTC, 512K",
     false, "ae0407f0a605e9b1262ce00acf393c30fd87d1e4", 524288, "RC_4.512k.rom"},
    {"rc2014.rc_5.512k",
     "RomWBW RC_Std 2.9.1-pre5 with WDC Floppy, 512K",
     false, "57b21ce416a0a23e034c2efdb54f669f4b110878", 524288, "RC_5.512k.rom"},
    {"rc2014.rc_6.512k",
     "RomWBW RC_Std 2.9.1-pre5 with WDC Floppy and PPIDE, 512K",
     false, "9121ca4246c520169cca47fda07143de8e903b3e", 524288, "RC_6.512k.rom"},
    {"rc2014.rc_7.512k",
     "RomWBW RC_Std 2.9.1-pre5 with WDC Floppy and RTC, 512K",
     false, "b9ee93215d69c185d5af511a1105ee06e6474ff2", 524288, "RC_7.512k.rom"},
    {"rc2014.rc_8.512k",
     "RomWBW RC_Std 2.9.1-pre5 with WDC Floppy, PPIDE and RTC, 512K",
     false, "6e740224276b9d0ae32bb28095c8a8ccb47c38b5", 524288, "RC_8.512k.rom"},
    {"rc2014.rcz80_std_3_6_0",
     "RomWBW 3.6.0 RCZ80 standard, 512K",
     false, "087b3094ab250946cacfb2af8ea146b670da39bd", 524288, "rcz80_std_3_6_0.rom"},
    {"rc2014.rcz180_nat_std_3_6_0",
     "RomWBW 3.6.0 RCZ180 native, 512K (for the Z180 SC203, not the Z80)",
     false, "0b201b171770e3749c6e620c3ae0e38c67324c04", 524288, "rcz180_nat_std_3_6_0.rom"},
};

std::vector<std::uint8_t> required_firmware(const CoreCreateParams& params, const std::string& id) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data) {
    throw std::runtime_error("The RC2014 needs its ROM \"" + id + "\": see the firmware manager.");
  }
  return std::move(*data);
}

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
  return out;
}

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  return dot == std::string_view::npos ? std::string{} : lower(name.substr(dot + 1));
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "Which RC2014: the Classic (or Classic II), the Mini II, the Pro, or the Zed.", "pro",
               {{"classic", "RC2014 Classic / Classic II"},
                {"mini", "RC2014 Mini II"},
                {"pro", "RC2014 Pro"},
                {"zed", "RC2014 Zed"}});
    std::vector<SettingOption> roms{{"auto", "The model's own"}};
    for (const FactoryRom& rom : kFactoryRoms) {
      roms.push_back({rom.value, rom.label});
    }
    s.add_enum("rom", "ROM module", "Which factory ROM is fitted in the ROM module.", "auto", std::move(roms));
    s.add_bool("cpm_upgrade", "Mini CP/M Upgrade",
               "The Mini II's CP/M upgrade card: 64K of RAM, a pageable ROM and a CompactFlash socket.", false);
    s.add_enum("rom_bank", "ROM page (jumpers)", "The ROM module's jumpers: an 8K bank on the Classic and Mini, a 16K "
               "page on the Pro and the Mini's CP/M upgrade.", "auto",
               {{"auto", "As fitted"}, {"0", "0"}, {"1", "1"}, {"2", "2"}, {"3", "3"}, {"4", "4"}, {"5", "5"},
                {"6", "6"}, {"7", "7"}});
    s.add_enum("tms9918", "TMS9918A video card", "The video card, and whose ports it answers at.", "none",
               {{"none", "None"}, {"msx", "Yes, MSX ports (98/99)"}, {"coleco", "Yes, ColecoVision ports (BE/BF)"}});
    s.add_enum("ay", "Sound card", "The YM2149/AY-3-8910 sound card, and its ports.", "none",
               {{"none", "None"}, {"rc2014", "Yes, the RC2014 card (D8/D0)"}, {"msx", "Yes, MSX ports (A0/A1/A2)"}});
    s.add_bool("digital_io", "Digital I/O module", "Eight lights and eight switches at port 0.", false);
    s.add_bool("rtc", "Real-time clock", "A DS1302 clock at port C0, counting from the clock start.", false);
    s.add_string("clock_start", "Clock start",
                 "The date and time the real-time clock starts at, as YYYY-MM-DD HH:MM:SS. It counts emulated time "
                 "from there, never the host's, so a run repeats.",
                 "2014-01-01 00:00:00");
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("display", "Screen", "What the picture shows: the terminal, the TMS9918A card, or both side by side.",
               "terminal", {{"terminal", "Terminal"}, {"tms", "TMS9918A card"}, {"both", "Both side by side"}});
    s.add_enum("phosphor", "Screen colour", "The colour of the terminal's phosphor.", "Green",
               {{"Green", "Green"}, {"White", "White"}, {"Amber", "Amber"}});
    s.add_int("volume", "Terminal bell", "The volume of the terminal's bell.", 50, 0, 100);
    s.add_int("ay_volume", "Sound card", "The volume of the sound card.", 70, 0, 100);
    return s;
  }();
  return schema;
}

// A CompactFlash card: an AtaImage, queued like any medium, written back as its image when the machine has changed it.
class CfSlot final : public QueuedSlot<std::shared_ptr<devices::AtaImage>> {
public:
  using Written = emu::MediaBay::Written;
  using Apply = std::function<void(std::shared_ptr<devices::AtaImage> image, bool restored)>;

  CfSlot(emu::MediaSlot slot, Apply apply) : QueuedSlot(std::move(slot)), apply_(std::move(apply)) {}

  // The card that is in, or null.
  [[nodiscard]] const devices::AtaImage* current_image() const {
    const auto* entry = queue_.current_entry();
    return entry != nullptr ? entry->value.get() : nullptr;
  }

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    std::string error;
    auto opened = devices::AtaImage::open(std::move(image), &error);
    if (!opened) {
      throw std::runtime_error("Not a CompactFlash card or hard disk image: " + error);
    }
    return enqueue(std::move(name), hash, std::make_shared<devices::AtaImage>(std::move(*opened)));
  }

  [[nodiscard]] std::optional<Written> written(std::size_t index) const override {
    if (index >= queue_.size()) {
      return std::nullopt;
    }
    const auto& entry = queue_.entries()[index];
    if (!entry.value || entry.value->written_sectors() == 0) {
      return std::nullopt;
    }
    const auto dot = entry.name.rfind('.');
    const std::string ext = dot == std::string::npos ? std::string("img") : lower(entry.name.substr(dot + 1));
    return Written{entry.value->contents(), ext, false, {}};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("slot_cf", 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        if (entry.value) {
          entry.value->sync_state(archive);
        }
      }
    });
  }

private:
  void changed(bool restored) override {
    const auto* entry = queue_.current_entry();
    apply_(entry != nullptr ? entry->value : nullptr, restored);
  }

  Apply apply_;
};

// A CP/M-IDE drive A: the kit's card layout: 16K of CP/M system (from `system`, or empty), the directory of 512
// entries from 0x4000 and the data in 4K blocks from 0x8000. The program is the drive's one file.
std::vector<std::uint8_t> make_cpm_card(std::span<const std::uint8_t> program, std::string_view name,
                                        std::span<const std::uint8_t> system) {
  constexpr std::size_t kDriveBytes = 8 * 1024 * 1024;
  constexpr std::size_t kSystemBytes = 0x4000;
  constexpr std::size_t kDirectoryAt = 0x4000;
  constexpr std::size_t kDataAt = 0x8000; // block 4: blocks 0-3 are the directory
  constexpr std::size_t kBlockBytes = 4096;
  constexpr std::size_t kEntryBytes = 32;
  constexpr std::size_t kEntries = 512;
  constexpr std::size_t kBlocksPerEntry = 8; // 16-bit block numbers: 32K to an entry, which is two of CP/M's extents
  constexpr std::size_t kMostBytes = 0xFF00; // a program starts at 0100
  if (program.size() > kMostBytes) {
    throw std::runtime_error("A CP/M program is at most 64K.");
  }
  std::vector<std::uint8_t> card(kDriveBytes, 0xE5);
  if (system.size() >= kSystemBytes) {
    std::copy_n(system.begin(), kSystemBytes, card.begin());
  }
  for (std::size_t i = 0; i < kEntries * kEntryBytes; ++i) {
    card[kDirectoryAt + i] = static_cast<std::uint8_t>(i % kEntryBytes == 0 ? 0xE5 : 0x20);
  }
  // the name: eight letters and three, capitals
  std::string file(name);
  if (const auto slash = file.find_last_of("/\\"); slash != std::string::npos) {
    file.erase(0, slash + 1);
  }
  file = lower(file);
  std::string extension = "com";
  if (const auto dot = file.rfind('.'); dot != std::string::npos) {
    extension = file.substr(dot + 1);
    file.erase(dot);
  }
  file = file.substr(0, 8);
  extension = extension.substr(0, 3);
  while (file.size() < 8) {
    file += ' ';
  }
  while (extension.size() < 3) {
    extension += ' ';
  }
  const std::size_t records = (program.size() + 127) / 128;
  const std::size_t blocks = (program.size() + kBlockBytes - 1) / kBlockBytes;
  constexpr std::size_t kExtentRecords = 128;
  constexpr std::size_t kEntryRecords = kBlocksPerEntry * kBlockBytes / 128;
  for (std::size_t n = 0; n == 0 || n * kEntryRecords < records; ++n) {
    std::array<std::uint8_t, kEntryBytes> entry{}; // of user 0
    for (std::size_t i = 0; i < 11; ++i) {
      const char c = i < 8 ? file[i] : extension[i - 8];
      entry[1 + i] = static_cast<std::uint8_t>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    }
    const std::size_t here = std::min(records - n * kEntryRecords, kEntryRecords);
    const std::size_t last = here > kExtentRecords ? 1 : 0; // the second extent of the entry is in use
    entry[12] = static_cast<std::uint8_t>(n * 2 + last);
    entry[15] = static_cast<std::uint8_t>(here - last * kExtentRecords);
    for (std::size_t i = 0; i < kBlocksPerEntry && n * kBlocksPerEntry + i < blocks; ++i) {
      entry[16 + i * 2] = static_cast<std::uint8_t>(4 + n * kBlocksPerEntry + i);
    }
    std::ranges::copy(entry, card.begin() + static_cast<std::ptrdiff_t>(kDirectoryAt + n * kEntryBytes));
  }
  std::copy(program.begin(), program.end(), card.begin() + kDataAt);
  return card;
}

// The terminal's screen as characters, for the debugger and the tests: 24 rows of 80.
class TerminalDomain final : public emu::MemoryDomain {
public:
  explicit TerminalDomain(const AsciiTerminal& terminal) : terminal_(terminal) {}
  [[nodiscard]] std::string_view name() const override { return "Terminal"; }
  [[nodiscard]] std::uint64_t size() const override {
    return static_cast<std::uint64_t>(AsciiTerminal::kRows * AsciiTerminal::kColumns);
  }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    const auto at = static_cast<std::size_t>(address % size());
    return static_cast<std::uint8_t>(terminal_.character(static_cast<int>(at) / AsciiTerminal::kColumns,
                                                          static_cast<int>(at) % AsciiTerminal::kColumns));
  }
  void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}

private:
  const AsciiTerminal& terminal_;
};

class Rc2014;

struct Link {
  Rc2014* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Rc2014 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Rc2014(const CoreCreateParams& params)
      : MachineBase("RC2014", kCpuHz, kFrameCycles), link_{this}, cpu_(link_),
        kind_(model_of(params.sync_settings.get_string("model"))),
        cpm_upgrade_(params.sync_settings.get_bool("cpm_upgrade")),
        memory_(module_kind(), rom_bank_of(params.sync_settings), {}),
        keyboard_(controller_),
        cf_slot_({"cf", "CompactFlash", {"img", "cf", "ide"}, true}, [this](std::shared_ptr<devices::AtaImage> image,
                                                                           bool /*restored*/) {
          ata_.attach(image.get());
          cf_image_ = std::move(image);
        }),
        program_slot_(
            {"program", "Program (.hex, .bas, .com)", {"hex", "bas", "com"}, false},
            [](std::span<const std::uint8_t> image, const std::string& name) {
              const std::string ext = extension_of(name);
              if (image.empty()) {
                return;
              }
              if (ext == "hex") {
                if (!devices::read_intel_hex(image)) {
                  throw std::runtime_error("Not a program in Intel's hexadecimal format, or a damaged one.");
                }
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              apply_program(image, name, restored);
            }),
        rom_slot_(
            {"rom", "ROM module (its place)", {"rom", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kRomFileLimit) {
                throw std::runtime_error("Not a ROM image.");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              std::vector<std::uint8_t> rom(image.begin(), image.end());
              if (rom.empty()) {
                memory_.set_rom(firmware_rom_);
              } else {
                memory_.set_rom(std::move(rom));
              }
              if (!restored) {
                reset_line();
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { memory_.poke_ram(address, value); }),
        ram_domain_("RAM", std::span<std::uint8_t>{}) {
    const auto& sync = params.sync_settings;
    use_sio_ = kind_ == Model::kPro || kind_ == Model::kZed;
    cf_fitted_ = kind_ == Model::kPro || kind_ == Model::kZed || (kind_ == Model::kMini && cpm_upgrade_);
    tms_on_ = sync.get_string("tms9918") != "none";
    ay_on_ = sync.get_string("ay") != "none";
    dio_on_ = sync.get_bool("digital_io");
    rtc_on_ = sync.get_bool("rtc");
    display_ = Display::kTerminal;

    // the ROM module
    const std::string wanted =
        sync.get_string("rom") == "auto" ? default_rom_value(kind_, cpm_upgrade_) : sync.get_string("rom");
    const FactoryRom* rom_entry = find_rom(wanted);
    if (rom_entry == nullptr) {
      throw std::runtime_error("No such factory ROM: " + wanted);
    }
    auto bytes = required_firmware(params, rom_entry->firmware_id);
    if (bytes.size() >= 2 && bytes[0] == ':') {
      firmware_rom_ = read_hex_image(bytes);
    } else {
      firmware_rom_ = std::move(bytes);
    }
    // The memory module is built now that its ROM is known.
    memory_.set_rom(firmware_rom_);

    if (tms_on_) {
      tms_.configure(sync.get_string("tms9918") == "coleco" ? TmsCard::Ports::kColeco : TmsCard::Ports::kMsx);
    }
    if (ay_on_) {
      ay_.configure(sync.get_string("ay") == "msx" ? AyCard::Ports::kMsx : AyCard::Ports::kRc2014, kCpuHz,
                    kFrameCycles);
    }
    if (rtc_on_) {
      const auto start = Calendar::from_text(sync.get_string("clock_start"));
      start_time_ = start ? *start : Calendar{};
    }

    add_power_buttons();
    display_button_ = controller_.add_button("Switch Screen", "Display");
    if (dio_on_) {
      for (int i = 0; i < 8; ++i) {
        switch_button_[static_cast<std::size_t>(i)] =
            controller_.add_button("Switch " + std::to_string(i + 1), "Digital I/O");
      }
    }
    if (cf_fitted_) {
      bay_.attach(cf_slot_);
    }
    bay_.attach(program_slot_);
    bay_.attach(rom_slot_);

    framebuffer_.resize(static_cast<std::size_t>(kTerminalWidth + kGap + kBothTmsWidth) *
                        (kBothTmsHeight + kLedStrip));
    ram_domain_.rebind(memory_.ram());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  Rc2014(const Rc2014&) = delete;
  Rc2014& operator=(const Rc2014&) = delete;

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    ++frames_;
    sample_input(input);
    polled_ = true; // the terminal's keyboard is on the line all the time
    while (frame_cycle_ < frame_cycles_) {
      if (reset_held_) {
        advance_clock(1);
        continue;
      }
      cpu_.FlagI = interrupts();
      cpu_.ExecuteOne();
      advance_clock(1);
      if (use_sio_) {
        sio_.run_to(clock_, &terminal_);
      } else {
        acia_.run_to(clock_, &terminal_);
      }
      feed_paste();
      if (rtc_on_) {
        rtc_.run_to(clock_);
      }
    }
    if (tms_on_) {
      tms_.run_to(dot());
    }
    if (ay_on_) {
      ay_.end_frame(synth_);
    }
    if (terminal_.take_bell()) {
      bell_.ring(clock_);
    }
    bell_.run_to(clock_, clock_ - frame_cycle_, synth_);
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), view_width_, view_height_, view_width_, virtual_width_, virtual_height_, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const std::string& phosphor = settings.get_string("phosphor");
    const std::uint32_t colour =
        phosphor == "White" ? 0xFFE8F0F4u : phosphor == "Amber" ? 0xFFFFB02Fu : 0xFF5CF27Au;
    inks_ = {0xFF000000u, shade(colour, 55), colour};
    bell_.set_volume(static_cast<int>(settings.get_int("volume")));
    if (ay_on_) {
      ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    }
    const std::string& wanted = settings.get_string("display");
    display_ = wanted == "tms" ? Display::kTms : wanted == "both" ? Display::kBoth : Display::kTerminal;
    if (!tms_on_) {
      display_ = Display::kTerminal;
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("rc2014", 1, [&] {
      memory_.sync_state(archive);
      cpu_.sync_state(archive);
      archive.sync("interrupt_vector", interrupt_vector_);
      archive.sync("reti_last", reti_.last());
      archive.sync("display", display_);
      archive.sync("display_held", display_held_);
      if (use_sio_) {
        sio_.sync_state(archive);
      } else {
        acia_.sync_state(archive);
      }
      terminal_.sync_state(archive);
      keyboard_.sync_state(archive);
      bell_.sync_state(archive);
      archive.sync_vector("paste", paste_);
      archive.sync("paste_index", paste_index_);
      archive.sync("paste_start", paste_start_frame_);
      archive.sync("frames", frames_);
      if (tms_on_) {
        tms_.sync_state(archive);
      }
      if (ay_on_) {
        ay_.sync_state(archive);
      }
      if (dio_on_) {
        dio_.sync_state(archive);
      }
      if (rtc_on_) {
        rtc_.sync_state(archive);
      }
      if (cf_fitted_) {
        cf_slot_.sync_state(archive);
        ata_.sync_state(archive);
      }
      program_slot_.sync_state(archive);
      rom_slot_.sync_state(archive);
    });
  }

private:
  enum class Display : std::uint8_t { kTerminal, kTms, kBoth };

  // ---- the bus ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return memory_.read(address); }

  [[nodiscard]] bool interrupts() const {
    if (tms_on_ && tms_.interrupt()) {
      return true;
    }
    return use_sio_ ? sio_.interrupt_request() : acia_.irq();
  }

  [[nodiscard]] std::int64_t dot() const { return clock_ * kDotNumerator / kDotDenominator; }

  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (!use_sio_ && (low & 0xC0) == 0x80) {
      return acia_.read(low & 1);
    }
    if (use_sio_ && (low & 0xF8) == 0x80) {
      const int index = low & 3;
      return sio_.read((index >> 1) & 1, (index & 1) == 0);
    }
    if (cf_fitted_ && (low & 0x7F) >= 0x10 && (low & 0x7F) <= 0x17) {
      return static_cast<std::uint8_t>(ata_.read(devices::AtaDevice::Block::Command, low & 7));
    }
    if (rtc_on_ && (low & 0xFC) == 0xC0) {
      rtc_.run_to(clock_);
      return rtc_.read_control();
    }
    if (dio_on_ && low == 0x00) {
      return dio_.read();
    }
    if (tms_on_ && tms_.handles(low)) {
      return tms_.read(low, dot());
    }
    if (ay_on_) {
      std::uint8_t value = 0xFF;
      if (ay_.read(low, value)) {
        return value;
      }
    }
    return 0xFF;
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (memory_.port_write(port, value)) {
      return;
    }
    if (!use_sio_ && (low & 0xC0) == 0x80) {
      acia_.write(low & 1, value);
      return;
    }
    if (use_sio_ && (low & 0xF8) == 0x80) {
      const int index = low & 3;
      sio_.write((index >> 1) & 1, (index & 1) == 0, value);
      return;
    }
    if (cf_fitted_ && (low & 0x7F) >= 0x10 && (low & 0x7F) <= 0x17) {
      ata_.write(devices::AtaDevice::Block::Command, low & 7, value);
      return;
    }
    if (rtc_on_ && (low & 0xFC) == 0xC0) {
      rtc_.run_to(clock_);
      rtc_.write_control(value);
      return;
    }
    if (dio_on_ && low == 0x00) {
      dio_.write(value);
      return;
    }
    if (tms_on_ && tms_.handles(low)) {
      tms_.write(low, value, dot());
      return;
    }
    if (ay_on_) {
      static_cast<void>(ay_.write(low, value, sound_time(), synth_));
    }
  }

  // ---- the buttons ----
  void sample_input(const InputFrame& input) {
    if (auto character = keyboard_.sample(input)) {
      switch (*character) {
      case TerminalKeyboard::kUp: terminal_.send_arrow(AsciiTerminal::Arrow::kUp); break;
      case TerminalKeyboard::kDown: terminal_.send_arrow(AsciiTerminal::Arrow::kDown); break;
      case TerminalKeyboard::kRight: terminal_.send_arrow(AsciiTerminal::Arrow::kRight); break;
      case TerminalKeyboard::kLeft: terminal_.send_arrow(AsciiTerminal::Arrow::kLeft); break;
      default: terminal_.send(*character); break;
      }
    }
    const bool display_down = input.pressed(display_button_);
    if (display_down && !display_held_ && tms_on_) {
      display_ = display_ == Display::kTerminal ? Display::kTms
                 : display_ == Display::kTms    ? Display::kBoth
                                                : Display::kTerminal;
    }
    display_held_ = display_down;
    if (dio_on_) {
      std::uint8_t switches = 0;
      for (std::size_t i = 0; i < 8; ++i) {
        if (input.pressed(switch_button_[i])) {
          switches = static_cast<std::uint8_t>(switches | (kSwitchBit << i));
        }
      }
      dio_.set_switches(switches);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    memory_.power_on();
    terminal_.reset();
    keyboard_.reset();
    acia_.power_on();
    sio_.power_on();
    if (tms_on_) {
      tms_.power_on();
    }
    if (ay_on_) {
      ay_.power_on();
    }
    if (dio_on_) {
      dio_.power_on();
    }
    if (rtc_on_) {
      rtc_.power_on(start_time_, clock_);
    }
    cpu_.Reset();
    interrupt_vector_ = 0xFF;
    reti_.last() = 0;
    paste_.clear();
    paste_index_ = 0;
    paste_start_frame_ = 0;
  }

  void reset_line() override {
    memory_.reset_paging();
    cpu_.ResetLine();
    acia_.power_on();
    sio_.power_on();
    if (tms_on_) {
      tms_.power_on();
    }
    if (ay_on_) {
      ay_.power_on();
    }
    interrupt_vector_ = 0xFF;
    reti_.last() = 0;
    paste_index_ = 0;
    paste_.clear();
  }

  // ---- the program slot ----
  void apply_program(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    if (image.empty()) {
      paste_.clear();
      paste_index_ = 0;
      return;
    }
    const std::string ext = extension_of(name);
    if (ext == "hex") {
      if (restored) {
        return; // the memory and the processor are in the state already
      }
      const auto hex = devices::read_intel_hex(image);
      if (!hex) {
        throw std::runtime_error("Not a program in Intel's hexadecimal format, or a damaged one.");
      }
      memory_.prepare_program();
      for (const auto& part : hex->parts) {
        for (std::size_t i = 0; i < part.bytes.size(); ++i) {
          memory_.poke_ram(static_cast<std::uint16_t>(part.address + i), part.bytes[i]);
        }
      }
      start_program(hex->start != 0 ? hex->start : hex->lowest());
      return;
    }
    if (ext == "bas") {
      if (restored) {
        return;
      }
      paste_.clear();
      for (std::size_t i = 0; i < image.size(); ++i) {
        const std::uint8_t c = image[i];
        if (c == '\r') {
          paste_.push_back('\r');
          if (i + 1 < image.size() && image[i + 1] == '\n') {
            ++i;
          }
        } else if (c == '\n') {
          paste_.push_back('\r');
        } else if (c < 0x80) {
          paste_.push_back(c);
        }
      }
      if (!paste_.empty() && paste_.back() != '\r') {
        paste_.push_back('\r');
      }
      paste_index_ = 0;
      paste_start_frame_ = frames_ + kPasteDelayFrames;
      return;
    }
    if (ext == "com") {
      if (restored) {
        return;
      }
      if (!cf_fitted_) {
        throw std::runtime_error("This RC2014 has no CompactFlash socket for the CP/M card a .com program goes on.");
      }
      // Beside CP/M: the CP/M system already in the socket's card (if one is), with the program as drive A's file.
      std::vector<std::uint8_t> system(0x4000, 0);
      if (const devices::AtaImage* current = cf_slot_.current_image()) {
        std::array<std::uint8_t, devices::AtaImage::kSectorSize> sector{};
        for (std::uint32_t lba = 0; lba < system.size() / devices::AtaImage::kSectorSize; ++lba) {
          if (!current->read(lba, sector)) {
            break;
          }
          std::copy(sector.begin(), sector.end(),
                    system.begin() + static_cast<std::ptrdiff_t>(lba * devices::AtaImage::kSectorSize));
        }
      }
      auto card = make_cpm_card(image, name, system);
      const auto index = bay_.add(0, std::move(card), name);
      bay_.select(0, index);
      return;
    }
  }

  void start_program(std::uint16_t start) {
    cpu_.Reset();
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, start);
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, 0xFF00);
    sio_.power_on();
    acia_.power_on();
    interrupt_vector_ = 0xFF;
    reti_.last() = 0;
    paste_.clear();
    paste_index_ = 0;
  }

  // Puts the bytes of a .bas program into the terminal's input as fast as the machine takes them: the serial chip's
  // RTS holds them back while its buffer is full.
  void feed_paste() {
    if (paste_index_ >= paste_.size() || frames_ < paste_start_frame_) {
      return;
    }
    if (!terminal_.has_output()) {
      terminal_.send(paste_[paste_index_++]);
    }
  }

  // ---- the picture ----
  void draw() {
    const bool tms_shown = tms_on_ && display_ != Display::kTerminal;
    const bool terminal_shown = !tms_on_ || display_ != Display::kTms;
    const int strip = dio_on_ && terminal_shown ? kLedStrip : 0;
    if (!terminal_shown) {
      // only the card: its dots as they are
      const int width = TmsCard::width();
      const int height = tms_.height();
      std::copy_n(tms_.pixels(), static_cast<std::size_t>(width) * height, framebuffer_.begin());
      view_width_ = width;
      view_height_ = height;
      virtual_width_ = width * 16 / 7;
      virtual_height_ = height * 2;
      return;
    }
    const int tms_width = tms_shown ? kBothTmsWidth : 0;
    const int tms_height = tms_shown ? kBothTmsHeight : 0;
    const int canvas_width = kTerminalWidth + (tms_shown ? kGap + kBothTmsWidth : 0);
    const int canvas_height = std::max(kTerminalHeight + strip, tms_height);
    const int terminal_top = (canvas_height - (kTerminalHeight + strip)) / 2;
    std::fill_n(framebuffer_.begin(), static_cast<std::size_t>(canvas_width) * canvas_height, 0xFF000000u);
    // the terminal, inside its border
    std::uint32_t* terminal_pixels =
        framebuffer_.data() + static_cast<std::ptrdiff_t>(terminal_top + kTerminalBorderY) * canvas_width +
        kTerminalBorderX;
    terminal_.draw(terminal_pixels, canvas_width, inks_, (frames_ & 16) == 0, &kAnsiColours);
    // its border (the draw only wrote the characters)
    if (strip > 0) {
      const int y = terminal_top + kTerminalHeight;
      for (int x = 0; x < kTerminalWidth; ++x) {
        framebuffer_[static_cast<std::size_t>(y) * canvas_width + x] = inks_[0];
      }
      for (int i = 0; i < 8; ++i) {
        const bool lit = ((dio_.leds() >> i) & 1) != 0;
        const int led_x = 12 + i * 24;
        for (int dy = 2; dy < kLedStrip - 2; ++dy) {
          for (int dx = 0; dx < 16; ++dx) {
            framebuffer_[static_cast<std::size_t>(y + dy) * canvas_width + led_x + dx] = lit ? inks_[2] : inks_[1];
          }
        }
      }
    }
    if (tms_shown) {
      const int tms_h = tms_.height();
      const std::uint32_t* source = tms_.pixels();
      const int left = kTerminalWidth + kGap;
      for (int y = 0; y < tms_height; ++y) {
        const int sy = std::min(y * tms_h / tms_height, tms_h - 1);
        std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(y) * canvas_width + left;
        for (int x = 0; x < tms_width; ++x) {
          out[x] = source[static_cast<std::size_t>(sy) * TmsCard::width() + x * TmsCard::width() / tms_width];
        }
      }
    }
    view_width_ = canvas_width;
    view_height_ = canvas_height;
    virtual_width_ = canvas_width * 640 / kTerminalWidth;
    virtual_height_ = canvas_height * 480 / kTerminalHeight;
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"terminal"}; }

  // ---- settings help ----
  [[nodiscard]] Machine module_kind() const {
    switch (kind_) {
    case Model::kClassic: return Machine::kClassic;
    case Model::kMini: return cpm_upgrade_ ? Machine::kMiniCpm : Machine::kMini;
    case Model::kPro: return Machine::kPro;
    case Model::kZed: return Machine::kZed;
    }
    return Machine::kPro;
  }
  [[nodiscard]] std::size_t rom_bank_of(const SettingsValues& sync) const {
    const std::string& bank = sync.get_string("rom_bank");
    if (bank == "auto") {
      if (kind_ == Model::kPro || (kind_ == Model::kMini && cpm_upgrade_)) {
        return 1; // the Pro's jumpers: A14 on, A15 off: the second 16K page (SCM 88)
      }
      return 0;
    }
    return static_cast<std::size_t>(std::stoi(bank)) & 7;
  }

  static std::uint32_t shade(std::uint32_t colour, std::uint32_t percent) {
    std::uint32_t out = 0xFF000000u;
    for (int shift = 0; shift < 24; shift += 8) {
      out |= ((colour >> shift & 0xFF) * percent / 100) << shift;
    }
    return out;
  }

  Link link_;
  Cpu cpu_;

  Model kind_;
  bool cpm_upgrade_;
  bool use_sio_ = false;
  bool cf_fitted_ = false;
  bool tms_on_ = false;
  bool ay_on_ = false;
  bool dio_on_ = false;
  bool rtc_on_ = false;

  Memory memory_;
  std::vector<std::uint8_t> firmware_rom_;

  AciaSerial acia_;
  SioSerial sio_;
  AsciiTerminal terminal_{AsciiTerminal::Type::kAnsi};
  TerminalKeyboard keyboard_;
  devices::TerminalBell bell_{kCpuHz};
  TmsCard tms_;
  AyCard ay_;
  DigitalIo dio_;
  Ds1302 rtc_;
  Calendar start_time_;
  devices::AtaDevice ata_;
  std::shared_ptr<devices::AtaImage> cf_image_;
  CfSlot cf_slot_;
  ImageSlot program_slot_;
  ImageSlot rom_slot_;
  SlotBay bay_;

  std::vector<std::uint8_t> paste_;
  std::size_t paste_index_ = 0;
  std::uint64_t paste_start_frame_ = 0;
  std::uint64_t frames_ = 0;

  bool display_held_ = false;
  Display display_ = Display::kTerminal;
  std::array<std::size_t, 8> switch_button_{};
  std::size_t display_button_ = 0;
  std::uint8_t interrupt_vector_ = 0xFF;
  cpm::RetiWatch reti_;

  AsciiTerminal::Inks inks_{0xFF000000u, 0xFF1E3A2Au, 0xFF5CF27Au};
  std::vector<std::uint32_t> framebuffer_;
  int view_width_ = kTerminalWidth;
  int view_height_ = kTerminalHeight;
  int virtual_width_ = kTerminalWidth * 640 / kTerminalWidth;
  int virtual_height_ = kTerminalVirtualHeight;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  TerminalDomain terminal_domain_{terminal_};
};

// ---- Link ----
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t opcode = machine_->memory_.read(address);
  if (machine_->reti_.fetched(opcode) && machine_->use_sio_) {
    machine_->sio_.reti();
  }
  return opcode;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->memory_.read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->memory_.write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->interrupt_vector_; }
void Link::IRQACKCallback() {
  if (machine_->use_sio_) {
    if (machine_->sio_.interrupt_request()) {
      machine_->interrupt_vector_ = machine_->sio_.acknowledge();
      return;
    }
  }
  machine_->interrupt_vector_ = 0xFF;
}

class Rc2014Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rc2014",
                                "",
                                "RC2014",
                                "RC2014",
                                "RFC2795 Ltd (Spencer Owen); Vitrine contributors",
                                "A Z80 computer built from kit modules: the Classic, the Mini II, the Pro and the Zed, "
                                "with BASIC or CP/M on a terminal and a CompactFlash card.",
                                "RFC2795",
                                2014};
    return kInfo;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"classic", "RC2014 Classic", "Z80, 32K of RAM, a switchable ROM and a 68B50 ACIA.",
             {{"model", SettingValue(std::string("classic"))}}},
            {"mini", "RC2014 Mini II", "One board: Z80, 32K, ROM and ACIA; its CP/M upgrade adds 64K and a CF socket.",
             {{"model", SettingValue(std::string("mini"))}}},
            {"pro", "RC2014 Pro", "64K, a pageable ROM, an SIO/2 and a CompactFlash card with CP/M 2.2.",
             {{"model", SettingValue(std::string("pro"))}}},
            {"zed", "RC2014 Zed", "512K of ROM and RAM, an SIO/2, a CF card, the sound and video cards and the clock.",
             {{"model", SettingValue(std::string("zed"))}}}};
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override {
    return {"rom", "cpm_upgrade", "rom_bank", "tms9918", "ay", "digital_io", "rtc"};
  }

  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"tms9918", SettingValue(model == "zed" ? "msx" : "none")},
            {"ay", SettingValue(model == "zed" ? "rc2014" : "none")},
            {"digital_io", SettingValue(model == "zed")},
            {"rtc", SettingValue(model == "zed")}};
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "Zilog Z80, 7.3728 MHz";
    static constexpr const char* kVideo = "a serial terminal, 80x24 at 115,200 baud";
    static constexpr ModelParts kParts[] = {
        {"classic", kCpu, kVideo, "the terminal's bell", "32K", "the ROM module's 8K bank; .hex programs; a .rom"},
        {"mini", kCpu, kVideo, "the terminal's bell", "32K, 64K with the CP/M upgrade",
         "ROM module; a CompactFlash card with the CP/M upgrade; .hex programs"},
        {"pro", kCpu, kVideo, "the terminal's bell", "64K", "a pageable ROM; a CompactFlash card; .hex programs"},
        {"zed", kCpu, kVideo, "the terminal's bell, optional TMS9918A and AY sound card",
         "512K of RAM and 512K of ROM", "a 512K ROM module; a CompactFlash card; .hex programs"},
    };
    return kParts;
  }

  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kList = [] {
      std::vector<FirmwareRequirement> list;
      for (const FirmwareEntry& entry : kFirmware) {
        list.push_back({entry.id,
                        entry.description,
                        entry.required,
                        {{entry.sha1, entry.size, entry.label, KnownDump::Status::Ideal}}});
      }
      return list;
    }();
    return kList;
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return TerminalKeyboard::bindings();
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Rc2014>(params);
  }
};

} // namespace

const CoreFactory& rc2014_factory() {
  static const Rc2014Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
