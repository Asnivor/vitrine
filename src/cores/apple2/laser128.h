// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2e.cpp and src/devices/bus/a2bus/laser128.cpp (BSD-3-Clause,
// copyright-holders R. Belmont and others)

#pragma once

#include "cores/apple2/keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/rtc/msm6242/msm6242.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::apple2 {

// The keyboard's matrix: ten columns that the processor chooses among, and nine rows it reads. The first row comes in
// on port 2, the others on port 1. (The keys are named as in kKeys, without "Key".)
inline constexpr std::size_t kLaserColumns = 10;
inline constexpr std::array<std::array<const char*, kLaserColumns>, 9> kLaserMatrix = {{
    {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10"},
    {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
    {nullptr, nullptr, nullptr, "Break", "Pause", "Pad /", "Pad *", "Delete", "Equals", "Minus"},
    {"Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O"},
    {nullptr, nullptr, "Pad -", "Pad 9", "Pad 8", "Pad 7", "Backslash", "Right Bracket", "Left Bracket", "P"},
    {"A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon"},
    {"Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash"},
    {nullptr, "Pad 1", "Pad 2", "Pad 3", "Pad +", "Pad 6", "Pad 5", "Pad 4", "Return", "Quote"},
    {"Esc", "Backquote", "Space", "Pad .", "Pad 0", "Up", "Down", "Right", "Left", nullptr},
}};

// The later Laser 128's keyboard: an Intel 8048 at 3.58 MHz with VTech's ROM, which scans the keys, keeps the caps
// lock, repeats, and hands each character to the machine's keyboard latch.
class LaserKeyboard {
public:
  static constexpr std::size_t kRomSize = 1024;

  LaserKeyboard(std::vector<std::uint8_t> rom, bool dvorak)
      : rom_(std::move(rom)), dvorak_(dvorak), cpu_(Wiring{this}, rom_) {
    cpu_.reset();
  }

  [[nodiscard]] bool fitted() const { return !rom_.empty(); }
  void reset() {
    cpu_.reset();
    pending_ = false;
  }
  void set_key(std::size_t row, std::size_t column, bool down) {
    const auto bit = static_cast<std::uint16_t>(1u << column);
    rows_[row] = static_cast<std::uint16_t>(down ? rows_[row] | bit : rows_[row] & ~bit);
  }
  void set_modifiers(bool shift, bool control, bool caps_lock) {
    shift_ = shift;
    control_ = control;
    caps_lock_ = caps_lock;
  }
  // `clocks` of the machine's 14.318 MHz crystal passed. True when a character came, which code() then is.
  bool tick(unsigned clocks) {
    owed_ += static_cast<std::int32_t>(clocks);
    while (owed_ >= 0) {
      owed_ -= cpu_.step() * kClocksPerCycle;
    }
    return std::exchange(pending_, false);
  }
  [[nodiscard]] std::uint8_t code() const { return code_; }
  [[nodiscard]] bool any_key() const { return (port2_ & 0x20) != 0; }
  [[nodiscard]] bool caps_lock_lit() const { return (port2_ & 0x80) == 0; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("LaserKeyboard", 1, [&] {
      cpu_.sync_state(ar);
      ar.sync_array("Rows", std::span(rows_));
      ar.sync("Shift", shift_);
      ar.sync("Control", control_);
      ar.sync("CapsLock", caps_lock_);
      ar.sync("Port2", port2_);
      ar.sync("Code", code_);
      ar.sync("Pending", pending_);
      ar.sync("Owed", owed_);
    });
  }

private:
  static constexpr int kClocksPerCycle = 60; // fifteen of 3.58 MHz

  struct Wiring {
    LaserKeyboard* keyboard;
    std::uint8_t port_in(int port) { return keyboard->port_in(port); }
    void port_out(int port, std::uint8_t value) {
      if (port == 2) {
        keyboard->port2_ = value;
      }
    }
    std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t value) {
      keyboard->code_ = value & 0x7F;
      keyboard->pending_ = true;
    }
    bool t0() { return !keyboard->dvorak_; }
    bool t1() { return !keyboard->caps_lock_; }
    bool irq() { return keyboard->control_; }
  };

  [[nodiscard]] bool down(std::size_t row, std::size_t column) const { return (rows_[row] >> column & 1) != 0; }
  [[nodiscard]] std::uint8_t port_in(int port) const {
    constexpr std::uint8_t kFirstRow = 0x10; // of port 2
    constexpr std::uint8_t kShift = 0x40;
    const std::size_t column = port2_ & 0x0F;
    const bool chosen = column < kLaserColumns;
    if (port == 2) {
      const int low = (shift_ ? kShift : 0) | (chosen && down(0, column) ? kFirstRow : 0);
      return static_cast<std::uint8_t>(~low);
    }
    std::uint8_t lines = 0xFF;
    for (std::size_t row = 1; chosen && row < kLaserMatrix.size(); ++row) {
      if (down(row, column)) {
        lines = static_cast<std::uint8_t>(lines & ~(1u << (row - 1)));
      }
    }
    return lines;
  }

  std::vector<std::uint8_t> rom_;
  bool dvorak_;
  std::array<std::uint16_t, kLaserMatrix.size()> rows_{};
  bool shift_ = false, control_ = false, caps_lock_ = false;
  std::uint8_t port2_ = 0xFF, code_ = 0;
  bool pending_ = false;
  std::int32_t owed_ = 0;
  devices::Mcs48<Wiring> cpu_;
};

// The rest of what the Laser 128 has and the IIc hasn't: its ports' firmware in slots like a IIe's, the EX's faster
// processor clock and the EX/2's clock chip.
class LaserBoard {
public:
  enum class Kind { First, Later, Ex, Ex2 };

  // `rom` is the whole 32K: the system's 16K, then the slots'.
  LaserBoard(Kind kind, std::span<const std::uint8_t> rom, bool parallel)
      : kind_(kind), parallel_(parallel), rom_(rom), clock_(kClockHz) {
    clock_.set_time(89, 1, 11, 10, 17, 0, 3);
  }

  [[nodiscard]] bool parallel() const { return parallel_; }
  void reset() {
    slot_ = 0;
    speed_ = 0;
    drive_on_ = false;
    slow_until_ = 0;
    clock_data_ = false;
  }

  // ---- the slots' firmware, C100-CFFF ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address, std::uint8_t floating) const {
    constexpr std::size_t kSlots = 0x4000;
    const std::size_t offset = address & 0x7FF;
    if (address < 0xC800) {
      const unsigned slot = address >> 8 & 7;
      if (slot == 1 && !parallel_) {
        return rom_[0x5100 + (address & 0xFF)];
      }
      return has_firmware(slot) ? rom_[kSlots + (address & 0x7FF)] : floating;
    }
    switch (slot_) {
    case 1:
      return rom_[0x4800 + offset];
    case 2:
      return rom_[0x5800 + offset];
    case 5:
      return rom_[0x5000 + offset];
    case 6:
      return rom_[(kind_ == Kind::First ? 0x6800 : 0x7800) + offset];
    case 7:
      return offset < 0x400 ? drive_ram_[drive_ram_bank() + offset]
                            : rom_[0x6000 + (drive_bank_ >> 4 & 7) * 0x400 + (offset & 0x3FF)];
    default:
      return floating;
    }
  }
  // An access there: the first to a slot's page gives it C800-CFFF, until one to CFFF.
  void touch(std::uint16_t address, std::uint64_t clock) {
    if (address < 0xC800) {
      const unsigned slot = address >> 8 & 7;
      if (slot_ == 0 && has_firmware(slot) && slot != 3 && slot != 4) {
        slot_ = static_cast<std::uint8_t>(slot);
      }
      slow_down(slot, clock);
    } else {
      slow_down(slot_, clock);
      if (address == 0xCFFF) {
        release();
      }
    }
  }
  void release() { slot_ = 0; }
  void write(std::uint16_t address, std::uint8_t value) {
    const std::size_t offset = address & 0x7FF;
    if (address < 0xC800 || slot_ != 7) {
      return;
    }
    if (offset < 0x400) {
      drive_ram_[drive_ram_bank() + offset] = value;
    } else if (offset == 0x7F8) {
      drive_bank_ = value;
    }
  }
  // The EX/2's ROM 6.1 never writes CFF8: it chooses the bank through the drives' own port, C0ED, right after C0E8
  // (its routine at C7B5). With a drive on, a write there is data for the disk.
  void write_drive_port(std::uint8_t value) {
    if (kind_ == Kind::Ex2 && !drive_on_) {
      drive_bank_ = value;
    }
  }

  // ---- the speed ----
  void set_speed(std::uint8_t value) {
    if (kind_ >= Kind::Ex) {
      speed_ = value;
    }
  }
  void drive(bool on) { drive_on_ = on; }
  // The slow ports hold the processor at 1 MHz for a while after each access.
  void slow_down(unsigned slot, std::uint64_t clock) {
    constexpr unsigned kSlowSlots = 0x46; // 1, 2 and 6
    if (kind_ >= Kind::Ex && (kSlowSlots >> slot & 1) != 0) {
      slow_until_ = clock + kSlowClocks;
    }
  }
  // The crystal's clocks to each of the processor's, or 0 when it keeps the video's time.
  [[nodiscard]] unsigned clocks_per_cycle(std::uint64_t clock) const {
    if (speed_ < 0x80 || drive_on_ || clock < slow_until_) {
      return 0;
    }
    return speed_ >= 0xC0 ? 4 : 6; // 3.58 and 2.39 MHz
  }

  // ---- the EX/2's clock: at C078 a register's number, then its value; a read starts the pair again ----
  [[nodiscard]] bool has_clock() const { return kind_ == Kind::Ex2; }
  [[nodiscard]] std::uint8_t peek_clock() const { return clock_.read(clock_register_); }
  std::uint8_t read_clock() {
    clock_data_ = false;
    return peek_clock();
  }
  void write_clock(std::uint8_t value) {
    if (clock_data_) {
      clock_.write(clock_register_, value & 0x0F);
    } else {
      clock_register_ = value & 0x0F;
    }
    clock_data_ = true;
  }
  void advance_clock(std::uint64_t cycles) {
    if (has_clock()) {
      clock_.advance(cycles);
    }
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("LaserBoard", 1, [&] {
      ar.sync("Slot", slot_);
      ar.sync("Speed", speed_);
      ar.sync("DriveOn", drive_on_);
      ar.sync("SlowUntil", slow_until_);
      ar.sync_array("DriveRam", std::span(drive_ram_));
      ar.sync("DriveBank", drive_bank_);
      ar.sync("ClockRegister", clock_register_);
      ar.sync("ClockData", clock_data_);
      clock_.sync_state(ar, "Clock");
    });
  }

private:
  static constexpr std::uint32_t kClockHz = 1'020'484;
  static constexpr std::uint64_t kSlowClocks = 14'318'182ull * 52 / 1000; // 52 ms

  // Slot 5 is the memory expansion's, which the first hadn't. Slot 7 is a real slot, but on the EX/2, whose 3.5-inch
  // drives' firmware is there.
  [[nodiscard]] bool has_firmware(unsigned slot) const {
    return slot == 5 ? kind_ != Kind::First : slot == 7 ? kind_ == Kind::Ex2 : slot != 0;
  }
  [[nodiscard]] std::size_t drive_ram_bank() const { return (drive_bank_ & 0x08) != 0 ? 0x400 : 0; }

  Kind kind_;
  bool parallel_;
  std::span<const std::uint8_t> rom_;
  std::uint8_t slot_ = 0, speed_ = 0, drive_bank_ = 0;
  bool drive_on_ = false;
  std::uint64_t slow_until_ = 0;
  std::array<std::uint8_t, 0x800> drive_ram_{};
  std::uint8_t clock_register_ = 0;
  bool clock_data_ = false;
  devices::Msm6242 clock_;
};

} // namespace vitrine::cores::apple2
