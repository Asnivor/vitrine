// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/h8300/h8300.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hitachi's H8/328: an H8/300 with 24K of ROM, 1K of RAM, a free-running timer of 16 bits, two timers of 8 bits, a
// serial port, a converter with eight channels, and seven ports. Time is in states, the chip's clock.
//
// `Board` has:
//   std::uint8_t h8_328_read(std::uint16_t address);              // memory outside
//   void h8_328_write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t h8_328_pins(unsigned port);                      // the levels at port 1 to 7
//   std::uint8_t h8_328_analog(unsigned channel);                 // 0 to 255
//   void h8_328_output(unsigned timer, bool level, int ago);      // of an 8-bit timer, `ago` states back
//   void h8_328_elapsed(int states);                              // after every instruction, before the timers count
//   void h8_328_instruction(std::uint16_t pc, bool entered);      // before every instruction, for a debugger
template <typename Board>
class H8328 {
public:
  using Cpu = H8300<H8328>;

  static constexpr std::size_t kRomSize = 0x6000, kRamSize = 0x400;

  H8328(Board& board, std::span<const std::uint8_t, kRomSize> rom) : board_(board), rom_(rom) {}

  // The level of the chip's mode pins: the chip's own ROM at 0000h, or all of that outside.
  void set_rom_outside(bool outside) { rom_outside_ = outside; }

  void power_on() {
    ram_.fill(0);
    reset_registers();
    cpu_.power_on();
  }
  void reset() {
    reset_registers();
    cpu_.reset();
  }

  // One instruction, one interrupt, or a moment of sleep.
  void step() {
    int states = 0;
    if (const unsigned vector = cpu_.accepts() ? request() : 0; vector != 0) {
      states = cpu_.interrupt(vector);
      entered_ = true;
    } else if (cpu_.sleeping()) {
      constexpr int kMoment = 8;
      states = kMoment;
    } else {
      board_.h8_328_instruction(cpu_.pc(), entered_);
      entered_ = false;
      states = cpu_.step();
    }
    board_.h8_328_elapsed(states);
    run_timers(states);
    run_converter(states);
    run_serial(states);
  }

  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  // What the port's pins are driven to; those that are inputs are high.
  [[nodiscard]] std::uint8_t driven(unsigned port) const {
    return static_cast<std::uint8_t>(data_[port - 1] | ~direction_[port - 1]);
  }
  // Without doing anything.
  [[nodiscard]] bool has(std::uint16_t address) const {
    return address >= kRamStart && (address < kRamEnd || address >= kRegisters);
  }
  [[nodiscard]] bool has_rom(std::uint16_t address) const { return !rom_outside_ && address < kRomSize; }
  [[nodiscard]] std::uint8_t look(std::uint16_t address) const {
    if (has_rom(address)) {
      return rom_[address];
    }
    return address >= kRamStart && address < kRamEnd ? ram_[address - kRamStart] : std::uint8_t{0xFF};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("h8_328", 1, [&] {
      cpu_.sync_state(archive);
      archive.sync("rom_outside", rom_outside_);
      archive.sync("entered", entered_);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("direction", std::span(direction_));
      archive.sync_array("data", std::span(data_));
      archive.sync_array("kept", std::span(kept_));
      archive.sync("divider", divider_);
      archive.sync("free_enable", free_enable_);
      archive.sync("free_status", free_status_);
      archive.sync("free_seen", free_seen_);
      archive.sync("free_control", free_control_);
      archive.sync("free_output", free_output_);
      archive.sync("free_count", free_count_);
      archive.sync_array("free_compare", std::span(free_compare_));
      archive.sync("free_high", free_high_);
      for (ByteTimer& timer : timers_) {
        archive.section("timer", 1, [&] {
          archive.sync("control", timer.control);
          archive.sync("status", timer.status);
          archive.sync("seen", timer.seen);
          archive.sync("first", timer.first);
          archive.sync("second", timer.second);
          archive.sync("count", timer.count);
          archive.sync("level", timer.level);
        });
      }
      archive.sync("converter_control", converter_control_);
      archive.sync("converter_seen", converter_seen_);
      archive.sync("converter_channel", converter_channel_);
      archive.sync("converter_left", converter_left_);
      archive.sync_array("converted", std::span(converted_));
      archive.sync("serial_mode", serial_mode_);
      archive.sync("serial_rate", serial_rate_);
      archive.sync("serial_control", serial_control_);
      archive.sync("serial_status", serial_status_);
      archive.sync("serial_seen", serial_seen_);
      archive.sync("serial_data", serial_data_);
      archive.sync("serial_left", serial_left_);
    });
  }

  // ---- the processor's side (H8300) ----
  std::uint8_t h8_read(std::uint16_t address) {
    if (has_rom(address) || (address >= kRamStart && address < kRamEnd)) {
      return look(address);
    }
    return address >= kRegisters ? read_register(address & 0xFFU) : board_.h8_328_read(address);
  }
  void h8_write(std::uint16_t address, std::uint8_t value) {
    if (address >= kRamStart && address < kRamEnd) {
      ram_[address - kRamStart] = value;
    } else if (address >= kRegisters) {
      write_register(address & 0xFFU, value);
    } else if (!has_rom(address)) {
      board_.h8_328_write(address, value);
    }
  }
  std::uint16_t h8_read_word(std::uint16_t address) {
    const std::uint8_t high = h8_read(address);
    return static_cast<std::uint16_t>(high << 8 | h8_read(static_cast<std::uint16_t>(address + 1)));
  }
  void h8_write_word(std::uint16_t address, std::uint16_t value) {
    h8_write(address, static_cast<std::uint8_t>(value >> 8));
    h8_write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value & 0xFF));
  }
  // The ROM and the RAM have 16 bits and take two states; the registers and all outside take three for a byte.
  [[nodiscard]] int h8_states(std::uint16_t address, bool word) const {
    if (has_rom(address) || (address >= kRamStart && address < kRamEnd)) {
      return 2;
    }
    return word ? 6 : 3;
  }

private:
  static constexpr std::uint16_t kRamStart = 0xFB80, kRamEnd = 0xFF80, kRegisters = 0xFF90;
  static constexpr std::size_t kPorts = 7;

  struct ByteTimer {
    std::uint8_t control = 0;
    std::uint8_t status = 0;
    std::uint8_t seen = 0;
    std::uint8_t first = 0xFF;
    std::uint8_t second = 0xFF;
    std::uint8_t count = 0;
    bool level = false;
  };

  void reset_registers() {
    entered_ = false;
    direction_.fill(0);
    data_.fill(0);
    kept_.fill(0);
    divider_ = 0;
    free_enable_ = 0;
    free_status_ = 0;
    free_seen_ = 0;
    free_control_ = 0;
    free_output_ = 0;
    free_count_ = 0;
    free_compare_.fill(0xFFFF);
    free_high_ = 0;
    for (unsigned index = 0; index < timers_.size(); ++index) {
      timers_[index] = {};
      board_.h8_328_output(index, false, 0);
    }
    converter_control_ = 0;
    converter_seen_ = 0;
    converter_channel_ = 0;
    converter_left_ = 0;
    converted_.fill(0);
    serial_mode_ = 0;
    serial_rate_ = 0xFF;
    serial_control_ = 0;
    serial_status_ = kEmpty | kSent;
    serial_seen_ = 0;
    serial_data_ = 0xFF;
    serial_left_ = 0;
  }

  // The vector of the most urgent interrupt; 0 is none.
  [[nodiscard]] unsigned request() const {
    constexpr unsigned kFree = 16, kFirstTimer = 19, kTimerVectors = 3, kErrors = 27, kReceived = 28, kTransmit = 29,
                       kConverted = 35;
    const unsigned free = free_status_ & free_enable_;
    for (unsigned index = 0; index < 3; ++index) { // the comparisons and the overflow; no pin captures anything
      if ((free & (8U >> index)) != 0) {
        return kFree + index;
      }
    }
    for (unsigned index = 0; index < timers_.size(); ++index) {
      const ByteTimer& timer = timers_[index];
      constexpr std::array<std::uint8_t, 3> kOrder = {0x40, 0x80, 0x20}; // A, B, overflow
      for (unsigned kind = 0; kind < kOrder.size(); ++kind) {
        if ((timer.status & timer.control & kOrder[kind]) != 0) {
          return kFirstTimer + index * kTimerVectors + kind;
        }
      }
    }
    if ((serial_control_ & 0x40) != 0 && (serial_status_ & (kErrorFlags | kFull)) != 0) {
      return (serial_status_ & kErrorFlags) != 0 ? kErrors : kReceived;
    }
    if ((serial_control_ & 0x80) != 0 && (serial_status_ & kEmpty) != 0) {
      return kTransmit;
    }
    return (converter_control_ & 0xC0) == 0xC0 ? kConverted : 0;
  }

  // ---- registers, by their low byte ----
  enum Register : unsigned {
    kFreeEnable = 0x90,
    kFreeStatus,
    kFreeHigh,
    kFreeLow,
    kCompareHigh,
    kCompareLow,
    kFreeControl,
    kFreeOutput,
    kCapture = 0x98, // to 9Fh
    kSerialTimer = 0xC3,
    kSystem = 0xC4,
    kMode = 0xC5,
    kTimer0 = 0xC8,
    kTimer1 = 0xD0,
    kSerialMode = 0xD8,
    kSerialRate,
    kSerialControl,
    kSerialSend,
    kSerialStatus,
    kSerialReceived,
    kConverted0 = 0xE0,
    kConverterControl = 0xE8
  };

  // A flag goes only when a 0 is written after it was read as 1.
  static std::uint8_t cleared(std::uint8_t flags, std::uint8_t& seen, std::uint8_t value, unsigned which) {
    const auto result = static_cast<std::uint8_t>(flags & ~(seen & ~value & which));
    seen = static_cast<std::uint8_t>(seen & result);
    return result;
  }

  // Where a port's registers are; 0 is none.
  static constexpr std::array<std::uint8_t, kPorts> kDirections = {0xB0, 0xB1, 0xB4, 0xB5, 0xB8, 0xB9, 0};
  static constexpr std::array<std::uint8_t, kPorts> kData = {0xB2, 0xB3, 0xB6, 0xB7, 0xBA, 0xBB, 0xBE};

  std::uint8_t read_register(unsigned index) {
    for (unsigned port = 0; port < kPorts; ++port) {
      if (index == kData[port]) {
        const unsigned outputs = direction_[port];
        return static_cast<std::uint8_t>((data_[port] & outputs) | (board_.h8_328_pins(port + 1) & ~outputs));
      }
    }
    for (unsigned number = 0; number < timers_.size(); ++number) {
      const unsigned place = index - (number == 0 ? kTimer0 : kTimer1);
      if (place < 5) {
        return read_timer(timers_[number], place);
      }
    }
    if (index >= kConverted0 && index < kConverterControl) {
      return converted_[index >> 1 & 3];
    }
    switch (index) {
    case kFreeEnable:
      return static_cast<std::uint8_t>(free_enable_ | 1);
    case kFreeStatus:
      free_seen_ = free_status_;
      return free_status_;
    case kFreeHigh: // the low byte is held until it is read
      free_high_ = static_cast<std::uint8_t>(free_count_ & 0xFF);
      return static_cast<std::uint8_t>(free_count_ >> 8);
    case kFreeLow:
      return free_high_;
    case kCompareHigh:
      return static_cast<std::uint8_t>(free_compare_[chosen()] >> 8);
    case kCompareLow:
      return static_cast<std::uint8_t>(free_compare_[chosen()] & 0xFF);
    case kFreeControl:
      return free_control_;
    case kFreeOutput:
      return static_cast<std::uint8_t>(free_output_ | 0xE0);
    case kMode:
      return static_cast<std::uint8_t>(0xE4 | (rom_outside_ ? 1 : 2));
    case kSerialMode:
      return static_cast<std::uint8_t>(serial_mode_ | 0x04);
    case kSerialRate:
      return serial_rate_;
    case kSerialControl:
      return serial_control_;
    case kSerialSend:
      return serial_data_;
    case kSerialStatus:
      serial_seen_ = serial_status_;
      return static_cast<std::uint8_t>(serial_status_ | 0x03);
    case kSerialReceived: // nothing ever comes
      return 0;
    case kConverterControl:
      converter_seen_ = converter_control_;
      return converter_control_;
    default:
      return index >= kCapture && index < kCapture + 8 ? std::uint8_t{0} : kept_[index - 0x90];
    }
  }

  void write_register(unsigned index, std::uint8_t value) {
    for (unsigned port = 0; port < kPorts; ++port) {
      if (index == kDirections[port] || (index == kData[port] && kDirections[port] != 0)) {
        (index == kData[port] ? data_ : direction_)[port] = value;
        return;
      }
    }
    for (unsigned number = 0; number < timers_.size(); ++number) {
      const unsigned place = index - (number == 0 ? kTimer0 : kTimer1);
      if (place < 5) {
        write_timer(number, place, value);
        return;
      }
    }
    switch (index) {
    case kFreeEnable:
      free_enable_ = static_cast<std::uint8_t>(value & 0xFE);
      break;
    case kFreeStatus:
      free_status_ = static_cast<std::uint8_t>((cleared(free_status_, free_seen_, value, 0xFE) & 0xFE) | (value & 1));
      break;
    case kFreeHigh:
    case kCompareHigh: // both bytes arrive together
      free_high_ = value;
      break;
    case kFreeLow:
      free_count_ = static_cast<std::uint16_t>(free_high_ << 8 | value);
      break;
    case kCompareLow:
      free_compare_[chosen()] = static_cast<std::uint16_t>(free_high_ << 8 | value);
      break;
    case kFreeControl:
      free_control_ = value;
      break;
    case kFreeOutput:
      free_output_ = static_cast<std::uint8_t>(value & 0x1F);
      break;
    case kSerialMode:
      serial_mode_ = value;
      break;
    case kSerialRate:
      serial_rate_ = value;
      break;
    case kSerialControl:
      serial_control_ = value;
      if ((value & kSends) == 0) {
        serial_left_ = 0;
        serial_status_ |= kEmpty | kSent;
      }
      break;
    case kSerialSend:
      serial_data_ = value;
      break;
    case kSerialStatus:
      serial_status_ = cleared(serial_status_, serial_seen_, value, kEmpty | kFull | kErrorFlags);
      if ((serial_status_ & kEmpty) == 0) {
        serial_status_ = static_cast<std::uint8_t>(serial_status_ & ~kSent);
      }
      break;
    case kConverterControl:
      write_converter(value);
      break;
    case kMode:
      break;
    default:
      kept_[index - 0x90] = value;
      break;
    }
  }

  // ---- the timers. All count from one divider. ----
  [[nodiscard]] std::size_t chosen() const { return free_output_ >> 4 & 1U; }

  void run_timers(int states) {
    const std::uint32_t before = divider_;
    divider_ += static_cast<std::uint32_t>(states);
    if ((free_control_ & 3) != 3) { // 3 is a pin's clock
      const unsigned shift = (free_control_ & 3U) * 2 + 1;
      for (std::uint32_t tick = before >> shift; tick != divider_ >> shift; ++tick) {
        count_free();
      }
    }
    for (unsigned number = 0; number < timers_.size(); ++number) {
      const unsigned shift = timer_shift(number);
      if (shift == 0) {
        continue;
      }
      for (std::uint32_t tick = before >> shift; tick != divider_ >> shift; ++tick) {
        count_timer(number, static_cast<int>(divider_ - ((tick + 1) << shift)));
      }
    }
    divider_ &= kDividerMask;
  }
  static constexpr std::uint32_t kDividerMask = 0x7FF;

  // What compares equal shows, and clears, at the next count.
  void count_free() {
    const std::uint16_t old = free_count_++;
    if (old == free_compare_[0]) {
      free_status_ |= 0x08;
      if ((free_status_ & 1) != 0) {
        free_count_ = 0;
      }
    }
    if (old == free_compare_[1]) {
      free_status_ |= 0x04;
    }
    if (old == 0xFFFF) {
      free_status_ |= 0x02;
    }
  }

  // The divider's power of two; 0 stands still. Two bits of STCR choose the second set.
  [[nodiscard]] unsigned timer_shift(unsigned number) const {
    constexpr std::array<std::array<std::uint8_t, 4>, 3> kShifts = {{{0, 3, 6, 10}, {0, 1, 5, 8}, {0, 1, 7, 11}}};
    const unsigned clock = timers_[number].control & 7U;
    const bool second = (kept_[kSerialTimer - 0x90] >> number & 1) != 0;
    return clock < 4 ? kShifts[second ? number + 1 : 0][clock] : 0U;
  }
  void count_timer(unsigned number, int ago) {
    ByteTimer& timer = timers_[number];
    const std::uint8_t old = timer.count++;
    const bool first = old == timer.first, second = old == timer.second;
    const unsigned clearing = timer.control >> 3 & 3U;
    if (first || second) {
      timer.status |= static_cast<std::uint8_t>((first ? 0x40 : 0) | (second ? 0x80 : 0));
      if ((first && clearing == 1) || (second && clearing == 2)) {
        timer.count = 0;
      }
      if (second) {
        put_level(number, timer.status >> 2 & 3U, ago);
      }
      if (first) {
        put_level(number, timer.status & 3U, ago);
      }
    }
    if (old == 0xFF) {
      timer.status |= 0x20;
    }
  }
  void put_level(unsigned number, unsigned action, int ago) {
    ByteTimer& timer = timers_[number];
    if (action != 0) {
      timer.level = action == 3 ? !timer.level : action == 2;
      board_.h8_328_output(number, timer.level, ago);
    }
  }
  static std::uint8_t read_timer(ByteTimer& timer, unsigned place) {
    switch (place) {
    case 0:
      return timer.control;
    case 1:
      timer.seen = timer.status;
      return static_cast<std::uint8_t>(timer.status | 0x10);
    case 2:
      return timer.first;
    case 3:
      return timer.second;
    default:
      return timer.count;
    }
  }
  void write_timer(unsigned number, unsigned place, std::uint8_t value) {
    ByteTimer& timer = timers_[number];
    switch (place) {
    case 0:
      timer.control = value;
      break;
    case 1:
      timer.status =
          static_cast<std::uint8_t>((cleared(timer.status, timer.seen, value, 0xE0) & 0xE0) | (value & 0x0F));
      if ((value & 0x0F) == 0 && timer.level) { // the pin is the port's again
        timer.level = false;
        board_.h8_328_output(number, false, 0);
      }
      break;
    case 2:
      timer.first = value;
      break;
    case 3:
      timer.second = value;
      break;
    default:
      timer.count = value;
      break;
    }
  }

  // ---- the converter ----
  void write_converter(std::uint8_t value) {
    const bool was_on = (converter_control_ & 0x20) != 0;
    const std::uint8_t flag = cleared(converter_control_, converter_seen_, value, 0x80);
    converter_control_ = static_cast<std::uint8_t>((flag & 0x80) | (value & 0x7F));
    if ((value & 0x20) == 0) {
      converter_left_ = 0;
    } else if (!was_on) {
      converter_channel_ = static_cast<std::uint8_t>((value & 0x10) != 0 ? value & 4 : value & 7);
      converter_left_ = conversion();
    }
  }
  [[nodiscard]] int conversion() const { return (converter_control_ & 0x08) != 0 ? 122 : 242; }
  void run_converter(int states) {
    if (converter_left_ == 0) {
      return;
    }
    converter_left_ -= states;
    while (converter_left_ <= 0) {
      converted_[converter_channel_ & 3] = board_.h8_328_analog(converter_channel_);
      const bool scanning = (converter_control_ & 0x10) != 0;
      const bool last = converter_channel_ == (converter_control_ & 7);
      if (!scanning || last) {
        converter_control_ |= 0x80;
      }
      if (!scanning) {
        converter_control_ = static_cast<std::uint8_t>(converter_control_ & ~0x20);
        converter_left_ = 0;
        return;
      }
      converter_channel_ = static_cast<std::uint8_t>(last ? converter_control_ & 4 : converter_channel_ + 1);
      converter_left_ += conversion();
    }
  }

  // ---- the serial port, which sends in its time to nobody ----
  enum SerialFlag : std::uint8_t { kEmpty = 0x80, kFull = 0x40, kErrorFlags = 0x38, kSent = 0x04 };
  static constexpr std::uint8_t kSends = 0x20;

  void run_serial(int states) {
    if ((serial_control_ & kSends) == 0) {
      return;
    }
    if (serial_left_ > 0) {
      serial_left_ -= states;
      if (serial_left_ > 0) {
        return;
      }
      serial_left_ = 0;
      if ((serial_status_ & kEmpty) != 0) {
        serial_status_ |= kSent;
      }
    }
    if ((serial_status_ & kEmpty) == 0) {
      const int bits = 10 + ((serial_mode_ & 0x20) != 0 ? 1 : 0) + ((serial_mode_ & 0x08) != 0 ? 1 : 0) -
                       ((serial_mode_ & 0x40) != 0 ? 1 : 0);
      serial_left_ = bits * 32 * (serial_rate_ + 1) << (2 * (serial_mode_ & 3));
      serial_status_ |= kEmpty;
    }
  }

  Board& board_;
  std::span<const std::uint8_t, kRomSize> rom_;
  Cpu cpu_{*this};
  bool rom_outside_ = false;
  bool entered_ = false;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPorts> direction_{};
  std::array<std::uint8_t, kPorts> data_{};
  std::array<std::uint8_t, 0x70> kept_{}; // the registers from FF90h on that only keep what is written

  std::uint32_t divider_ = 0;
  std::uint8_t free_enable_ = 0;
  std::uint8_t free_status_ = 0;
  std::uint8_t free_seen_ = 0;
  std::uint8_t free_control_ = 0;
  std::uint8_t free_output_ = 0;
  std::uint16_t free_count_ = 0;
  std::array<std::uint16_t, 2> free_compare_{};
  std::uint8_t free_high_ = 0;
  std::array<ByteTimer, 2> timers_{};

  std::uint8_t converter_control_ = 0;
  std::uint8_t converter_seen_ = 0;
  std::uint8_t converter_channel_ = 0;
  std::int32_t converter_left_ = 0;
  std::array<std::uint8_t, 4> converted_{};

  std::uint8_t serial_mode_ = 0;
  std::uint8_t serial_rate_ = 0xFF;
  std::uint8_t serial_control_ = 0;
  std::uint8_t serial_status_ = kEmpty | kSent;
  std::uint8_t serial_seen_ = 0;
  std::uint8_t serial_data_ = 0xFF;
  std::int32_t serial_left_ = 0;
};

} // namespace vitrine::devices
