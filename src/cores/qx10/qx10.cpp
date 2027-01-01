// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/epson/qx10.cpp (BSD-3-Clause, copyright-holders Mariusz Wojcieszek, Angelo Salese,
//               Brian Johnson)

// The Epson QX-10: a desktop CP/M computer of 1983. A Z80 with 256K in four banks, a uPD7220 with its own memory for
// the screen, two disk drives behind a uPD765A and a DMA controller, and a clock and 2K of memory on a battery.
// docs/qx10.md has the details.
//
// And the QX-16 of 1985, which is the same with an 8088 that the Z80 hands the machine to when a disk isn't one of its
// own, up to 512K, drives of 80 tracks, and a second video board like IBM's.
//
// Its interrupts are the 8080's: the Z80 stays in mode 0, and the interrupt controllers put a CALL on the bus.

#include "cores/qx10/qx10.h"

#include "cores/cpm/hard_disk_machine.h"
#include "cores/qx10/card8088.h"
#include "cores/qx10/graphics.h"
#include "cores/qx10/icrt.h"
#include "cores/qx10/keyboard.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/hard_disk/wd1002/wd1002.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr std::int64_t kLongestFrame = 3'993'600 / 25; // the most a frame's sound has room for
constexpr std::int64_t kCpuHz = 3'993'600;             // 15.9744 MHz / 4
constexpr std::int64_t kTimerCycles = 2;               // of the CPU, in one of the timers' fast clock (1.9968 MHz)
constexpr std::int64_t kSlowTicks = 1664;              // of the fast clock, in one of the slow (1200 Hz)

constexpr std::size_t kBankSize = 0x10000;
constexpr std::size_t kRamSize = 4 * kBankSize;
constexpr std::size_t kQx16RomSize = 0x2000;
constexpr std::size_t kCmosSize = 0x800;
constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kUpperStart = 0x8000;    // where the battery's memory comes in
constexpr std::uint16_t kResidentStart = 0xE000; // the same memory whatever the bank

constexpr int kBorderX = 16;
constexpr int kBorderY = 12;
constexpr int kViewWidth = qx10::GraphicsCard::kWidth + 2 * kBorderX;
constexpr int kViewHeight = qx10::GraphicsCard::kHeight + 2 * kBorderY;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "qx10", {{"qx10", "Epson QX-10"}, {"qx16", "Epson QX-16"}});
    s.add_enum("video", "Video card",
               "The card and its monitor. The monochrome card mixes text and graphics; the colour card has eight "
               "colours. A program is made for one of them.",
               "mono", {{"mono", "Monochrome (Q10GMS)"}, {"colour", "Colour (Q10CMS)"}})
        .for_models({"qx10"});
    s.add_enum("rom", "ROM", "The version of the ROM that starts the machine.", "006",
               {{"006", "Version 006"}, {"003", "Version 003"}})
        .for_models({"qx10"});
    s.add_enum("memory", "Memory", "The memory on the board. In Europe the QX-16 came with half of it.", "512",
               {{"256", "256K"}, {"512", "512K"}})
        .for_models({"qx16"});
    s.add_enum("dos_screen", "MS-DOS screen",
               "What the switches at the back tell MS-DOS: which of IBM's cards the video board should be. The colour "
               "monitor is IBM's, with 200 lines; Epson's own shows colours as shades, with sharper letters. CP/M and "
               "Valdocs have their own picture, the QX-10's.",
               "colour80",
               {{"colour80", "Colour card, 80 columns, on Epson's monitor"},
                {"colour40", "Colour card, 40 columns, on Epson's monitor"},
                {"mono", "Monochrome card, on Epson's monitor"},
                {"monitor80", "Colour card, 80 columns, on a colour monitor"},
                {"monitor40", "Colour card, 40 columns, on a colour monitor"},
                {"none", "None: Epson's own picture"}})
        .for_models({"qx16"});
    s.add_bool("printer", "Printer", "A printer on the parallel port. What it prints is kept in a file.", true);
    s.add_string("clock_start", "Clock start",
                 "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS. It counts emulated time from there, "
                 "never the computer's, so a run repeats.",
                 "1984-01-01 00:00:00");
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("phosphor", "Screen", "The colour of the monochrome monitor's phosphor.", "Green",
               {{"Green", "Green"}, {"White", "White"}, {"Amber", "Amber"}});
    s.add_int("speaker_volume", "Speaker", "The volume of the loudspeaker.", 50, 0, 100);
    return s;
  }();
  return schema;
}

constexpr std::uint32_t kOpaque = 0xFF000000;

std::uint32_t shade(std::uint32_t colour, int percent) {
  std::uint32_t out = kOpaque;
  for (int shift = 0; shift < 24; shift += 8) {
    const auto part = (colour >> shift) & 0xFF;
    out |= (part * static_cast<std::uint32_t>(percent) / 100) << shift;
  }
  return out;
}

// The QX-16's drives hold 720K: 80 tracks a side.
constexpr devices::FloppyDriveProfile kDrive40{40, 2, 300, 400, 6, 15};
constexpr devices::FloppyDriveProfile kDrive80{80, 2, 300, 400, 3, 15};

// MS-DOS's disks: 360K or 720K, with nine sectors on a track.
constexpr int kDosSectors = 9;
constexpr std::size_t kDosCylinder = 2 * kDosSectors * 512;
constexpr devices::DiskGeometry dos_geometry(int cylinders) { return {cylinders, 2, kDosSectors, 512, 1, 80}; }
[[nodiscard]] bool is_dos_size(std::size_t size) { return size == 40 * kDosCylinder || size == 80 * kDosCylinder; }

// The image of such a disk; nothing if a track has other sectors, or one that can't be read.
std::optional<std::vector<std::uint8_t>> dos_image(const devices::FluxDisk& disk) {
  const int cylinders = disk.cylinders() <= 42 ? 40 : 80;
  devices::WeakBitRng rng(1);
  for (int cylinder = 0; cylinder < cylinders; ++cylinder) {
    for (int side = 0; side < 2; ++side) {
      const auto track = disk.track(cylinder, side);
      if (!track) {
        return std::nullopt;
      }
      const auto sectors = devices::mfm_format::decode_sectors(*track, rng);
      if (sectors.size() != kDosSectors || !std::ranges::all_of(sectors, [](const devices::DecodedSector& s) {
            return s.r >= 1 && s.r <= kDosSectors && s.n == 2 && s.has_data && s.data_crc_ok;
          })) {
        return std::nullopt;
      }
    }
  }
  return devices::pc_sectors_from_flux(disk, dos_geometry(cylinders));
}

[[nodiscard]] bool is_qx16(const SettingsValues& settings) { return settings.get_string("model") == "qx16"; }

// The switches as port 18 reads them: 5 to 7 choose the video board's card and monitor, and Valdocs wants 1 on.
[[nodiscard]] std::uint8_t switches(const SettingsValues& settings) {
  if (!is_qx16(settings)) {
    return 0xE0; // 256K, and 128K on the video card
  }
  const auto& screen = settings.get_string("dos_screen");
  constexpr std::uint8_t kValdocs = 0x01;
  constexpr std::uint8_t kColourMonitor = 0x10;
  constexpr std::uint8_t kColour40 = 0x20;
  constexpr std::uint8_t kColour80 = 0x40;
  std::uint8_t out = kValdocs;
  if (screen == "colour80" || screen == "monitor80") {
    out |= kColour80;
  } else if (screen == "colour40" || screen == "monitor40") {
    out |= kColour40;
  } else if (screen == "mono") {
    out |= kColour40 | kColour80;
  }
  return screen.starts_with("monitor") ? out | kColourMonitor : out;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The machine needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

struct DateTime {
  int year, month, day, day_of_week, hour, minute, second;
};

// "YYYY-MM-DD HH:MM:SS"; the day of the week counts from Sunday, 1.
std::optional<DateTime> parse_date_time(std::string_view text) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (text.size() != kShape.size()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < kShape.size(); ++i) {
    const bool digit = text[i] >= '0' && text[i] <= '9';
    if (kShape[i] == '0' ? !digit : text[i] != kShape[i]) {
      return std::nullopt;
    }
  }
  const auto number = [&](std::size_t at) { return 10 * (text[at] - '0') + (text[at + 1] - '0'); };
  DateTime out{number(0) * 100 + number(2), number(5), number(8), 0, number(11), number(14), number(17)};
  const std::chrono::year_month_day date{std::chrono::year{out.year},
                                         std::chrono::month{static_cast<unsigned>(out.month)},
                                         std::chrono::day{static_cast<unsigned>(out.day)}};
  if (!date.ok() || out.hour > 23 || out.minute > 59 || out.second > 59) {
    return std::nullopt;
  }
  out.day_of_week = static_cast<int>(std::chrono::weekday(std::chrono::sys_days(date)).c_encoding()) + 1;
  return out;
}

class Qx10 final : public cpm::HardDiskMachine<Qx10, devices::DiskImage>, private SaveRam {
  using Base = cpm::HardDiskMachine<Qx10, devices::DiskImage>;

public:
  explicit Qx10(const CoreCreateParams& params)
      // Epson's SD-320 and its like: 40 tracks, two sides
      : Base("QX-10 Controller", static_cast<double>(kCpuHz), is_qx16(params.sync_settings) ? kDrive80 : kDrive40),
        qx16_(is_qx16(params.sync_settings)),
        rom_(qx16_
                 ? required_rom(params, "qx16.ipl", kQx16RomSize)
                 : required_rom(params, params.sync_settings.get_string("rom") == "003" ? "qx10.ipl003" : "qx10.ipl006",
                                kRomSize)),
        graphics_(!qx16_ && params.sync_settings.get_string("video") == "colour"
                      ? qx10::GraphicsCard::Kind::kColour
                      : qx10::GraphicsCard::Kind::kMonochrome,
                  required_rom(params, "qx10.font", qx10::GraphicsCard::kFontSize)),
        keyboard_(required_rom(params, "qx10.keyboard", qx10::HasciKeyboard::kRomSize)),
        switches_(switches(params.sync_settings)) {
    ram_.resize(qx16_ && params.sync_settings.get_string("memory") == "512" ? 2 * kRamSize : kRamSize);
    if (qx16_) {
      card_ = std::make_unique<Card>(*this, required_rom(params, "qx16.bios", Card::kRomSize));
      board_ = std::make_unique<qx10::EmulationBoard>(
          (switches_ & 0x10) != 0, required_rom(params, "qx16.font", qx10::EmulationBoard::kFontSize));
    }
    pixels_.assign(static_cast<std::size_t>(kViewWidth) * kViewHeight, kOpaque);
    for (std::size_t row = 0; row < qx10::kRows; ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const char* name = qx10::kMatrix[row][bit];
        key_index_[row][bit] = name != nullptr ? static_cast<int>(controller_def_.add_button(name, "Keyboard")) : -1;
      }
    }
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "d88", "dsk", "cpm", "img", "hfe", "scp", "mfi", "raw", "com"});
    if (qx16_) {
      add_hard_disk_slot({"hdd", "chd", "img"});
    }
    has_printer_ = params.sync_settings.get_bool("printer");

    fdc_.configure_timing(kCpuHz);
    fdc_.uses_format_gap = true;
    fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    sio_.set_transmit_listener(&Qx10::serial_sent, this);
    sio_.set_receive_fifo(true);
    sio_.set_upd7201(true); // MAME's uPD7201 is wired at ports 10 to 13
    sio_.set_auto_enables(true);
    for (int channel = 0; channel < 4; ++channel) {
      dma_.set_dreq(channel, true);
      option_dma_.set_dreq(channel, true);
    }

    const auto start = parse_date_time(params.sync_settings.get_string("clock_start"));
    if (!start) {
      throw std::runtime_error("The clock's start isn't a date and time (YYYY-MM-DD HH:MM:SS)");
    }
    clock_.set_time(start->year % 100, start->month, start->day, start->day_of_week, start->hour, start->minute,
                    start->second);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    // the picture fills a 4:3 screen of 640 by 480
    constexpr int kShownHeight = kViewHeight * 480 / qx10::GraphicsCard::kHeight;
    return VideoView{pixels_.data(), kViewWidth, kViewHeight, kViewWidth, kViewWidth, kShownHeight};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return board_shown() ? board_->refresh_rate() : graphics_.refresh_rate();
  }
  void put_settings(const SettingsValues& settings) override {
    constexpr std::uint32_t kGreen = 0x40FF60;
    constexpr std::uint32_t kWhite = 0xE8F0FF;
    constexpr std::uint32_t kAmber = 0xFFB000;
    const auto& phosphor = settings.get_string("phosphor");
    const auto colour = phosphor == "White" ? kWhite : phosphor == "Amber" ? kAmber : kGreen;
    graphics_.set_phosphor(shade(colour, 62), shade(colour, 100));
    if (board_) {
      board_->set_phosphor(shade(colour, 100));
    }
    speaker_.set_volume(static_cast<int>(settings.get_int("speaker_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("qx10", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("bank_port", bank_port_);
        ar.sync("rom_out", rom_out_);
        ar.sync("cmos_in", cmos_in_);
        ar.sync("operands_left", operands_left_);
        ar.sync("ticks", ticks_);
        ar.sync("keyboard_clock", keyboard_clock_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("dma_time", dma_time_);
        ar.sync("bus_held", bus_held_);
        ar.sync("motor_count", motor_count_);
        ar.sync("clock_time", clock_time_);
        ar.sync("wave_time", wave_time_);
        ar.sync("wave_at", wave_at_);
        ar.sync("clock_a", clock_a_);
        ar.sync("clock_b", clock_b_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_full", printer_full_);
        ar.sync("printer_interrupts", printer_interrupts_);
        ar.sync("printer_control", printer_control_);
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("cmos", std::span(cmos_));
      });
      graphics_.sync_state(ar);
      keyboard_.sync_state(ar);
      speaker_.sync_state(ar);
      fast_timer_.sync_state(ar);
      timer_.sync_state(ar);
      master_.sync_state(ar);
      slave_.sync_state(ar);
      dma_.sync_state(ar);
      option_dma_.sync_state(ar);
      sio_.sync_state(ar);
      clock_.sync_state(ar);
      fdc_.sync_state(ar);
      if (card_) {
        ar.sync("upper_bank_port", upper_bank_port_);
        card_->sync_state(ar);
        board_->sync_state(ar);
        ar.section("hard_disk", 1, [&] {
          sync_hard_disks(ar);
          hard_disk_.sync_state(ar);
        });
      }
      sync_disks(ar);
      set_track_mode();
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    ++cpu_.TotalExecutedCycles; // the board adds a wait to each opcode's fetch
    return peek_bus(address);
  }
  std::uint8_t read(std::uint16_t address) {
    if (operands_left_ != 0) [[unlikely]] {
      --operands_left_;
      return interrupt_byte(); // the address of the interrupt controllers' CALL
    }
    return peek_bus(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kResidentStart) {
      ram_[address] = value;
    } else if (cmos_in_ && address >= kUpperStart) {
      cmos_[address & (kCmosSize - 1)] = value;
    } else if (rom_out_ && !external_memory()) {
      bank_byte(address) = value;
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address >= kResidentStart) {
      return ram_[address];
    }
    if (cmos_in_ && address >= kUpperStart) {
      return cmos_[address & (kCmosSize - 1)];
    }
    if (!rom_out_) {
      return rom_[address & (rom_.size() - 1)];
    }
    return external_memory() ? std::uint8_t{0xFF} : bank_byte(address);
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    const auto value = read_port(port & 0xFF, time);
    next_sync_ = time;
    return value;
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    write_port(port & 0xFF, value, time);
    next_sync_ = time;
  }

  // An interrupt is a CALL from the 8259s: the Z80 reads the opcode here and the address with its next two reads, for
  // which it counts the program counter on. The board's interrupts depend on the return address being the right one all
  // the same, so it is set back by as much first.
  std::uint8_t fetch_vector() {
    const auto value = interrupt_byte();
    if (cpu_.InterruptMode() == 0 && value == 0xCD) {
      operands_left_ = 2;
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(pc - 2));
    }
    return value;
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return 0xFF;
  }

  // Whether the Z80 stands still for this cycle. While the 8088 runs, its next instruction runs here.
  [[nodiscard]] bool bus_taken() {
    if (card_ && card_->running()) {
      const auto least = now() + 1; // before the step, which moves now()
      const auto end = std::max(card_->step(), least);
      cpu_.TotalExecutedCycles += end - now() - 1; // the caller counts one
      if (frame_done_) {
        next_sync_ = now();
      }
      return true;
    }
    return bus_held_;
  }
  void catch_up_disks() {
    run_floppy(now());
    hard_disk_.run_to(microseconds(now()));
  }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    update_interrupts();
    next_sync_ = next_event(time);
  }

  // ---- the 8088 (cores/qx10/card8088.h) ----
  [[nodiscard]] std::span<std::uint8_t> memory() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> picture_memory() { return board_->memory(); }
  std::uint8_t card_in(std::uint16_t port) {
    if (port >= qx10::EmulationBoard::kFirstPort && port <= qx10::EmulationBoard::kLastPort) {
      return board_->read(port, now());
    }
    return port < 0x100 ? in(port) : std::uint8_t{0xFF};
  }
  void card_out(std::uint16_t port, std::uint8_t value) {
    if (port >= qx10::EmulationBoard::kFirstPort && port <= qx10::EmulationBoard::kLastPort) {
      board_->write(port, value);
    } else if (port < 0x100) {
      out(port, value);
    }
  }
  std::uint8_t interrupt_byte() {
    const auto value = master_.inta();
    next_sync_ = now();
    return master_.cascade() == kSlaveLine ? slave_.inta() : value;
  }
  [[nodiscard]] bool bus_held() const { return bus_held_; }
  void run_devices(std::int64_t time) {
    cpu_.TotalExecutedCycles += std::max<std::int64_t>(time - now(), 0);
    sync();
  }
  [[nodiscard]] std::int64_t next_device_event() const { return next_sync_; }

  // ---- the DMA controller's bus (devices/io/i8237/i8237.h) ----
  // The 8088 has every bank whole.
  std::uint8_t dma_memory_read(int /*channel*/, std::uint16_t address) {
    return card_ && card_->running() ? bank_byte(address) : peek_bus(address);
  }
  void dma_memory_write(int /*channel*/, std::uint16_t address, std::uint8_t value) {
    if (card_ && card_->running()) {
      bank_byte(address) = value;
    } else {
      write(address, value);
    }
  }
  std::uint8_t dma_device_read(int channel) {
    if (channel != kFloppyChannel) {
      return 0xFF;
    }
    const auto value = fdc_.dma_read();
    request_dma();
    return value;
  }
  // A verify transfer: the floppy controller hands the byte over, and nothing stores it. Epson's diagnostic disk checks
  // a track so, for its CRCs alone.
  void dma_device_verify(int channel) { static_cast<void>(dma_device_read(channel)); }
  void dma_device_write(int channel, std::uint8_t value) {
    if (channel == kFloppyChannel) {
      fdc_.dma_write(value);
      request_dma();
    }
  }
  void dma_end(int /*channel*/) { fdc_.terminal_count(); }

private:
  using Card = qx10::Card8088<Qx10>;

  static constexpr int kFloppyChannel = 0;
  // The timers' outputs.
  static constexpr int kSpeakerLength = 0; // of timer_: how long the speaker sounds
  static constexpr int kSlowInterrupt = 1; // of timer_
  static constexpr int kFastInterrupt = 2; // of timer_
  static constexpr int kSpeakerPitch = 0;  // of fast_timer_
  static constexpr int kKeyboardClock = 1; // of fast_timer_
  static constexpr int kSerialClock = 2;   // of fast_timer_
  static constexpr int kMotorsOff = 0x800; // the count that stops the drives

  // ---- memory ----
  // The bank port's bits 4 to 7 each choose a bank of 64K; the lowest wins. The QX-16 has a second port, whose bit 0
  // chooses the other 256K; its programs write the bank's bits there too, but count on this one's.
  [[nodiscard]] std::size_t bank() const {
    const bool upper = (upper_bank_port_ & 1) != 0 && ram_.size() > kRamSize;
    for (std::size_t i = 0; i < 4; ++i) {
      if ((bank_port_ >> (4 + i) & 1) != 0) {
        return i * kBankSize + (upper ? kRamSize : 0);
      }
    }
    return 0;
  }
  [[nodiscard]] std::uint8_t bank_byte(std::uint16_t address) const { return ram_[bank() + address]; }
  [[nodiscard]] std::uint8_t& bank_byte(std::uint16_t address) { return ram_[bank() + address]; }
  [[nodiscard]] bool external_memory() const {
    return (bank_port_ & 0x08) != 0 || ((upper_bank_port_ & 1) != 0 && ram_.size() == kRamSize);
  } // an option card's, and there is none

  // ---- ports ----
  std::uint8_t read_port(int port, std::int64_t time) {
    switch (port >> 2) {
    case 0x00 >> 2:
      return timer_.read(port & 3);
    case 0x04 >> 2:
      return fast_timer_.read(port & 3);
    case 0x08 >> 2:
      return (port & 2) == 0 ? master_.read(port & 1) : 0xFF;
    case 0x0C >> 2:
      return (port & 2) == 0 ? slave_.read(port & 1) : 0xFF;
    case 0x10 >> 2:
      if ((port & 1) == 0) {
        polled_ = true; // the keyboard's channel
      }
      if ((port & 2) == 0) {
        // Taking a character drops the chip's request until the next one has moved up. The interrupt controller sees
        // edges only: without this one, characters left waiting (the keyboard's answer to Valdocs' start) would keep
        // the keyboard silent for good.
        master_.set_request(4, false);
      }
      return sio_.read(port & 1, (port & 2) != 0);
    case 0x14 >> 2:
      return read_printer(port & 3);
    case 0x18 >> 2:
      return switches_;
    case 0x2C >> 2:
    case 0x38 >> 2:
      return graphics_.read(port, time);
    case 0x30 >> 2:
      return static_cast<std::uint8_t>((fdc_.int_pending() ? 0x01 : 0) | ((motor_count_ & kMotorsOff) != 0 ? 0x02 : 0) |
                                       0x08 | (bank_port_ & 0xF0)); // bit 3: there are drives
    case 0x34 >> 2:
      if ((port & 2) != 0) {
        return 0xFF;
      }
      return (port & 1) == 0 ? fdc_.read_status() : fdc_.read_data();
    case 0x3C >> 2:
      return (port & 3) == 0 ? clock_.read() : 0xFF;
    case 0x40 >> 2:
    case 0x44 >> 2:
    case 0x48 >> 2:
    case 0x4C >> 2:
      return dma_.read(port & 15);
    case 0x50 >> 2:
    case 0x54 >> 2:
    case 0x58 >> 2:
    case 0x5C >> 2:
      return option_dma_.read(port & 15);
    case 0x80 >> 2:
    case 0x84 >> 2:
      return has_hard_disk_ ? hard_disk_.read(port & 7, microseconds(time)) : std::uint8_t{0xFF};
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value, std::int64_t time) {
    switch (port >> 2) {
    case 0x00 >> 2:
      timer_.write(port & 3, value);
      timer_outputs(time);
      break;
    case 0x04 >> 2:
      fast_timer_.write(port & 3, value);
      timer_outputs(time);
      break;
    case 0x08 >> 2:
      if ((port & 2) == 0) {
        master_.write(port & 1, value);
      }
      break;
    case 0x0C >> 2:
      if ((port & 2) == 0) {
        slave_.write(port & 1, value);
      }
      break;
    case 0x10 >> 2:
      sio_.write(port & 1, (port & 2) != 0, value);
      break;
    case 0x14 >> 2:
      write_printer(port & 3, value);
      break;
    case 0x18 >> 2:
      bank_port_ = value;
      timer_.gate(kSpeakerLength, (value & 0x01) != 0);
      timer_.gate(kFastInterrupt, (value & 0x02) != 0);
      timer_outputs(time);
      break;
    case 0x1C >> 2:
      rom_out_ = (value & 1) != 0;
      break;
    case 0x20 >> 2:
      cmos_in_ = (value & 1) != 0;
      break;
    case 0x24 >> 2:
      if (card_ && (value & 1) != 0) {
        card_->start(time);
      } else if (card_) {
        card_->stop();
      }
      break;
    case 0x28 >> 2:
      if (qx16_) {
        upper_bank_port_ = value;
      }
      break;
    case 0x2C >> 2:
    case 0x38 >> 2:
      graphics_.write(port, value, time);
      break;
    case 0x30 >> 2: // any write starts the motors
      motor_count_ = 0;
      set_motors(true);
      break;
    case 0x34 >> 2:
      if ((port & 3) == 1) {
        fdc_.write_data(value);
      }
      break;
    case 0x3C >> 2:
      if ((port & 3) == 0) {
        write_clock(value);
      } else if ((port & 3) == 1) {
        clock_.set_address(value);
      }
      break;
    case 0x40 >> 2:
    case 0x44 >> 2:
    case 0x48 >> 2:
    case 0x4C >> 2:
      dma_.write(port & 15, value);
      break;
    case 0x50 >> 2:
    case 0x54 >> 2:
    case 0x58 >> 2:
    case 0x5C >> 2:
      option_dma_.write(port & 15, value);
      break;
    case 0x80 >> 2:
    case 0x84 >> 2:
      if (has_hard_disk_) {
        hard_disk_.write(port & 7, value, microseconds(time));
      }
      break;
    default:
      break;
    }
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    // The monitor shows one of the two boards, and that one's picture makes the frames.
    if (graphics_.run_to(time) && !board_shown()) {
      finish_picture(graphics_.pixels(), kOpaque);
    }
    if (board_ && board_->run_to(time) && board_->shown()) {
      finish_picture(board_->pixels(), board_->border());
    }
    if (!frame_done_ && time - frame_base_ > kLongestFrame) {
      finish_picture(board_shown() ? board_->pixels() : graphics_.pixels(), kOpaque);
    }
    run_timers(time);
    run_clock(time);
    run_floppy(time);
  }
  [[nodiscard]] std::int64_t next_event(std::int64_t time) const {
    constexpr std::int64_t kDiskStep = 32; // a byte passes every 128 cycles
    if (dma_.active()) {
      return time + 1;
    }
    auto next = std::min(graphics_.next_line_at(), (ticks_ + ticks_to_change()) * kTimerCycles);
    if (board_) {
      next = std::min(next, board_->next_line_at());
    }
    if (drives_[0].motor_on) {
      next = std::min(next, time + kDiskStep);
    }
    return std::max(next, time + 1);
  }

  // ---- interrupts ----
  static constexpr int kSlaveLine = 7;
  void update_interrupts() {
    slave_.set_request(0, printer_interrupts_ && !printer_full_);
    slave_.set_request(2, clock_.irq());
    slave_.set_request(5, timer_.output(kSlowInterrupt));
    master_.set_request(1, timer_.output(kFastInterrupt));
    master_.set_request(4, sio_.interrupt_request());
    master_.set_request(6, fdc_.int_pending());
    master_.set_request(kSlaveLine, slave_.interrupt());
    const bool to_card = card_ && card_->running();
    cpu_.FlagI = master_.interrupt() && !to_card;
    if (to_card) {
      card_->unit().cpu().set_intr(master_.interrupt());
    }
  }

  // ---- the timers ----
  [[nodiscard]] bool speaker_sounds() const {
    // Bit 2 of the bank port lets the speaker sound for good; the timer's channel, by its output going low, for a time.
    return (bank_port_ & 0x04) != 0 || !timer_.output(kSpeakerLength);
  }
  // The fast clock's ticks until something may change that matters outside the timers.
  [[nodiscard]] std::int64_t ticks_to_change() const {
    std::int64_t ticks = kSlowTicks - ticks_ % kSlowTicks;
    ticks = std::min<std::int64_t>(ticks, timer_.clocks_to_change(kFastInterrupt));
    ticks = std::min<std::int64_t>(ticks, fast_timer_.clocks_to_change(kKeyboardClock));
    if (sio_.tx_busy(1)) {
      ticks = std::min<std::int64_t>(ticks, fast_timer_.clocks_to_change(kSerialClock));
    }
    return std::max<std::int64_t>(ticks, 1);
  }
  void run_timers(std::int64_t time) {
    const std::int64_t end = time / kTimerCycles;
    while (ticks_ < end) {
      auto step = std::min(end - ticks_, ticks_to_change());
      if (speaker_sounds()) {
        step = std::min<std::int64_t>(step, std::max(fast_timer_.clocks_to_change(kSpeakerPitch), 1));
      }
      const int clocks = static_cast<int>(step);
      ticks_ += step;
      timer_.clock(kFastInterrupt, clocks);
      fast_timer_.clock(kSpeakerPitch, clocks);
      fast_timer_.clock(kKeyboardClock, clocks);
      const int serial_clocks = fast_timer_.clock(kSerialClock, clocks);
      if (serial_clocks != 0 && sio_.tx_busy(1)) {
        sio_.clock(1);
      }
      if (ticks_ % kSlowTicks == 0) {
        timer_.clock(kSpeakerLength);
        timer_.clock(kSlowInterrupt);
      }
      timer_outputs(ticks_ * kTimerCycles);
    }
  }
  // What the timers' outputs do besides interrupting.
  void timer_outputs(std::int64_t time) {
    const bool speaker = speaker_sounds() && fast_timer_.output(kSpeakerPitch);
    if (speaker != speaker_.level()) {
      const auto at = std::clamp<std::int64_t>(time - frame_base_, 0, audio_time());
      speaker_.set_level(synth_, static_cast<std::uint32_t>(at), speaker);
    }
    const bool keyboard_clock = fast_timer_.output(kKeyboardClock);
    if (keyboard_clock != keyboard_clock_) {
      keyboard_clock_ = keyboard_clock;
      if (const auto character = keyboard_.set_clock(keyboard_clock, time)) {
        sio_.receive(0, *character);
      }
      if (!keyboard_clock) {
        sio_.clock(0);
      }
    }
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    if (channel == 0) {
      static_cast<Qx10*>(context)->keyboard_.receive(character);
    } else if (channel == 1) {
      auto& machine = *static_cast<Qx10*>(context);
      if (machine.has_printer_) {
        machine.print(character);
      }
    }
  }

  // ---- the disks ----
  void set_motors(bool on) {
    for (auto& drive : drives_) {
      drive.motor_on = on;
    }
  }
  // The requests are active low, and the controller is set up for that.
  void request_dma() { dma_.set_dreq(kFloppyChannel, !fdc_.data_request()); }
  void run_floppy(std::int64_t time) {
    if (floppy_time_ < time) {
      fdc_.clock(static_cast<int>(time - floppy_time_));
      floppy_time_ = time;
    }
    request_dma();
    while (dma_time_ < time && dma_.active()) {
      dma_.set_hlda(dma_.hrq());
      dma_.clock(*this);
      ++dma_time_;
    }
    dma_time_ = time;
    bus_held_ = dma_.active() && dma_.hrq();
  }

  // The QX-16's hard disk: the machine shows its controller only with one connected.
  [[nodiscard]] static std::int64_t microseconds(std::int64_t time) { return time * 625 / 2496; }
  [[nodiscard]] std::shared_ptr<devices::DiskImage> open_hard_disk(std::vector<std::uint8_t> image) const override {
    return devices::DiskImage::open(std::move(image));
  }
  void hard_disk_changed(devices::DiskImage* image) override {
    has_hard_disk_ = image != nullptr;
    hard_disk_.attach(image);
  }
  [[nodiscard]] bool light_on() const override { return Base::light_on() || hard_disk_.busy(); }

  // ---- the clock ----
  void write_clock(std::uint8_t value) {
    if (clock_.address() == 10) {
      clock_a_ = value;
    } else if (clock_.address() == 11) {
      clock_b_ = value;
    }
    clock_.write(value);
  }
  void run_clock(std::int64_t time) {
    const auto elapsed = microseconds(time) - clock_time_;
    clock_time_ += elapsed;
    clock_.advance(static_cast<int>(elapsed));

    // The clock's square wave counts how long the drives have been left alone. The rate is in register A, 256 Hz to
    // 2 Hz (and faster), and register B's bit 3 lets it out.
    const auto passed = time - wave_time_;
    wave_time_ = time;
    int rate = clock_a_ & 0x0F;
    if ((clock_b_ & 0x08) == 0 || rate == 0) {
      wave_at_ = 0;
      return;
    }
    if (rate < 3) {
      rate += 7; // 1 and 2 are the same as 8 and 9
    }
    // A cycle of the crystal, 32,768 Hz, is 975/8 of the CPU's.
    const std::int64_t period = std::int64_t{975} << (rate - 1);
    wave_at_ += passed * 8;
    while (wave_at_ >= period) {
      wave_at_ -= period;
      if ((motor_count_ & kMotorsOff) == 0) {
        ++motor_count_;
        if ((motor_count_ & kMotorsOff) != 0) {
          set_motors(false);
        }
      }
    }
  }

  // ---- the printer ----
  // An 8255 whose port A is an output with a handshake (mode 1); port B has the printer's lines, and port C's low bits
  // the ones to it.
  std::uint8_t read_printer(int reg) const {
    switch (reg) {
    case 0:
      return printer_data_;
    // Bit 3 no fault, 4 no paper, 5 busy, 6 connected, 7 on line; all high with nothing there.
    // On the QX-16 bit 1 says which half of the memory port 28 has chosen: Valdocs' system knows the machine by it.
    case 1:
      return static_cast<std::uint8_t>((has_printer_ ? 0xC8 : 0xF8) | (upper_bank_port_ & 1) << 1);
    case 2:
      return static_cast<std::uint8_t>((printer_control_ & 0x37) | (printer_interrupts_ && !printer_full_ ? 0x08 : 0) |
                                       (printer_interrupts_ ? 0x40 : 0) | (printer_full_ ? 0 : 0x80));
    default:
      return 0xFF;
    }
  }
  void write_printer(int reg, std::uint8_t value) {
    if (reg == 0) {
      printer_data_ = value;
      printer_full_ = true;
    } else if (reg == 2) {
      set_printer_control(value);
    } else if (reg == 3) {
      if ((value & 0x80) != 0) { // the ports' modes: port A's latch and port C are cleared
        printer_full_ = false;
        printer_interrupts_ = false;
        printer_control_ = 0;
        set_track_mode();
        return;
      }
      const auto bit = static_cast<std::uint8_t>(1U << (value >> 1 & 7));
      const bool set = (value & 1) != 0;
      if (bit == 0x40) {
        printer_interrupts_ = set;
      } else {
        set_printer_control(static_cast<std::uint8_t>(set ? printer_control_ | bit : printer_control_ & ~bit));
      }
    }
  }
  void set_printer_control(std::uint8_t value) {
    const bool strobe = (printer_control_ & 0x01) != 0 && (value & 0x01) == 0;
    printer_control_ = value;
    set_track_mode();
    if (strobe && has_printer_) {
      print(printer_data_);
      printer_full_ = false; // its acknowledgement
    }
  }

  // Bit 1 of the port is the QX-16's for its drives: while it is low, the board makes two steps of each, and the
  // QX-10's programs find 40 tracks.
  void set_track_mode() {
    for (auto& drive : drives_) {
      drive.tracks_per_pulse = qx16_ && (printer_control_ & 0x02) == 0 ? 2 : 1;
    }
  }

  // ---- the picture ----
  [[nodiscard]] bool board_shown() const { return board_ && board_->shown(); }
  void finish_picture(std::span<const std::uint32_t> picture, std::uint32_t border) {
    std::ranges::fill(pixels_, border);
    for (int y = 0; y < qx10::GraphicsCard::kHeight; ++y) {
      const auto row =
          picture.subspan(static_cast<std::size_t>(y) * qx10::GraphicsCard::kWidth, qx10::GraphicsCard::kWidth);
      std::ranges::copy(row, pixels_.begin() + static_cast<std::ptrdiff_t>(y + kBorderY) * kViewWidth + kBorderX);
    }
    frame_done_ = true;
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    std::ranges::fill(graphics_.memory(), std::uint8_t{0});
    if (board_) {
      std::ranges::fill(board_->memory(), std::uint8_t{0});
      card_->power_on();
    }
    keyboard_.reset();
    timer_.reset();
    fast_timer_.reset();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto time = now();
    catch_up(time);
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    operands_left_ = 0;
    bank_port_ = 0;
    upper_bank_port_ = 0;
    if (card_) {
      card_->stop();
      board_->reset();
    }
    rom_out_ = false;
    cmos_in_ = false;
    timer_.gate(kSpeakerLength, false);
    timer_.gate(kSlowInterrupt, true);
    timer_.gate(kFastInterrupt, false);
    for (int channel = 0; channel < 3; ++channel) {
      fast_timer_.gate(channel, true);
    }
    master_.reset();
    slave_.reset();
    dma_.reset();
    option_dma_.reset();
    bus_held_ = false;
    sio_.reset();
    sio_.set_cts(0, true); // the keyboard's lines are wired active
    sio_.set_dcd(0, true);
    // MAME's qx10.cpp names channel B RS-232. These active lines make the printer ready: CTS is RR0 bit 5 and DCD RR0
    // bit 3 in Z80Dart.
    sio_.set_cts(1, has_printer_);
    sio_.set_dcd(1, has_printer_);
    graphics_.reset();
    fdc_.reset();
    hard_disk_.reset();
    motor_count_ = 0;
    set_motors(true);
    printer_full_ = false;
    printer_interrupts_ = false;
    printer_control_ = 0;
    set_track_mode();
    next_sync_ = time;
  }

  void read_controls(const InputFrame& input) override {
    std::array<std::uint8_t, qx10::kRows> matrix{};
    for (std::size_t row = 0; row < matrix.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int index = key_index_[row][bit];
        if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
          matrix[row] = static_cast<std::uint8_t>(matrix[row] | 1U << bit);
        }
      }
    }
    keyboard_.set_keys(matrix);
  }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    if (qx16_ && is_dos_size(image.size())) {
      return devices::flux_from_pc_sectors(image, dos_geometry(static_cast<int>(image.size() / kDosCylinder)));
    }
    return devices::load_cpm_disk(image, name, "qx10", "qx10");
  }
  // A disk of 40 tracks in the QX-16's drives has them two steps apart.
  void disk_changed(std::size_t drive) override {
    constexpr int kMost40TrackCylinders = 42; // a few disks have a track or two more
    const auto& disk = drives_[drive].disk;
    drives_[drive].steps_per_track = qx16_ && disk && disk->cylinders() <= kMost40TrackCylinders ? 2 : 1;
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    if (qx16_ && name.ends_with(".img")) {
      if (auto image = dos_image(disk)) {
        return Written{std::move(*image), "img", false, {}};
      }
    }
    auto file = devices::write_cpm_disk(disk, name, "qx10", "img cpm");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override { out.push_back({"Bank port", bank_port_, 8}); }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    video_domain_.rebind(graphics_.memory());
    cmos_domain_.rebind(cmos_);
    rom_domain_.rebind(rom_);
    out.insert(out.end(), {&ram_domain_, &video_domain_, &cmos_domain_, &rom_domain_});
    if (card_) {
      board_domain_.rebind(board_->memory());
      out.insert(out.end(), {&board_domain_, &card_->unit().bus_domain()});
    }
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    if (id == ServiceId::SaveRam) {
      return static_cast<SaveRam*>(this);
    }
    if (card_ && card_->running()) { // the debugger gets the processor that runs as it opens
      switch (id) {
      case ServiceId::Debuggable:
        return static_cast<Debuggable*>(&card_->unit());
      case ServiceId::Disassembler:
        return static_cast<Disassembler*>(&card_->unit());
      case ServiceId::Tracer:
        return static_cast<Tracer*>(&card_->unit());
      case ServiceId::ExecHooks:
        return static_cast<ExecHooks*>(&card_->unit());
      default:
        break;
      }
    }
    return Base::query_service(id);
  }

  // ---- SaveRam: what the battery keeps, the 2K and the clock's 50 bytes ----
  [[nodiscard]] std::string save_ram_name() const override { return qx16_ ? "QX-16-cmos" : "QX-10-cmos"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> out(cmos_.begin(), cmos_.end());
    const auto clock = clock_.ram();
    out.insert(out.end(), clock.begin(), clock.end());
    return out;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    cmos_.fill(0);
    std::array<std::uint8_t, devices::Mc146818::kRamSize> clock{};
    if (data.size() == cmos_.size() + clock.size()) {
      std::ranges::copy(data.first(cmos_.size()), cmos_.begin());
      std::ranges::copy(data.subspan(cmos_.size()), clock.begin());
    }
    clock_.set_ram(clock);
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return qx10::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"qx10"}; }

  bool qx16_;
  std::vector<std::uint8_t> rom_;
  qx10::GraphicsCard graphics_;
  qx10::HasciKeyboard keyboard_;
  std::uint8_t switches_;
  std::unique_ptr<Card> card_;                  // the QX-16's 8088
  std::unique_ptr<qx10::EmulationBoard> board_; // and its second video board
  devices::OneBitBeeper speaker_{"speaker"};
  devices::I8253 timer_;      // the speaker's length and the two interrupts
  devices::I8253 fast_timer_; // the speaker's pitch and the serial clocks
  devices::I8259 master_{true};
  devices::I8259 slave_{false};
  devices::I8237A<> dma_;
  devices::I8237A<> option_dma_; // for option cards
  devices::Z80Dart sio_;         // a uPD7201, the same but for modes that nothing here uses: A the keyboard, B RS-232
  devices::Mc146818 clock_;
  devices::Upd765 fdc_;
  devices::Wd1002 hard_disk_{0};
  bool has_hard_disk_ = false;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kCmosSize> cmos_{};

  std::uint8_t bank_port_ = 0;
  std::uint8_t upper_bank_port_ = 0;
  bool rom_out_ = false;
  bool cmos_in_ = false;
  int operands_left_ = 0; // of an interrupt's CALL

  std::int64_t ticks_ = 0; // of the timers' fast clock
  bool keyboard_clock_ = false;
  std::int64_t floppy_time_ = 0;
  std::int64_t dma_time_ = 0;
  bool bus_held_ = false;
  int motor_count_ = 0;
  std::int64_t clock_time_ = 0; // microseconds
  std::int64_t wave_time_ = 0;
  std::int64_t wave_at_ = 0;
  std::uint8_t clock_a_ = 0;
  std::uint8_t clock_b_ = 0;

  std::uint8_t printer_data_ = 0;
  std::uint8_t printer_control_ = 0;
  bool printer_full_ = false;
  bool printer_interrupts_ = false;

  std::array<std::array<int, 8>, qx10::kRows> key_index_{};
  std::vector<std::uint32_t> pixels_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain cmos_domain_{"CMOS RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain board_domain_{"Video board RAM", {}};
};

class Qx10Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    std::vector<MachinePreset> presets;
    presets.push_back({"qx10",
                       "Epson QX-10",
                       "The monochrome QX-10 (1983), with the HASCI keyboard.",
                       {{"model", SettingValue(std::string("qx10"))}, {"video", SettingValue(std::string("mono"))}}});
    presets.push_back({"qx10-colour",
                       "Epson QX-10 (colour)",
                       "The QX-10 with the colour graphics card.",
                       {{"model", SettingValue(std::string("qx10"))}, {"video", SettingValue(std::string("colour"))}}});
    presets.push_back({"qx16",
                       "Epson QX-16",
                       "The QX-10 with an 8088 beside the Z80 (1985): CP/M and MS-DOS.",
                       {{"model", SettingValue(std::string("qx16"))}}});
    return presets;
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"qx10",
                                "Epson QX-10",
                                "QX10",
                                "Epson QX-10",
                                "Vitrine contributors",
                                "Epson's desktop CP/M computer, with 256K, high-resolution graphics and the Valdocs "
                                "keyboard.",
                                "Epson",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"qx10", "Zilog Z80A, 4 MHz", "NEC uPD7220, 640 by 400", "Speaker", "256K",
         "Two 5.25-inch disk drives (uPD765A)"},
        {"qx16", "Zilog Z80A, 4 MHz, and Intel 8088-2, 5.3 MHz", "NEC uPD7220, 640 by 400, and a board like IBM's",
         "Speaker", "512K", "Two 5.25-inch disk drives of 720K (uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"qx10.ipl006",
         "QX-10 ROM, version 006",
         true,
         {{"67cc0ae5055d472aa42eb40cddff6da69ffc6553", 2048, "ipl006.bin", S::Ideal}}},
        {"qx10.font",
         "QX-10 character ROM",
         true,
         {{"9b96f6d78cfd402f8aec7c063ffb70a21b78eff0", 4096, "qga.2e", S::Ideal}}},
        {"qx10.keyboard",
         "QX-10 keyboard ROM (8049)",
         true,
         {{"26b7f447acfe2c605dbe0fc98e6c777f0fa8a94d", 2048, "mbl8049h.5a", S::Ideal}}},
        {"qx10.ipl003",
         "QX-10 ROM, version 003",
         false,
         {{"cc8c7d1aa0cca8f9753d40698b2dc6802fd5f890", 2048, "ipl003.bin", S::Ideal}}},
        {"qx16.ipl",
         "QX-16 ROM for its Z80, version 3.1H",
         false,
         {{"a1439c0cd1b1c5a30ae08ed3d439acbfc1b0759b", 8192, "IPL3.1H.BIN", S::Ideal}}},
        {"qx16.bios",
         "QX-16 BIOS for its 8088, version 2.26H",
         false,
         {{"2999423882bd4b6e33fa2f40e1c2677bc103a79b", 16384, "BIOS.2.26H.BIN", S::Ideal}}},
        {"qx16.font",
         "QX-16 video emulation board, characters",
         false,
         {{"0e1663eedd50d4990dbc2a7c6497b27180b49582", 8192, "ICRT-CHARGEN.BIN", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Qx10>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{
        {"Key Stop", "Escape"},
        {"Key Undo", "Left Alt+Z"},
        {"Key Tab Rel", "Left Alt+R"},
        {"Key Tab Set", "Left Alt+T"},
        {"Key Dec Tab", "Left Alt+E"},
        {"Key Copy Disk", "Left Alt+C"},
        {"Key Store", "Left Alt+S"},
        {"Key Retrieve", "Left Alt+G"},
        {"Key Mar Sel", "Left Alt+M"},
        {"Key Print", "Left Alt+P"},
        {"Key Index", "Left Alt+N"},
        {"Key Mail", "Left Alt+A"},
        {"Key Calc", "Left Alt+K"},
        {"Key Sched", "Left Alt+H"},
        {"Key Half", "Left Alt+F"},
        {"Key Draw", "Left Alt+D"},
        {"Key Bold", "Left Alt+B"},
        {"Key Style", "Left Alt+Y"},
        {"Key Italic", "Left Alt+I"},
        {"Key Size", "Left Alt+V"},
        {"Key Pad Equals", "Left Alt+="},
        {"Key Tab", "Tab"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Left Ctrl", "Left Ctrl"},
        {"Key Right Ctrl", "Right Ctrl"},
        {"Key Grph Shift", "Right Alt"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Backspace", "Backspace"},
        {"Key Delete", "Delete"},
        {"Key Insert", "Insert"},
        {"Key Line", "Home"},
        {"Key Word", "End"},
        {"Key Menu", "PageUp"},
        {"Key Help", "PageDown"},
        {"Key Caret", "`"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Less Than", "["},
        {"Key Greater Than", "]"},
        {"Key Backslash", "\\"},
        {"Key Semicolon", ";"},
        {"Key Apostrophe", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Pad Divide", "Keypad /"},
        {"Key Pad Multiply", "Keypad *"},
        {"Key Pad Minus", "Keypad -"},
        {"Key Pad Plus", "Keypad +"},
        {"Key Pad Period", "Keypad ."},
        {"Key Pad Enter", "Keypad Enter"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
      bindings[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
    }
    return bindings;
  }
};

} // namespace

const CoreFactory& qx10_factory() {
  static const Qx10Factory factory;
  return factory;
}

} // namespace vitrine::cores
