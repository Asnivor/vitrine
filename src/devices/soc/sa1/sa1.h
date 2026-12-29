// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/sa1/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/w65816/w65816.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Nintendo's SA-1 (RF5A123): a second 65C816 in the cartridge at three times the console's speed, with 2K of RAM of its
// own, a way for both processors to the ROM and the battery's RAM, interrupts in both directions, a timer, copies that
// turn a bitmap into characters, products and quotients, and a reader of bits.
//
// Time is in the console's clocks, two for each of the chip's cycles. When both processors want the same memory the
// chip waits, so it has to know where the console is.
class Sa1 {
public:
  // The memories have to stay where they are.
  Sa1(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, bool pal);

  void reset();
  // `console` is the address of the console's access in this time.
  void run(int clocks, std::uint32_t console);

  // The console's side. An address that nothing answers gives `open`.
  [[nodiscard]] std::uint8_t console_read(std::uint32_t address, std::uint8_t open);
  void console_write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  // The interrupt line to the console.
  [[nodiscard]] bool interrupts() const { return to_console_; }

  [[nodiscard]] std::span<std::uint8_t> own_ram() { return own_; }
  [[nodiscard]] W65816<Sa1>& core() { return cpu_; }

  void sync_state(emu::StateArchive& archive);

  // ---- for the 65C816 ----
  std::uint8_t read(std::uint32_t address, W65816Read kind);
  void write(std::uint32_t address, std::uint8_t value);
  void internal(std::uint32_t address);

private:
  static constexpr std::size_t kOwnRam = 0x800;

  // One of the four megabytes that the ROM's upper half is made of.
  struct Block {
    std::uint8_t number = 0;
    bool everywhere = false; // in the lower banks as well
  };
  // An interrupt: it has happened, and it is wanted.
  struct Cause {
    bool flag = false;
    bool enabled = false;

    [[nodiscard]] bool active() const { return enabled && flag; }
    void clear(bool on) { flag = flag && !on; }
    void sync_state(emu::StateArchive& archive);
  };
  enum class Memory : std::uint8_t { None, Registers, Rom, Ram, Dots, Own };

  // ---- time ----
  void step();
  void wait_for(Memory memory);
  [[nodiscard]] bool console_has(Memory memory) const;
  void step_timer();
  void set_line() { cpu_.set_irq(from_console_.active() || timer_.active() || copied_.active()); }
  void pulse_nmi();

  // ---- the memories ----
  [[nodiscard]] static Memory find(std::uint32_t address);
  [[nodiscard]] static std::uint32_t rom_place(std::uint32_t address);
  [[nodiscard]] std::uint8_t read_rom(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t read_ram(std::uint32_t place) const {
    return ram_.empty() ? 0xFF : ram_[place & ram_mask_];
  }
  void write_ram(std::uint32_t place, std::uint8_t value);
  [[nodiscard]] bool is_protected(std::uint32_t place) const;
  [[nodiscard]] std::uint8_t read_dot(std::uint32_t place) const;
  void write_dot(std::uint32_t place, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_window(std::uint32_t address) const;
  void write_window(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint32_t console_ram_place(std::uint32_t address) const;

  // ---- the registers ----
  [[nodiscard]] std::uint8_t read_own_register(unsigned number);
  void write_own_register(unsigned number, std::uint8_t value);
  void write_console_register(unsigned number, std::uint8_t value);
  void write_shared_register(unsigned number, std::uint8_t value);
  void control(std::uint8_t value);
  void calculate();
  [[nodiscard]] std::uint32_t bits() const;
  void next_bits();
  void set_console_line() { to_console_ = from_chip_.active() || converted_.active(); }

  // ---- copies ----
  void copy();
  void begin_conversion();
  [[nodiscard]] std::uint8_t read_converted(std::uint32_t place);
  void convert_row();

  std::span<const std::uint8_t> rom_;
  std::span<std::uint8_t> ram_;
  std::uint32_t ram_mask_;
  std::int32_t lines_in_picture_;
  W65816<Sa1> cpu_;

  int left_ = 0;
  std::uint32_t console_ = 0; // where the console is
  std::uint8_t open_ = 0;
  std::array<std::uint8_t, kOwnRam> own_{};
  std::uint32_t next_opcode_ = 0; // if the program goes straight on
  std::uint8_t last_opcode_ = 0;

  // ---- the two processors' control ----
  bool held_ = true; // in reset
  bool sleeps_ = false;
  std::uint8_t to_chip_message_ = 0;
  std::uint8_t to_console_message_ = 0;
  std::uint16_t reset_vector_ = 0;
  std::uint16_t nmi_vector_ = 0;
  std::uint16_t irq_vector_ = 0;
  std::uint16_t console_nmi_vector_ = 0;
  std::uint16_t console_irq_vector_ = 0;
  bool own_nmi_vector_ = false; // the console gets the chip's instead of the ROM's
  bool own_irq_vector_ = false;
  Cause from_chip_; // for the console
  Cause converted_;
  Cause from_console_; // for the chip
  Cause timer_;
  Cause copied_;
  Cause nmi_cause_;
  bool to_console_ = false;

  // ---- the timer ----
  bool straight_ = false; // it counts without lines
  bool by_line_ = false;
  bool by_dot_ = false;
  std::uint16_t dot_wanted_ = 0;
  std::uint16_t line_wanted_ = 0;
  std::int32_t clock_ = 0;
  std::int32_t line_ = 0;
  std::uint16_t dot_held_ = 0;
  std::uint16_t line_held_ = 0;

  // ---- the memories' places ----
  std::array<Block, 4> blocks_{};
  std::uint8_t console_window_ = 0;
  std::uint8_t window_ = 0;
  bool window_dots_ = false;
  bool console_writes_ = false;
  bool chip_writes_ = false;
  std::uint8_t guarded_ = 15;
  std::uint8_t console_own_writes_ = 0;
  std::uint8_t chip_own_writes_ = 0;
  bool two_bits_ = false;

  // ---- copies ----
  bool copies_ = false;
  bool converts_ = false;
  bool converts_ram_ = false; // while the console copies, and not from the dots' registers
  bool to_ram_ = false;
  std::uint8_t from_ = 0;
  std::uint8_t width_ = 0; // of the bitmap, in characters: a power of two
  std::uint8_t depth_ = 0; // 0 for eight bits, 1 for four, 2 for two
  std::uint32_t source_ = 0;
  std::uint32_t target_ = 0;
  std::uint16_t count_ = 0;
  bool converting_ = false;
  std::uint8_t row_ = 0;
  std::array<std::uint8_t, 16> dots_{};

  // ---- sums ----
  bool adds_up_ = false;
  bool divides_ = false;
  std::uint16_t factor_ = 0;
  std::uint16_t second_ = 0;
  std::uint64_t result_ = 0; // 40 bits
  bool overflow_ = false;

  // ---- bits ----
  bool goes_on_ = false; // with each reading
  std::uint8_t length_ = 16;
  std::uint32_t bits_at_ = 0;
  std::uint8_t bit_ = 0;
};

} // namespace vitrine::devices
