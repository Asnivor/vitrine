// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/epson/qx10.cpp (BSD-3-Clause, copyright-holders Mariusz Wojcieszek, Angelo Salese,
//               Brian Johnson)

// The Epson QX-10: a desktop CP/M computer of 1983. A Z80 with 256K in four banks, a uPD7220 with its own memory for
// the screen, two disk drives behind a uPD765A and a DMA controller, and a clock and 2K of memory on a battery.
// docs/qx10.md has the details.
//
// Its interrupts are the 8080's: the Z80 stays in mode 0, and the interrupt controllers put a CALL on the bus.

#include "cores/qx10/qx10.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/qx10/graphics.h"
#include "cores/qx10/keyboard.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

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

constexpr std::int64_t kCpuHz = 3'993'600; // 15.9744 MHz / 4
constexpr std::int64_t kTimerCycles = 2;   // of the CPU, in one of the timers' fast clock (1.9968 MHz)
constexpr std::int64_t kSlowTicks = 1664;  // of the fast clock, in one of the slow (1200 Hz)

constexpr std::size_t kBankSize = 0x10000;
constexpr std::size_t kRamSize = 4 * kBankSize;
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
    s.add_enum("model", "Model", "The machine.", "qx10", {{"qx10", "Epson QX-10"}});
    s.add_enum("video", "Video card",
               "The card and its monitor. The monochrome card mixes text and graphics; the colour card has eight "
               "colours. A program is made for one of them.",
               "mono", {{"mono", "Monochrome (Q10GMS)"}, {"colour", "Colour (Q10CMS)"}});
    s.add_enum("rom", "ROM", "The version of the ROM that starts the machine.", "006",
               {{"006", "Version 006"}, {"003", "Version 003"}});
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

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The QX-10 needs its ROM \"" + id + "\": see the firmware manager");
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

class Qx10 final : public cpm::CpmMachine<Qx10>, private SaveRam {
  using Base = cpm::CpmMachine<Qx10>;

public:
  explicit Qx10(const CoreCreateParams& params)
      // Epson's SD-320 and its like: 40 tracks, two sides
      : Base("QX-10 Controller", static_cast<double>(kCpuHz), {40, 2, 300, 400, 6, 15}),
        rom_(required_rom(params, params.sync_settings.get_string("rom") == "003" ? "qx10.ipl003" : "qx10.ipl006",
                          kRomSize)),
        graphics_(params.sync_settings.get_string("video") == "colour" ? qx10::GraphicsCard::Kind::kColour
                                                                      : qx10::GraphicsCard::Kind::kMonochrome,
                  required_rom(params, "qx10.font", qx10::GraphicsCard::kFontSize)),
        keyboard_(required_rom(params, "qx10.keyboard", qx10::HasciKeyboard::kRomSize)) {
    pixels_.assign(static_cast<std::size_t>(kViewWidth) * kViewHeight, kOpaque);
    for (std::size_t row = 0; row < qx10::kRows; ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const char* name = qx10::kMatrix[row][bit];
        key_index_[row][bit] = name != nullptr ? static_cast<int>(controller_def_.add_button(name, "Keyboard")) : -1;
      }
    }
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "d88", "dsk", "cpm", "img", "hfe", "scp", "com"});
    has_printer_ = params.sync_settings.get_bool("printer");

    fdc_.configure_timing(kCpuHz);
    fdc_.uses_format_gap = true;
    fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    sio_.set_transmit_listener(&Qx10::serial_sent, this);
    sio_.set_receive_fifo(true);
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
  [[nodiscard]] Rational refresh_rate() const override { return graphics_.refresh_rate(); }
  void put_settings(const SettingsValues& settings) override {
    constexpr std::uint32_t kGreen = 0x40FF60;
    constexpr std::uint32_t kWhite = 0xE8F0FF;
    constexpr std::uint32_t kAmber = 0xFFB000;
    const auto& phosphor = settings.get_string("phosphor");
    const auto colour = phosphor == "White" ? kWhite : phosphor == "Amber" ? kAmber : kGreen;
    graphics_.set_phosphor(shade(colour, 62), shade(colour, 100));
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
      sync_disks(ar);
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
      ram_[bank() + address] = value;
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
      return rom_[address & (kRomSize - 1)];
    }
    return external_memory() ? std::uint8_t{0xFF} : ram_[bank() + address];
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

  [[nodiscard]] bool bus_taken() const { return bus_held_; }
  void catch_up_disks() { run_floppy(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    update_interrupts();
    next_sync_ = next_event(time);
  }

  // ---- the DMA controller's bus (devices/io/i8237/i8237.h) ----
  std::uint8_t dma_memory_read(int /*channel*/, std::uint16_t address) { return peek_bus(address); }
  void dma_memory_write(int /*channel*/, std::uint16_t address, std::uint8_t value) { write(address, value); }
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
  static constexpr int kFloppyChannel = 0;
  // The timers' outputs.
  static constexpr int kSpeakerLength = 0;   // of timer_: how long the speaker sounds
  static constexpr int kSlowInterrupt = 1;   // of timer_
  static constexpr int kFastInterrupt = 2;   // of timer_
  static constexpr int kSpeakerPitch = 0;    // of fast_timer_
  static constexpr int kKeyboardClock = 1;   // of fast_timer_
  static constexpr int kSerialClock = 2;     // of fast_timer_
  static constexpr int kMotorsOff = 0x800;   // the count that stops the drives

  // ---- memory ----
  // The bank port's bits 4 to 7 each choose a bank of 64K; the lowest wins.
  [[nodiscard]] std::size_t bank() const {
    for (std::size_t i = 0; i < 4; ++i) {
      if ((bank_port_ >> (4 + i) & 1) != 0) {
        return i * kBankSize;
      }
    }
    return 0;
  }
  [[nodiscard]] bool external_memory() const { return (bank_port_ & 0x08) != 0; } // an option card's, and there is none

  // ---- ports ----
  std::uint8_t read_port(int port, std::int64_t time) {
    switch (port >> 2) {
    case 0x00 >> 2: return timer_.read(port & 3);
    case 0x04 >> 2: return fast_timer_.read(port & 3);
    case 0x08 >> 2: return (port & 2) == 0 ? master_.read(port & 1) : 0xFF;
    case 0x0C >> 2: return (port & 2) == 0 ? slave_.read(port & 1) : 0xFF;
    case 0x10 >> 2:
      if ((port & 1) == 0) {
        polled_ = true; // the keyboard's channel
      }
      return sio_.read(port & 1, (port & 2) != 0);
    case 0x14 >> 2: return read_printer(port & 3);
    // The switches: 256K, and 128K on the video card.
    case 0x18 >> 2: return 0xE0;
    case 0x2C >> 2:
    case 0x38 >> 2: return graphics_.read(port, time);
    case 0x30 >> 2:
      return static_cast<std::uint8_t>((fdc_.int_pending() ? 0x01 : 0) | ((motor_count_ & kMotorsOff) != 0 ? 0x02 : 0) |
                                       0x08 | (bank_port_ & 0xF0)); // bit 3: there are drives
    case 0x34 >> 2:
      if ((port & 2) != 0) {
        return 0xFF;
      }
      return (port & 1) == 0 ? fdc_.read_status() : fdc_.read_data();
    case 0x3C >> 2: return (port & 3) == 0 ? clock_.read() : 0xFF;
    case 0x40 >> 2:
    case 0x44 >> 2:
    case 0x48 >> 2:
    case 0x4C >> 2: return dma_.read(port & 15);
    case 0x50 >> 2:
    case 0x54 >> 2:
    case 0x58 >> 2:
    case 0x5C >> 2: return option_dma_.read(port & 15);
    default: return 0xFF;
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
    case 0x10 >> 2: sio_.write(port & 1, (port & 2) != 0, value); break;
    case 0x14 >> 2: write_printer(port & 3, value); break;
    case 0x18 >> 2:
      bank_port_ = value;
      timer_.gate(kSpeakerLength, (value & 0x01) != 0);
      timer_.gate(kFastInterrupt, (value & 0x02) != 0);
      timer_outputs(time);
      break;
    case 0x1C >> 2: rom_out_ = (value & 1) != 0; break;
    case 0x20 >> 2: cmos_in_ = (value & 1) != 0; break;
    case 0x2C >> 2:
    case 0x38 >> 2: graphics_.write(port, value, time); break;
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
    case 0x4C >> 2: dma_.write(port & 15, value); break;
    case 0x50 >> 2:
    case 0x54 >> 2:
    case 0x58 >> 2:
    case 0x5C >> 2: option_dma_.write(port & 15, value); break;
    default: break;
    }
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    if (graphics_.run_to(time)) {
      finish_picture();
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
    if (drives_[0].motor_on) {
      next = std::min(next, time + kDiskStep);
    }
    return std::max(next, time + 1);
  }

  // ---- interrupts ----
  std::uint8_t interrupt_byte() {
    const auto value = master_.inta();
    return master_.cascade() == kSlaveLine ? slave_.inta() : value;
  }
  static constexpr int kSlaveLine = 7;
  void update_interrupts() {
    slave_.set_request(0, printer_interrupts_ && !printer_full_);
    slave_.set_request(2, clock_.irq());
    slave_.set_request(5, timer_.output(kSlowInterrupt));
    master_.set_request(1, timer_.output(kFastInterrupt));
    master_.set_request(4, sio_.interrupt_request());
    master_.set_request(6, fdc_.int_pending());
    master_.set_request(kSlaveLine, slave_.interrupt());
    cpu_.FlagI = master_.interrupt();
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
    const auto elapsed = time * 625 / 2496 - clock_time_; // microseconds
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
    case 0: return printer_data_;
    // Bit 3 no fault, 4 no paper, 5 busy, 6 connected, 7 on line; all high with nothing there.
    case 1: return has_printer_ ? 0xC8 : 0xF8;
    case 2:
      return static_cast<std::uint8_t>((printer_control_ & 0x37) | (printer_interrupts_ && !printer_full_ ? 0x08 : 0) |
                                       (printer_interrupts_ ? 0x40 : 0) | (printer_full_ ? 0 : 0x80));
    default: return 0xFF;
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
    if (strobe && has_printer_) {
      print(printer_data_);
      printer_full_ = false; // its acknowledgement
    }
  }

  // ---- the picture ----
  void finish_picture() {
    const auto picture = graphics_.pixels();
    for (int y = 0; y < qx10::GraphicsCard::kHeight; ++y) {
      const auto row = picture.subspan(static_cast<std::size_t>(y) * qx10::GraphicsCard::kWidth,
                                       qx10::GraphicsCard::kWidth);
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
    sio_.set_cts(1, false); // no cable
    sio_.set_dcd(1, false);
    graphics_.reset();
    fdc_.reset();
    motor_count_ = 0;
    set_motors(true);
    printer_full_ = false;
    printer_interrupts_ = false;
    printer_control_ = 0;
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
    return devices::load_cpm_disk(image, name, "qx10", "qx10");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "qx10", "img cpm");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"Bank port", bank_port_, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    video_domain_.rebind(graphics_.memory());
    cmos_domain_.rebind(cmos_);
    rom_domain_.rebind(rom_);
    out.insert(out.end(), {&ram_domain_, &video_domain_, &cmos_domain_, &rom_domain_});
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    return id == ServiceId::SaveRam ? static_cast<SaveRam*>(this) : Base::query_service(id);
  }

  // ---- SaveRam: what the battery keeps, the 2K and the clock's 50 bytes ----
  [[nodiscard]] std::string save_ram_name() const override { return "QX-10-cmos"; }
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

  std::vector<std::uint8_t> rom_;
  qx10::GraphicsCard graphics_;
  qx10::HasciKeyboard keyboard_;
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

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kCmosSize> cmos_{};

  std::uint8_t bank_port_ = 0;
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
};

class Qx10Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    std::vector<MachinePreset> presets;
    presets.push_back({"qx10", "Epson QX-10", "The monochrome QX-10 (1983), with the HASCI keyboard.",
                       {{"model", SettingValue(std::string("qx10"))}, {"video", SettingValue(std::string("mono"))}}});
    presets.push_back({"qx10-colour", "Epson QX-10 (colour)", "The QX-10 with the colour graphics card.",
                       {{"model", SettingValue(std::string("qx10"))}, {"video", SettingValue(std::string("colour"))}}});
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
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Qx10>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{
        {"Key Stop", "Escape"},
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
