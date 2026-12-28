// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2e.cpp and src/devices/bus/a2kbd/videnh2.cpp
// (BSD-3-Clause, copyright-holders R. Belmont and AJR)
// Derived from: MAME @ db241df3f0 src/devices/bus/a2kbd/ivelultrkb.cpp (BSD-3-Clause, copyright-holders AJR)

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/mc6821/mc6821.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::apple2 {

// What the machine tells its keyboard: the keys held, by line and bit of the matrix, and the ones wired apart.
struct KeyMatrix {
  static constexpr std::size_t kLines = 9;

  std::array<std::uint16_t, kLines> lines{};
  bool shift = false, control = false, caps = false, repeat = false;
  bool annunciator1 = false, annunciator3 = false;
  bool waiting = false;  // the machine hasn't taken the last code
  bool blanking = false; // the frame's

  void clear() { *this = {}; }
  void press(std::size_t line, std::size_t bit) { lines[line] = static_cast<std::uint16_t>(lines[line] | 1u << bit); }
};

// The TK3000's keyboard: a Z80 at half the 7 MHz clock. It scans the keys, repeats them, composes accents, plays back
// what was programmed on PROG, and chooses the character set with MODE.
class Tk3000Keyboard {
public:
  static constexpr std::size_t kRomSize = 0x2000;

  explicit Tk3000Keyboard(std::vector<std::uint8_t> rom) : rom_(in_order(rom)), cpu_(Link{this}) {
    rom_[0] = kFirstByte;
    reset();
  }

  void reset() {
    ram_.fill(0);
    outputs_ = 0;
    pending_ = false;
    position_ = 0;
    cpu_.Reset();
  }
  // One scanline, of `clocks` 14 MHz clocks. True when a character came.
  bool run_line(const KeyMatrix& keys, unsigned clocks) {
    keys_ = &keys;
    position_ = 0;
    owed_ += clocks;
    while (owed_ >= kClocksPerCycle) {
      cpu_.ExecuteOne();
      owed_ -= kClocksPerCycle;
      position_ += kClocksPerCycle;
    }
    keys_ = nullptr;
    return std::exchange(pending_, false);
  }
  [[nodiscard]] std::uint8_t code() const { return code_; }
  [[nodiscard]] bool any_key() const { return output(kAnyKey); }
  // The computer has taken the last character: the keyboard is interrupted, and may send another.
  void taken() { cpu_.FlagI = true; }
  [[nodiscard]] bool english() const { return output(kMode); }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Tk3000Keyboard", 1, [&] {
      cpu_.sync_state(ar);
      ar.sync_array("Ram", std::span(ram_));
      ar.sync("Outputs", outputs_);
      ar.sync("Code", code_);
      ar.sync("Pending", pending_);
      ar.sync("Owed", owed_);
    });
  }

private:
  static constexpr unsigned kClocksPerCycle = 4;
  static constexpr unsigned kHorizontalBlank = 25 * 14 + 2; // of the line's clocks
  static constexpr std::uint8_t kFirstByte = 0xF3;          // DI: the dump has it wrong, and the ROM's own sum shows it
  // the latch's outputs
  static constexpr unsigned kStrobe = 0, kAnyKey = 1, kMode = 3;

  struct Link {
    Tk3000Keyboard* keyboard = nullptr;
    std::uint8_t FetchMemory(std::uint16_t address) { return keyboard->read(address); }
    std::uint8_t ReadMemory(std::uint16_t address) { return keyboard->read(address); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) {
      if ((address & 0xFC00) == kRam) {
        keyboard->ram_[address - kRam] = value;
      }
    }
    std::uint8_t ReadHardware(std::uint16_t port) { return keyboard->read_port(port); }
    void WriteHardware(std::uint16_t port, std::uint8_t /*value*/) { keyboard->write_port(port); }
    std::uint8_t FetchDB() { return 0xFF; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() { keyboard->cpu_.FlagI = false; }
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  // The chip's address lines aren't wired in order: A7 is on its A9, A8 on A7, A9 on A8, and A10 and A11 change places.
  static std::vector<std::uint8_t> in_order(std::span<const std::uint8_t> chip) {
    std::vector<std::uint8_t> rom(chip.size());
    for (std::size_t a = 0; a < rom.size(); ++a) {
      const auto line = [a](unsigned from, unsigned to) { return (a >> from & 1) << to; };
      rom[a] = chip[(a & 0x107F) | line(7, 9) | line(8, 7) | line(9, 8) | line(10, 11) | line(11, 10)];
    }
    return rom;
  }

  static constexpr std::uint16_t kRam = 0x2000;
  static constexpr std::uint16_t kMatrixPort = 0x8000;

  [[nodiscard]] bool output(unsigned number) const { return (outputs_ >> number & 1) != 0; }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    if (address < kRomSize) {
      return rom_[address];
    }
    return (address & 0xFC00) == kRam ? ram_[address - kRam] : 0xFF;
  }
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) const {
    if ((port & kMatrixPort) != 0) {
      std::uint8_t lines = 0;
      for (std::size_t line = 0; line < 8; ++line) {
        lines = static_cast<std::uint8_t>(lines | ((keys_->lines[line] & port) != 0 ? 1u << line : 0));
      }
      return lines;
    }
    const bool blank = keys_->blanking || position_ < kHorizontalBlank;
    return static_cast<std::uint8_t>((blank ? 0x20 : 0) | (keys_->annunciator1 ? 0x08 : 0) | (keys_->caps ? 0 : 0x04) |
                                     (keys_->shift ? 0 : 0x02) | (keys_->control ? 0 : 0x01));
  }
  // The address carries it all: the character, and one of the latch's bits.
  void write_port(std::uint16_t port) {
    if ((port & kMatrixPort) == 0) {
      return;
    }
    code_ = port & 0x7F;
    const unsigned number = port >> 9 & 7;
    const bool level = (port & 0x100) != 0;
    if (number == kStrobe && level && !output(kStrobe)) {
      pending_ = true;
    }
    outputs_ = static_cast<std::uint8_t>(level ? outputs_ | 1u << number : outputs_ & ~(1u << number));
  }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x400> ram_{};
  const KeyMatrix* keys_ = nullptr;
  std::uint8_t outputs_ = 0, code_ = 0;
  bool pending_ = false;
  unsigned owed_ = 0, position_ = 0;
  devices::Z80<Link> cpu_;
};

// Unitron's "teclado inteligente": a 6504 at about 600 kHz, after Videx's Keyboard Enhancer.
class UnitronKeyboard {
public:
  static constexpr std::size_t kRomSize = 0x800;

  explicit UnitronKeyboard(std::vector<std::uint8_t> rom)
      : rom_(std::move(rom)), link_{this}, cpu_(link_, devices::M6502Variant::Nmos6502) {
    reset();
  }

  void reset() {
    ram_.fill(0);
    output_ = 0;
    pending_ = false;
    cpu_.power_on();
  }
  bool run_line(const KeyMatrix& keys, unsigned clocks) {
    keys_ = &keys;
    owed_ += clocks;
    while (owed_ >= kClocksPerCycle) {
      cpu_.tick();
      owed_ -= kClocksPerCycle;
    }
    keys_ = nullptr;
    return std::exchange(pending_, false);
  }
  [[nodiscard]] std::uint8_t code() const { return output_ & 0x7F; }
  [[nodiscard]] bool any_key() const { return false; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("UnitronKeyboard", 1, [&] {
      cpu_.sync_state(ar);
      ar.sync_array("Ram", std::span(ram_));
      ar.sync("Output", output_);
      ar.sync("Pending", pending_);
      ar.sync("Owed", owed_);
    });
  }

private:
  static constexpr unsigned kClocksPerCycle = 24; // a resistor and a capacitor set it: 597 kHz
  static constexpr std::size_t kScanLines = 9;

  struct Link {
    UnitronKeyboard* keyboard;
    std::uint8_t read(std::uint16_t address) { return keyboard->read(address & 0x1FFF); }
    void write(std::uint16_t address, std::uint8_t value) { keyboard->write(address & 0x1FFF, value); }
  };

  [[nodiscard]] std::uint8_t read(unsigned address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= 0x1800) {
      return rom_[address - 0x1800];
    }
    if (address < 0x800 || address >= 0xC00 || keys_ == nullptr) {
      return 0xFF;
    }
    unsigned held = 0;
    for (std::size_t line = 0; line < kScanLines; ++line) {
      if ((address >> line & 1) != 0) {
        held |= keys_->lines[line];
      }
    }
    if (address < 0xA00) {
      return static_cast<std::uint8_t>(~held);
    }
    // the last two keys of each line, those wired apart, and two lines from the computer
    return static_cast<std::uint8_t>((~held >> 8 & 0x03) | (keys_->control ? 0 : 0x04) | (keys_->shift ? 0 : 0x08) |
                                     (keys_->repeat ? 0 : 0x10) | 0x20 | (keys_->waiting ? 0x40 : 0) |
                                     (keys_->annunciator3 ? 0x80 : 0));
  }
  void write(unsigned address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address == 0xC00) {
      pending_ = pending_ || ((value & ~output_ & 0x80) != 0);
      output_ = value;
    }
  }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x400> ram_{};
  const KeyMatrix* keys_ = nullptr;
  std::uint8_t output_ = 0;
  bool pending_ = false;
  unsigned owed_ = 0;
  Link link_;
  devices::M6502<Link> cpu_;
};

// The Ivel Ultra's: a 6802 whose address lines scan the keys while it reads a 6821's port. CTRL is on the 6821 and
// SHIFT and TTY LOCK are keys of the matrix; CA2 chooses the machine's character set.
class IvelKeyboard {
public:
  static constexpr std::size_t kRomSize = 0x800;

  explicit IvelKeyboard(std::vector<std::uint8_t> rom) : rom_(std::move(rom)), link_{this}, cpu_(link_) { reset(); }

  void reset() {
    ram_.fill(0);
    pia_.reset();
    strobe_ = pia_.cb2();
    pending_ = false;
    owed_ = 0;
    cpu_.power_on();
  }
  bool run_line(const KeyMatrix& keys, unsigned clocks) {
    keys_ = &keys;
    owed_ += static_cast<int>(clocks);
    while (owed_ > 0) {
      owed_ -= cpu_.step() * kClocksPerCycle;
    }
    keys_ = nullptr;
    return std::exchange(pending_, false);
  }
  [[nodiscard]] std::uint8_t code() const { return code_; }
  [[nodiscard]] bool any_key() const { return false; }
  // The ASCII characters rather than the Yugoslav ones.
  [[nodiscard]] bool ascii() const { return pia_.ca2(); }

  void sync_state(emu::StateArchive& ar) {
    ar.section("IvelKeyboard", 1, [&] {
      cpu_.sync_state(ar);
      pia_.sync_state(ar);
      ar.sync_array("Ram", std::span(ram_));
      ar.sync("Code", code_);
      ar.sync("Strobe", strobe_);
      ar.sync("Pending", pending_);
      ar.sync("Owed", owed_);
    });
  }

private:
  static constexpr int kClocksPerCycle = 14; // MAME's guess of a 4 MHz crystal, which the chip divides by four
  static constexpr std::size_t kScanLines = 10, kTtyLock = 8, kShift = 9;

  struct Link {
    IvelKeyboard* keyboard;
    std::uint8_t read(std::uint16_t address) { return keyboard->read(address); }
    void write(std::uint16_t address, std::uint8_t value) { keyboard->write(address, value); }
    void instruction_start(std::uint16_t /*pc*/) {}
    void interrupt_taken(std::uint16_t /*vector*/) {}
  };

  std::uint8_t read(unsigned address) {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= 0x10000 - kRomSize) {
      return rom_[address & (kRomSize - 1)];
    }
    if (address < 0x4000 || address >= 0x8000) {
      return 0xFF;
    }
    if (keys_ != nullptr) {
      pia_.input_a = static_cast<std::uint8_t>(~held(~address));
      pia_.input_b = keys_->control ? 0x7F : 0xFF;
    }
    return pia_.read_access(address >> 12 & 3);
  }
  [[nodiscard]] unsigned held(unsigned lines) const {
    unsigned found = 0;
    for (std::size_t line = 0; line < kScanLines; ++line) {
      if ((lines >> line & 1) == 0) {
        continue;
      }
      found |= line == kShift     ? (keys_->shift ? 0x80u : 0u)
               : line == kTtyLock ? (keys_->caps ? 0x80u : 0u)
                                  : keys_->lines[line];
    }
    return found;
  }
  void write(unsigned address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= 0x4000 && address < 0x8000) {
      pia_.write(address >> 12 & 3, value);
      code_ = pia_.b_output() & 0x7F;
      pending_ = pending_ || (pia_.cb2() && !strobe_);
      strobe_ = pia_.cb2();
    }
  }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x80> ram_{};
  const KeyMatrix* keys_ = nullptr;
  devices::Mc6821 pia_;
  std::uint8_t code_ = 0;
  bool strobe_ = true, pending_ = false;
  int owed_ = 0;
  Link link_;
  devices::M6800<Link> cpu_;
};

} // namespace vitrine::cores::apple2
