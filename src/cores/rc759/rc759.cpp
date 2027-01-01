// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// copyright-holders: Dirk Best
// Derived from: MAME @ 9c3f2240e35a0ffd8dd2754f5b39397b8657418f src/mame/regnecentralen/rc759.cpp (the ports, and the
//               ROMs' digests)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Regnecentralen's RC759 Piccoline (1984), the Danish schools' computer: an 80186 at 6 MHz under Concurrent CP/M-86,
// which runs four programs at a time. Its ports are all even ones:
//
//   000  8259: interrupts                          230  the 82730's interrupt is over
//   020  the keyboard                              240  the 82730's channel attention
//   056  SN76489; 05A its data, and the clock's    250  the printer
//   05C  the clock's strobes                       280  WD2797, and the drives' lines at 288
//   070  8255                                      300  the iSBX board (none here)
//   080  256 nibbles kept by a battery             180  the palette
//
// See docs/rc759.md.

#include "cores/rc759/rc759.h"

#include "cores/rc759/keyboard.h"
#include "cores/rc759/video.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i80186_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/rtc/mm58167/mm58167.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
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

constexpr int kClockHz = 6'000'000;
constexpr int kFrameClocks = kClockHz / 50;
constexpr int kSoundTick = 48; // the SN76489's 2 MHz, sixteen of its clocks at a time
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x8000;
constexpr std::uint32_t kRomStart = rc759::Video::kRomStart;
constexpr std::size_t kSettingsNibbles = 256;
// Both layouts have the 8 x 1024-byte sectors per side described in the RC759 technical manual.
constexpr devices::DiskGeometry kDisk77{77, 2, 8, 1024, 1, 116};
constexpr devices::DiskGeometry kDisk80{80, 2, 8, 1024, 1, 116};
constexpr devices::DiskGeometry kRc759Disks[] = {kDisk77, kDisk80};

std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The RC759's tapes are WAV or CSW recordings.");
}

class Rc759DriveLight final : public emu::DriveLight {
public:
  Rc759DriveLight(const PcDriveReports& disks, const Cassette& tape) : disks_(disks), tape_(tape) {}
  [[nodiscard]] bool light_on() const override { return disks_.light_on() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.light_on() ? "Disk" : tape_.light_label(); }

private:
  const PcDriveReports& disks_;
  const Cassette& tape_;
};

struct RomVersion {
  const char* model;
  const char* id;
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<RomVersion, 4> kVersions = {{
    {"type2", "5.1", "5.1", "rc759.rom_2_51", "23c4473c641606a56473791773270411d1019248"},
    {"type2", "4.0", "4.0", "rc759.rom_2_40", "f50afe5dfa1b33a36a665d32d57c8c41d6685005"},
    {"type1", "5.1", "5.1", "rc759.rom_1_51", "902dc5ce28efd26b4f9c631933e197c2c187a7f1"},
    {"type1", "2.1", "2.1", "rc759.rom_1_21", "a8592d61d5e1f92651a6f5e41c4ba14c9b6cc39b"},
}};

bool first_board(const CoreCreateParams& params) { return params.sync_settings.get_string("model") == "type1"; }

std::size_t ram_bytes(const CoreCreateParams& params) {
  return std::stoul(params.sync_settings.get_string(first_board(params) ? "memory1" : "memory2")) * kKilobyte;
}

// What the battery memory holds when a machine is new, from the programmer's guide: a byte is two nibbles, the high one
// first, and the first three quarters add up to AA.
std::array<std::uint8_t, kSettingsNibbles> new_settings() {
  constexpr int kSum = 0xAA;
  constexpr std::pair<std::size_t, int> kBytes[] = {
      {19, 0x21},  // a cursor two lines high that blinks
      {20, 10},    // seconds until the drives' motors stop
      {22, 0x07},  // white letters
      {23, 0x05},  // the month and the year when the power came on last
      {24, 0x86},
      {25, 'A'},   // the drive that it loads from
      {26, 8},     // disk buffers
      {53, 0xFF},  // a Piccoline, not a Partner
  };
  std::array<std::uint8_t, kSettingsNibbles / 2> bytes{};
  for (const auto& [place, value] : kBytes) {
    bytes[place] = static_cast<std::uint8_t>(value);
    bytes[0] = static_cast<std::uint8_t>(bytes[0] - value);
  }
  bytes[0] = static_cast<std::uint8_t>(bytes[0] + kSum);
  std::array<std::uint8_t, kSettingsNibbles> nibbles{};
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    nibbles[i * 2] = bytes[i] >> 4;
    nibbles[i * 2 + 1] = bytes[i] & 0x0F;
  }
  return nibbles;
}

// The 32K ROM is there four times in the top 128K, where the 80186 starts.
std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  const bool first = first_board(params);
  const std::string wanted = params.sync_settings.get_string(first ? "rom1" : "rom2");
  const auto found = std::ranges::find_if(kVersions, [&](const RomVersion& version) {
    return first == (std::string_view(version.model) == "type1") && wanted == version.id;
  });
  const RomVersion& version = found != kVersions.end() ? *found : kVersions.front();
  const auto data = params.firmware ? params.firmware(version.firmware) : std::nullopt;
  if (!data || data->size() != kRomBytes) {
    throw std::runtime_error(std::string("The Piccoline needs its firmware (") + version.firmware +
                             "): see the firmware manager.");
  }
  std::vector<std::uint8_t> rom;
  for (int i = 0; i < 4; ++i) {
    rom.insert(rom.end(), data->begin(), data->end());
  }
  return rom;
}

class Rc759 final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
public:
  explicit Rc759(const CoreCreateParams& params)
      : MachineBase("RC759 Controller", kClockHz, kFrameClocks * 2), first_board_(first_board(params)),
        ram_(ram_bytes(params)), rom_(load_rom(params)),
        fast_monitor_(params.sync_settings.get_string("monitor") == "22"),
        clock_start_(params.sync_settings.get_string("rtc_start")), video_(ram_, rom_, fast_monitor_),
        keyboard_(controller_), drives_{PcDriveSlot({"drive_a", "Drive A", PcDriveSlot::extensions()},
                                                    devices::FloppyDriveProfile::kFloppy2Hd, "5.25inch", kClockHz),
                                        PcDriveSlot({"drive_b", "Drive B", PcDriveSlot::extensions()},
                                                    devices::FloppyDriveProfile::kFloppy2Hd, "5.25inch", kClockHz)},
        cassette_({}, no_other_tapes, clock_, kClockHz), light_(reports_, cassette_), unit_(*this) {
    add_power_buttons();
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      drives_[i].set_own_disks(kRc759Disks);
      floppy_.drives[i] = &drives_[i].drive();
      reports_.attach(drives_[i]);
      media_.attach(drives_[i]);
    }
    cassette_.add_buttons(controller_);
    cassette_.set_slot_number(media_.attach(cassette_));
    floppy_.set_2797(true);
    floppy_.set_external_motor(true);
    floppy_.configure_timing(kClockHz);
    sound_.set_variant(0x0009, 16, false); // an SN76489A

    ram_domain_.rebind(ram_);
    pixel_domain_.rebind(video_.pixel_memory());
    rom_domain_.rebind(std::span(rom_).first(kRomBytes));
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(pixel_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(light_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  // A frame ends with the picture's, or after a fiftieth of a second while there is none.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    const std::int64_t start = clock_ - frame_cycle_;
    const std::int64_t last = start + frame_cycles_ - kLongestLine;
    static_cast<void>(video_.take_frame());
    bool ended = false;
    while (!ended && unit_.now() < last) {
      unit_.run(std::max(video_.next_line(), unit_.now() + 1));
      run_to(unit_.now());
      ended = video_.take_frame();
    }
    const int cycles = static_cast<int>(clock_ - start);
    run_sound();
    sound_done_ -= cycles;
    return end_frame(flags, cycles);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 640;
    constexpr int kVirtualHeight = 480;
    return {video_.picture().data(), video_.width(), video_.height(), video_.width(), kVirtualWidth, kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    using Tube = rc759::Video::Tube;
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
    sound_.set_volume(static_cast<int>(settings.get_int("sound_volume")));
    click_volume_ = static_cast<int>(settings.get_int("click_volume"));
    const std::string tube = settings.get_string("tube");
    video_.set_tube(tube == "green"   ? Tube::kGreen
                    : tube == "amber" ? Tube::kAmber
                    : tube == "white" ? Tube::kWhite
                                      : Tube::kColour);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("rc759", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("settings", std::span(settings_));
      archive.sync("port_c", port_c_);
      archive.sync("drive_lines", drive_lines_);
      archive.sync("sound_data", sound_data_);
      archive.sync("sound_busy", sound_busy_);
      archive.sync("sound_done", sound_done_);
      archive.sync("clock_strobes", clock_strobes_);
      archive.sync("clock_read_address", clock_read_address_);
      archive.sync("clock_write_address", clock_write_address_);
      archive.sync("clock_data", clock_data_);
      archive.sync("clock_time", clock_time_);
      archive.sync("printer_data", printer_data_);
      archive.sync("printer_control", printer_control_);
      archive.sync("printer_busy", printer_busy_);
      archive.sync("click_end", click_end_);
      archive.sync("click_level", click_level_);
      archive.sync("floppy_time", floppy_time_);
      if (archive.section_version() >= 2) {
        archive.sync("cassette_output", cassette_output_level_);
      }
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      interrupts_.sync_state(archive);
      parallel_.sync_state(archive);
      clock_chip_.sync_state(archive);
      sound_.sync_state(archive);
      beeper_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      if (archive.section_version() >= 2) {
        cassette_.sync_state(archive);
      }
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
    if (address >= rc759::Video::kPixelStart) {
      std::uint8_t* const memory = &video_.pixel_memory()[address % rc759::Video::kPixelBytes];
      return {memory, memory, 0};
    }
    return {nullptr, nullptr, 0};
  }
  std::uint8_t read_memory(std::uint32_t) { return 0xFF; }
  void write_memory(std::uint32_t, std::uint8_t) {}
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    return address >= rc759::Video::kPixelStart ? pixel_domain_.peek(address % rc759::Video::kPixelBytes)
                                                : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= rc759::Video::kPixelStart && address < kRomStart) {
      video_.pixel_memory()[address % rc759::Video::kPixelBytes] = value;
    }
  }

  std::uint16_t read_io(std::uint16_t port, std::uint16_t mask) {
    const int low = (mask & 0x00FF) != 0 ? read_port(port) : 0xFF;
    update_lines();
    return static_cast<std::uint16_t>(low | 0xFF00);
  }
  void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
    if ((mask & 0x00FF) != 0) {
      write_port(port, static_cast<std::uint8_t>(value));
      }
    update_lines();
  }

  std::uint8_t cascade_vector(int) {
    static_cast<void>(interrupts_.inta());
    const std::uint8_t vector = interrupts_.inta();
    // The line falls with the acknowledge, so another interrupt that waits makes a new edge.
    unit_.peripherals().set_interrupt_pin(0, false);
    update_lines();
    return vector;
  }

  // The 82730 takes the bus from the CPU for its fetches; the board's arbiter gives a DMA transfer that waits its turn
  // between any two of them (PAT594 of the Technical Manual).
  int hold_bus(std::int64_t now) { return video_.hold_bus(now); }

  void run_to(std::int64_t now) {
    if (now < clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    update_cassette_output();
    video_.run_to(now);
    const std::int64_t microseconds = now / (kClockHz / 1'000'000);
    clock_chip_.advance(microseconds - clock_time_);
    clock_time_ = microseconds;
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
    }
    if (now > floppy_time_) {
      floppy_.clock(static_cast<int>(now - floppy_time_));
      floppy_time_ = now;
    }
    keyboard_.run_to(now);
    run_speakers();
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 48; // how late the beeper's timer may be heard
    std::int64_t next = std::min(clock_ + kSlice, video_.next_line());
    for (const PcDriveSlot& drive : drives_) {
      next = std::min(next, drive.next_event());
    }
    return next;
  }

  // ---- the 8255's pins (see Ppi8255) ----
  void ppi_port_a_output(int) {}
  int ppi_port_a_input() {
    constexpr int kNoBoard = 0x02;
    constexpr int kNotUsed = 0x80;
    const std::size_t kilobytes = ram_.size() / kKilobyte;
    int size = 0;
    if (first_board_) {
      size = kilobytes == 256 ? 0x30 : kilobytes == 384 ? 0x10 : kilobytes == 768 ? 0x20 : 0x00;
    } else {
      size = kilobytes == 512 ? 0x30 : kilobytes == 640 ? 0x10 : 0x00;
    }
    // While the cassette's output is on, it is looped back.
    const bool tape =
        (port_c_ & 1) != 0 ? !unit_.peripherals().timer_output(0) : !cassette_.playing() || cassette_.ear();
    return (tape ? 1 : 0) | kNoBoard | size | kNotUsed;
  }
  int ppi_port_b_input() {
    constexpr int kNoNetwork = 0x01;
    constexpr int kFirstClockChip = 0x02;
    constexpr int kSoundBusy = 0x04;
    constexpr int kFastMonitor = 0x40;
    constexpr int kNotUsed = 0x98;
    return kNoNetwork | kFirstClockChip | (clock_ >= sound_busy_ ? kSoundBusy : 0) | (fast_monitor_ ? kFastMonitor : 0) |
           kNotUsed;
  }
  void ppi_port_c_output(int latch, bool, bool) {
    constexpr int kPicture = 0x40;
    constexpr int kKeyboardPower = 0x80;
    port_c_ = static_cast<std::uint8_t>(latch);
    constexpr int kMotorOff = 0x02;
    cassette_.motor((latch & kMotorOff) == 0);
    update_cassette_output();
    video_.set_graphics((latch & kPicture) == 0);
    keyboard_.set_power((latch & kKeyboardPower) != 0, clock_);
  }
  int ppi_port_c_pins() { return 0xFF; }

private:
  static constexpr int kLongestLine = 256 * 8 + 256;

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    video_.clear();
    clock_chip_ = {};
    clock_chip_.start(clock_start_);
    keyboard_.set_power(false, clock_);
    reset_line();
  }

  void reset_line() override {
    port_c_ = 0;
    drive_lines_ = 0;
    clock_strobes_ = 0;
    printer_control_ = 0;
    video_.reset();
    interrupts_.reset();
    parallel_.reset();
    sound_.reset(false);
    floppy_.reset();
    write_drive_lines(0);
    cassette_.motor(true);
    unit_.reset();
    update_cassette_output();
    unit_.refresh_pages();
  }

  // ---- ports ----
  [[nodiscard]] int read_port(int port) {
    if (port >= 0x80 && port < 0x100) {
      return settings_[settings_place(port)] | 0xF0;
    }
    switch (port) {
    case 0x000:
    case 0x002:
      return interrupts_.read(port >> 1 & 1);
    case 0x020:
      polled_ = true;
      return keyboard_.read();
    case 0x05C:
      return clock_data_;
    case 0x070:
    case 0x072:
    case 0x074:
    case 0x076:
      return parallel_.read(port >> 1 & 3);
    case 0x250:
      return printer_data_;
    case 0x260: {
      constexpr int kPrinterReady = 0x16; // acknowledged, no fault, selected
      const int inverted = (printer_control_ & 1 ? 0 : 0x20) | (printer_control_ & 4 ? 0 : 0x40) |
                           (printer_control_ & 8 ? 0 : 0x80);
      return kPrinterReady | inverted | (clock_ < printer_busy_ ? 1 : 0);
    }
    case 0x280:
    case 0x282:
    case 0x284:
    case 0x286:
      return floppy_.read(port >> 1 & 3);
    case 0x28E:
      return 0; // the drives and the printer beside them are nobody else's
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    if (port >= 0x80 && port < 0x100) {
      settings_[settings_place(port)] = value & 0x0F;
      return;
    }
    if (port >= 0x180 && port < 0x1C0) {
      video_.write_palette(port >> 1 & 31, value);
      return;
    }
    switch (port) {
    case 0x000:
    case 0x002:
      interrupts_.write(port >> 1 & 1, value);
      break;
    case 0x056:
      run_sound();
      sound_.write_byte(sound_data_);
      sound_busy_ = clock_ + kSoundWrite;
      break;
    case 0x05A:
      sound_data_ = value;
      break;
    case 0x05C:
      write_clock_strobes(value);
      break;
    case 0x070:
    case 0x072:
    case 0x074:
    case 0x076:
      parallel_.write(port >> 1 & 3, value);
      break;
    case 0x230:
      video_.reset_interrupt();
      break;
    case 0x240:
      video_.channel_attention();
      break;
    case 0x250:
      printer_data_ = value;
      break;
    case 0x260:
      if ((value & ~printer_control_ & 1) != 0) {
        printed_.push_back(printer_data_);
        printer_busy_ = clock_ + kPrinterByte;
      }
      printer_control_ = value;
      break;
    case 0x280:
    case 0x282:
    case 0x284:
    case 0x286:
      floppy_.write(port >> 1 & 3, value);
      break;
    case 0x288:
      write_drive_lines(value);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::size_t settings_place(int port) const {
    return static_cast<std::size_t>((port_c_ & 0x30) << 2 | (port >> 1 & 0x3F));
  }

  void write_clock_strobes(std::uint8_t value) {
    constexpr int kReadAddress = 0x80;
    constexpr int kWriteStrobe = 0x40;
    constexpr int kReadStrobe = 0x20;
    const int risen = value & ~clock_strobes_;
    clock_strobes_ = value;
    ((value & kReadAddress) != 0 ? clock_read_address_ : clock_write_address_) = value & 0x1F;
    if ((risen & kWriteStrobe) != 0) {
      clock_chip_.write(clock_write_address_, sound_data_);
    }
    if ((risen & kReadStrobe) != 0) {
      clock_data_ = clock_chip_.read(clock_read_address_);
    }
  }

  void write_drive_lines(std::uint8_t value) {
    constexpr int kSingleDensity = 0x20;
    constexpr int kFastClock = 0x40;
    constexpr int kReady = 0x80;
    drive_lines_ = value;
    drives_[0].drive().motor_on = (value & 2) != 0;
    drives_[1].drive().motor_on = (value & 4) != 0;
    floppy_.set_high_density((value & kFastClock) != 0);
    floppy_.set_force_ready((value & kReady) != 0);
    floppy_.select(value & 1, floppy_.selected_side(), (value & kSingleDensity) == 0);
  }

  void update_lines() {
    constexpr int kFloppyInput = 0;
    constexpr int kKeyboardInput = 1;
    constexpr int kClockInput = 3;
    constexpr int kPictureInput = 4;
    constexpr int kPrinterInput = 6;
    interrupts_.set_request(kFloppyInput, floppy_.intrq());
    interrupts_.set_request(kKeyboardInput, keyboard_.ready());
    interrupts_.set_request(kClockInput, clock_chip_.interrupt());
    interrupts_.set_request(kPictureInput, video_.interrupt());
    constexpr int kNoPrinterInterrupt = 0x80;
    interrupts_.set_request(kPrinterInput, clock_ >= printer_busy_ && (printer_control_ & kNoPrinterInterrupt) == 0);
    auto& chip = unit_.peripherals();
    chip.set_interrupt_pin(0, interrupts_.interrupt());
    chip.set_timer_input(0, video_.vertical_sync());
    // Which channel the floppy controller asks: 1 with neither bit set, 0 with the first.
    const int channels = port_c_ >> 2 & 3;
    chip.set_dma_request(0, channels == 1 && floppy_.drq());
    chip.set_dma_request(1, channels == 0 && floppy_.drq());
  }

  // ---- sound ----
  void run_sound() {
    const int now = frame_cycle_;
    for (; sound_done_ + kSoundTick <= now; sound_done_ += kSoundTick) {
      const int at = std::clamp(sound_done_ + kSoundTick, 0, frame_cycles_ - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  void update_cassette_output() {
    const bool level = (port_c_ & 1) != 0 && unit_.peripherals().timer_output(0);
    if (level != cassette_output_level_) {
      cassette_output_level_ = level;
      cassette_.output(level);
    }
  }

  // The computer's own loudspeaker, on timer 1, and the keyboard's click.
  void run_speakers() {
    constexpr std::int64_t kClick = 3000;
    beeper_.set_level(synth_, sound_time(), unit_.peripherals().timer_output(1));
    if (keyboard_.take_clicks() > 0) {
      click_end_ = clock_ + kClick;
    }
    const int level = clock_ < click_end_ ? click_volume_ * kClickLoudness : 0;
    if (level != click_level_) {
      synth_.add_delta(sound_time(), level - click_level_, level - click_level_);
      click_level_ = level;
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rc759"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  [[nodiscard]] std::string save_ram_name() const override { return "RC759-settings"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {settings_.begin(), settings_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == settings_.size()) {
      std::ranges::copy(data, settings_.begin());
    } else {
      settings_ = new_settings();
    }
  }

  static constexpr std::int64_t kSoundWrite = 96; // 32 of its clocks
  static constexpr std::int64_t kPrinterByte = 600;
  static constexpr int kClickLoudness = 60;

  bool first_board_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kSettingsNibbles> settings_ = new_settings();
  bool fast_monitor_;
  std::string clock_start_;

  rc759::Video video_;
  rc759::Keyboard keyboard_;
  devices::I8259 interrupts_;
  devices::Ppi8255<Rc759> parallel_{*this};
  devices::Mm58167 clock_chip_;
  devices::Sn76489 sound_;
  devices::OneBitBeeper beeper_{"beeper"};

  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  Cassette cassette_;
  Rc759DriveLight light_;
  devices::Wd1772 floppy_;
  std::int64_t floppy_time_ = 0;

  std::uint8_t port_c_ = 0;
  std::uint8_t drive_lines_ = 0;
  std::uint8_t sound_data_ = 0; // for the clock too
  std::int64_t sound_busy_ = 0;
  int sound_done_ = 0; // the clocks of this frame that the sound chip has had
  std::uint8_t clock_strobes_ = 0;
  std::uint8_t clock_read_address_ = 0;
  std::uint8_t clock_write_address_ = 0;
  std::uint8_t clock_data_ = 0;
  std::int64_t clock_time_ = 0; // microseconds
  std::uint8_t printer_data_ = 0;
  std::uint8_t printer_control_ = 0;
  std::int64_t printer_busy_ = 0;
  std::vector<std::uint8_t> printed_;
  bool cassette_output_level_ = false;
  std::int64_t click_end_ = 0;
  int click_level_ = 0;
  int click_volume_ = 0;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain pixel_domain_{"Pixel RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I80186Unit<Rc759> unit_;
};

class Rc759Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "RC759 ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rc759",
                                "",
                                "RC759 Piccoline",
                                "Piccoline",
                                "Dirk Best, Vitrine contributors",
                                "The computer of the Danish schools: an 80186 in colour under Concurrent CP/M-86, which "
                                "runs four programs at a time.",
                                "Regnecentralen",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"type2", "Intel 80186, 6 MHz", "Intel 82730, 560x250 or 720x350, 16 colours",
         "TI SN76489A, a loudspeaker on a timer", "512K to 832K, 32K video", "5.25\" floppy disk (WD2797), cassette"},
        {"type1", "Intel 80186, 6 MHz", "Intel 82730, 560x250 or 720x350, 16 colours",
         "TI SN76489A, a loudspeaker on a timer", "256K to 768K, 32K video", "5.25\" floppy disk (WD2797), cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The later board has 512K of memory where the first had 256K. Each has its own ROMs.", "type2",
                      {{"type2", "Piccoline, 512K"}, {"type1", "Piccoline, 256K"}});
      for (const std::string model : {"type2", "type1"}) {
        std::vector<SettingOption> versions;
        for (const RomVersion& version : kVersions) {
          if (model == version.model) {
            versions.push_back({version.id, version.label});
          }
        }
        schema.add_enum(model == "type1" ? "rom1" : "rom2", "ROM", "The version of the ROM.", "5.1",
                        std::move(versions));
        schema.for_models({model});
      }
      schema.add_enum("memory2", "RAM", "", "512", {{"512", "512K"}, {"640", "640K"}, {"832", "832K"}});
      schema.for_models({"type2"});
      schema.add_enum("memory1", "RAM", "", "256",
                      {{"256", "256K"}, {"384", "384K"}, {"640", "640K"}, {"768", "768K"}});
      schema.for_models({"type1"});
      schema.add_enum("monitor", "Monitor",
                      "The 22 kHz monitor shows more lines and bright colours. A television shows the 15 kHz picture.",
                      "22", {{"22", "22 kHz: 720 by 350"}, {"15", "15 kHz: 560 by 250"}});
      schema.add_string("rtc_start", "Clock start", "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).",
                        "1986-05-01 10:00:00");
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] std::vector<std::string> check(const SettingsValues& sync) const override {
    if (!devices::Mm58167().start(sync.get_string("rtc_start"))) {
      return {"The clock's start must be a date and time, such as 1986-05-01 10:00:00."};
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("tube", "Screen", "A colour monitor, or a monochrome one and the colour of its phosphor.", "colour",
                      {{"colour", "Colour"}, {"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      schema.add_int("sound_volume", "Sound chip volume", "", 50, 0, 100);
      schema.add_int("beeper_volume", "Beeper volume", "", 30, 0, 100);
      schema.add_int("click_volume", "Keyboard click volume", "", 20, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kVersions) {
        const std::string description = std::string("Piccoline: ROM ") + version.label +
                                        (std::string_view(version.model) == "type1" ? ", 256K board" : ", 512K board");
        list.push_back({version.firmware,
                        description,
                        &version == &kVersions.front(),
                        {{version.sha1, kRomBytes, description}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return rc759::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Rc759>(params);
  }
};

} // namespace

const emu::CoreFactory& rc759_factory() {
  static const Rc759Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
