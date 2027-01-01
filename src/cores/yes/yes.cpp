// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Philips's :YES (1985), from Philips Austria: an 80186 at 8 MHz with Digital Research's DOS Plus on its disk. It runs
// MS-DOS programs that keep to DOS and the BIOS, but its hardware isn't a PC's:
//
//   400  8256: serial port, printer, timers, interrupts      580  drive select   5A0  keyboard
//   480  WD2797: the floppy controller                       5C0  palette        5E0  picture, beeper, monitor
//   500  HD6845S                                             600  the Professional Expansion Board
//
// How they are wired was read from the BIOS, with John Elliott's description of the machine (seasip.info) and MAME's
// skeleton driver (src/mame/skeleton/yes.cpp, BSD-3-Clause, Carl) for the ports and the ROMs' places. See
// docs/philips-yes.md.

#include "cores/yes/yes.h"

#include "cores/shared/i80186_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "cores/yes/keyboard.h"
#include "cores/yes/video.h"
#include "devices/io/i8256/i8256.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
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

constexpr int kClockHz = 8'000'000;
constexpr int kMuartClocks = 4; // the 8256's 2 MHz
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x10000;
constexpr std::uint32_t kRomStart = 0xF0000;

struct RomPart {
  const char* id;
  const char* description;
  const char* sha1;
  std::size_t size;
};
constexpr RomPart kEvenRom{"yes.rom.even", "Philips :YES: ROM, even bytes (23494)",
                           "63af83c4055395a086c014f66dabbac1a728fb14", 0x8000};
constexpr RomPart kOddRom{"yes.rom.odd", "Philips :YES: ROM, odd bytes (23484)",
                          "f888f3c291c405f6cb873b5f8ba00eb638947cbb", 0x8000};
constexpr RomPart kCharacterRom{"yes.characters", "Philips :YES: characters (23502)",
                                "87c3a6cb7fbe982f88abb85426785228c2b33bb7", 0x2000};

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomPart& part) {
  auto data = params.firmware ? params.firmware(part.id) : std::nullopt;
  if (!data || data->size() != part.size) {
    throw std::runtime_error(std::string("The :YES needs its firmware (") + part.id + "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<std::uint8_t> load_system_rom(const CoreCreateParams& params) {
  const auto even = load_rom(params, kEvenRom);
  const auto odd = load_rom(params, kOddRom);
  std::vector<std::uint8_t> rom(kRomBytes);
  for (std::size_t i = 0; i < even.size(); ++i) {
    rom[i * 2] = even[i];
    rom[i * 2 + 1] = odd[i];
  }
  return rom;
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  const std::string kilobytes = params.sync_settings.get_string("memory");
  return (kilobytes == "128" ? 128 : kilobytes == "256" ? 256 : 640) * kKilobyte;
}

// The monitors, by the number that the BIOS reads. The CRTC gets another timing for each. Its clock is taken to be
// 14.31818 MHz over sixteen, which gives every one of them about the line and picture rates it was made for.
struct Monitor {
  std::string_view id;
  int number;
  int characters; // in a line of the text mode that the BIOS starts in, all of it
  int lines;      // in such a picture
};
constexpr std::array<Monitor, 4> kMonitors = {{
    {"colour", 0, 55, 283},
    {"mono", 1, 49, 380},
    {"composite", 2, 57, 312},
    {"scart", 3, 57, 312},
}};
constexpr std::int64_t kDotNumerator = 315; // the CRTC's characters in this many of the CPU's clocks:
constexpr std::int64_t kDotDenominator = 2816;

const Monitor& monitor_of(const CoreCreateParams& params) {
  const std::string wanted = params.sync_settings.get_string("monitor");
  const auto found = std::ranges::find_if(kMonitors, [&](const Monitor& monitor) { return wanted == monitor.id; });
  return found != kMonitors.end() ? *found : kMonitors.front();
}
int frame_clocks(const Monitor& monitor) {
  return static_cast<int>(monitor.characters * monitor.lines * kDotDenominator / kDotNumerator);
}

class Yes final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Yes(const CoreCreateParams& params)
      : MachineBase("Philips :YES Controller", kClockHz, frame_clocks(monitor_of(params))), ram_(ram_bytes(params)),
        rom_(load_system_rom(params)), monitor_(monitor_of(params).number), video_(load_rom(params, kCharacterRom)),
        keyboard_(controller_, kClockHz),
        drives_{PcDriveSlot({"drive_a", "Drive A", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy35,
                            "3.5inch", kClockHz),
                PcDriveSlot({"drive_b", "Drive B", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy35,
                            "3.5inch", kClockHz)},
        unit_(*this) {
    add_power_buttons();
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      floppy_.drives[i] = &drives_[i].drive();
      reports_.attach(drives_[i]);
      media_.attach(drives_[i]);
    }
    floppy_.paced_reads = true;
    floppy_.configure_timing(kClockHz);

    ram_domain_.rebind(ram_);
    rom_domain_.rebind(rom_);
    character_domain_.rebind(video_.characters());
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(rom_domain_);
    add_domain(character_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    begin_frame(input);
    keyboard_.sample(input, clock_);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    constexpr int kMonochrome = 1;
    const std::string phosphor = settings.get_string("phosphor");
    video_.set_phosphor(monitor_ != kMonochrome ? 0
                        : phosphor == "amber"   ? 0xFFFFB000
                        : phosphor == "white"   ? 0xFFF0F0F0
                                                : 0xFF40FF70);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("yes", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("mode", mode_);
      archive.sync("select", select_);
      archive.sync("dot_part", dot_part_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("speaker_level", speaker_level_);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      muart_.sync_state(archive);
      printer_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  // ---- the 80186's board (see I80186Unit) ----
  devices::X86Page page(std::uint32_t address) {
    if (address < ram_.size()) {
      return {&ram_[address], &ram_[address], 0};
    }
    if (address >= kRomStart) {
      return {&rom_[address - kRomStart], nullptr, 0};
    }
    return {nullptr, nullptr, 0};
  }
  std::uint8_t read_memory(std::uint32_t) { return 0xFF; }
  void write_memory(std::uint32_t, std::uint8_t) {}
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    return address >= kRomStart ? rom_[address - kRomStart] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }

  // Everything is on the even half of the bus.
  std::uint16_t read_io(std::uint16_t port, std::uint16_t mask) {
    const int value = (mask & 0x00FF) != 0 ? read_port(port) : 0xFF;
    update_lines();
    return static_cast<std::uint16_t>(0xFF00 | value);
  }
  void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
    if ((mask & 0x00FF) != 0) {
      write_port(port, static_cast<std::uint8_t>(value));
    }
    update_lines();
  }

  std::uint8_t cascade_vector(int) {
    const std::uint8_t vector = muart_.acknowledge();
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now < clock_) {
      return;
    }
    const std::int64_t passed = now - clock_;
    advance_clock(static_cast<int>(passed));
    dot_part_ += passed * kDotNumerator;
    if (dot_part_ >= kDotDenominator) {
      const auto memory = std::span(ram_).last<yes::Video::kMemory>();
      for (; dot_part_ >= kDotDenominator; dot_part_ -= kDotDenominator) {
        video_.clock(memory);
      }
    }
    muart_.run_to(now / kMuartClocks);
    if (const int sent = muart_.take_sent(); sent >= 0) {
      printer_.data(static_cast<std::uint8_t>(sent));
      printer_.strobe(true);
      printer_.strobe(false);
    }
    keyboard_.run_to(now);
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
    }
    if (now > floppy_time_) {
      floppy_.clock(static_cast<int>(now - floppy_time_));
      floppy_time_ = now;
    }
    // Timer 1 counts a 100 Hz line. Its output, low during the second of its two counts, keeps the motors on: the BIOS
    // starts that count over for as long as it uses a disk.
    constexpr std::int64_t kHalfTick = kClockHz / 200;
    unit_.peripherals().set_timer_input(1, (now / kHalfTick & 1) != 0);
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    // The vertical sync must be seen, and a byte of the disk's every 32 us.
    constexpr std::int64_t kSlice = 512;
    constexpr std::int64_t kFloppySlice = 64;
    std::int64_t next = clock_ + (floppy_.active() ? kFloppySlice : kSlice);
    next = std::min(next, keyboard_.next_event());
    if (const std::int64_t muart = muart_.next_event(); muart != devices::I8256::kNever) {
      next = std::min(next, muart * kMuartClocks);
    }
    for (const PcDriveSlot& drive : drives_) {
      next = std::min(next, drive.next_event());
    }
    return next;
  }

private:
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    video_.power_on();
    keyboard_.power_on();
    reset_line();
  }

  void reset_line() override {
    mode_ = 0;
    select_ = 0;
    video_.reset();
    muart_.reset();
    floppy_.reset();
    set_speaker();
    unit_.reset();
    unit_.refresh_pages();
    update_lines();
  }

  // ---- ports: chip select lines of 80h each, from 400h ----
  [[nodiscard]] int read_port(int port) {
    switch (port >> 7) {
    case 8:
      return muart_.read(port >> 1 & 15);
    case 9:
      switch (port >> 1 & 3) {
      case 0:
        return floppy_.read_status();
      case 1:
        return floppy_.read_track();
      case 2:
        return floppy_.read_sector();
      default:
        return floppy_.read_data();
      }
    case 11:
      return read_board(port);
    default:
      return 0xFF; // 600h: the hard disk, the mouse and the clock of the expansion board, which aren't here
    }
  }

  [[nodiscard]] int read_board(int port) {
    switch (port >> 5 & 3) {
    case 1:
      polled_ = true;
      return keyboard_.read();
    case 3: {
      constexpr int kNoExpansionBoard = 0x01;
      constexpr int kNothing = 0x3E;
      return monitor_ << 6 | kNothing | (ram_.size() == 128 * kKilobyte ? kNoExpansionBoard : 0);
    }
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    switch (port >> 7) {
    case 8:
      muart_.write(port >> 1 & 15, value);
      break;
    case 9:
      switch (port >> 1 & 3) {
      case 0:
        floppy_.write_command(value);
        break;
      case 1:
        floppy_.write_track(value);
        break;
      case 2:
        floppy_.write_sector(value);
        break;
      default:
        floppy_.write_data(value);
        break;
      }
      break;
    case 10:
      if ((port & 2) != 0) {
        video_.write_register(value);
      } else {
        video_.select_register(value);
      }
      break;
    case 11:
      write_board(port, value);
      break;
    default:
      break;
    }
  }

  void write_board(int port, std::uint8_t value) {
    switch (port >> 5 & 3) {
    case 0:
      select_drive(value);
      break;
    case 2:
      video_.set_palette(static_cast<std::size_t>(port >> 1 & 15), value);
      break;
    case 3:
      mode_ = value;
      video_.set_mode(value);
      set_speaker();
      break;
    default:
      break;
    }
  }

  void select_drive(std::uint8_t value) {
    constexpr int kDrives = 0x0F;
    constexpr int kOtherSide = 0x10;
    constexpr int kKeyboardReset = 0x40;
    constexpr int kFloppyReset = 0x80;
    select_ = value;
    if ((value & kDrives) != 0) {
      const int drive = std::countr_zero(static_cast<unsigned>(value & kDrives));
      floppy_.set_system(drive, (value & kOtherSide) != 0 ? 1 : 0, true);
    }
    if ((value & kFloppyReset) != 0) {
      floppy_.reset();
    }
    keyboard_.set_reset((value & kKeyboardReset) != 0);
  }

  // The drive now selected has no disk.
  [[nodiscard]] bool drive_empty() const {
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      if ((select_ >> i & 1) != 0) {
        return drives_[i].drive().disk == nullptr;
      }
    }
    return true;
  }

  void update_lines() {
    constexpr int kPrinterReady = 0x01;
    constexpr int kPrinterStrobe = 0x02;
    constexpr int kUnused = 0x44;
    constexpr int kVerticalSync = 0x08;
    constexpr int kDriveEmpty = 0x20;
    constexpr int kKeyboardByte = 0x80;
    muart_.set_port1_input(
        static_cast<std::uint8_t>(kPrinterReady | kPrinterStrobe | kUnused | (video_.vsync() ? kVerticalSync : 0) |
                                  (drive_empty() ? kDriveEmpty : 0) | (keyboard_.full() ? kKeyboardByte : 0)));
    printer_.data(muart_.port2_output());
    printer_.strobe((muart_.port1_pins() & kPrinterStrobe) == 0);

    auto& chip = unit_.peripherals();
    const bool motor = !chip.timer_output(1);
    for (PcDriveSlot& drive : drives_) {
      drive.drive().motor_on = motor;
    }
    chip.set_interrupt_pin(1, muart_.interrupt());
    chip.set_interrupt_pin(2, floppy_.int_request());
    chip.set_dma_request(1, floppy_.data_request());
  }

  void set_speaker() {
    constexpr int kSpeaker = 0x20;
    constexpr int kLoudness = 60; // for each percent of the volume
    const int level = (mode_ & kSpeaker) != 0 ? kLoudness * volume_ : 0;
    if (level != speaker_level_) {
      synth_.add_delta(sound_time(), level - speaker_level_, level - speaker_level_);
      speaker_level_ = level;
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"yes"}; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  int monitor_;

  yes::Video video_;
  yes::Keyboard keyboard_;
  devices::I8256 muart_;
  ParallelPrinter printer_;

  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  std::int64_t floppy_time_ = 0;

  std::uint8_t mode_ = 0;
  std::uint8_t select_ = 0;
  std::int64_t dot_part_ = 0;
  int speaker_level_ = 0;
  int volume_ = 75;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain character_domain_{"Character ROM", std::span<std::uint8_t>{}, false};
  I80186Unit<Yes> unit_;
};

class YesFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Philips ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"yes",
                                "",
                                ":YES",
                                ":YES",
                                "Vitrine contributors",
                                "Philips Austria's computer, sold with DOS Plus: an 80186 that runs MS-DOS and "
                                "CP/M-86 programs without being an IBM PC inside.",
                                "Philips",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"yes", "Intel 80186, 8 MHz", "Hitachi HD6845, 640x252 in 4 colours, 320x252 in 16, 640x352 in one", "a beeper",
         "128K, 256K or 640K, shared with the picture", "3.5\" floppy disks (WD2797)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The :YES (P2056).", "yes", {{"yes", ":YES"}});
      schema.add_enum("memory", "RAM",
                      "128K is the plain machine; 256K and 640K have the Professional Expansion Board. The graphics "
                      "modes leave few programs room in 128K.",
                      "640", {{"128", "128K"}, {"256", "256K"}, {"640", "640K"}});
      schema.add_enum("monitor", "Monitor",
                      "What the BIOS finds connected. Each has a timing and a first text mode of its own.", "colour",
                      {{"colour", "Colour (TTL)"},
                       {"mono", "Monochrome (TTL)"},
                       {"scart", "Television (SCART)"},
                       {"composite", "Television (composite)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The beeper.", 50, 0, 100);
      schema.add_enum("phosphor", "Monochrome monitor", "The colour of its phosphor.", "green",
                      {{"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomPart& part : {kEvenRom, kOddRom, kCharacterRom}) {
        list.push_back({part.id, part.description, true, {{part.sha1, part.size, part.description}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return yes::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Yes>(params); }
};

} // namespace

const emu::CoreFactory& yes_factory() {
  static const YesFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
