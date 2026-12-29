// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/hg51b/*, ares/sfc/coprocessor/hitachidsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hitachi's HG51B S169, a signal processor of 24 bits: Capcom's Cx4 in Mega Man X2 and X3. Its program lies in the
// cartridge's ROM, from which it fetches pages of 256 instructions into a memory of two pages. A table of 1024 numbers
// is in the chip, with 3K of RAM. The console reaches the ROM through it.
class Hg51b {
public:
  static constexpr int kSpeed = 20'000'000;
  static constexpr std::size_t kTableSize = 3072;

  // The memories have to stay where they are.
  Hg51b(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram) : rom_(rom), ram_(ram) {}

  // The chip's own ROM; false if it has the wrong size.
  bool load(std::span<const std::uint8_t> table);
  void power_on();
  void run(int clocks);

  // The console's side. An address that nothing answers gives `open`.
  [[nodiscard]] std::uint8_t console_read(std::uint32_t address, std::uint8_t open) const;
  void console_write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  [[nodiscard]] bool interrupts() const { return line_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPage = 256;
  static constexpr std::size_t kOwnRam = 0xC00;

  enum class Memory : std::uint8_t { None, Rom, Ram, Own, Registers };
  struct Place {
    Memory what;
    std::uint32_t at;
  };
  struct Page {
    std::uint32_t address = 0; // of its first byte
    bool locked = false;
    std::array<std::uint16_t, kPage> code{};
  };
  struct Flags {
    bool n = false;
    bool z = false;
    bool c = false;
    bool v = false;
  };

  // ---- the bus ----
  [[nodiscard]] static Place find(std::uint32_t address);
  [[nodiscard]] std::uint8_t read(std::uint32_t address) const;
  void write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_register(std::uint32_t number) const;
  void write_register(std::uint32_t number, std::uint8_t value);
  [[nodiscard]] int access_time(std::uint32_t address) const;
  [[nodiscard]] bool busy() const { return page_wanted_ || copies_ || access_left_ != 0; }

  // ---- time ----
  void step(int clocks);
  void step_page();
  void step_copy();
  void sleep();
  void halt();

  // ---- the program ----
  [[nodiscard]] std::uint32_t page_address() const { return (base_ + bank_ * 512U) & 0xFFFFFF; }
  bool find_page();
  void begin_page();
  void advance();
  void execute();
  void branch(std::uint16_t code, bool taken, bool returns);
  void skip(std::uint16_t code);
  void load_register(std::uint16_t code);
  void calculate(std::uint16_t code);
  void shift(std::uint16_t code);
  void move_ram(std::uint16_t code, bool writes);
  [[nodiscard]] std::uint32_t operand(std::uint16_t code);
  [[nodiscard]] std::uint32_t get(unsigned number);
  void set(unsigned number, std::uint32_t value);
  void begin_access(bool writes, int time);
  std::uint32_t with_flags(std::uint32_t value);
  std::uint32_t add(std::uint32_t first, std::uint32_t second);
  std::uint32_t subtract(std::uint32_t first, std::uint32_t second);

  std::span<const std::uint8_t> rom_;
  std::span<std::uint8_t> ram_;
  std::array<std::uint32_t, kTableSize / 3> table_{};

  int left_ = 0;
  std::array<std::uint8_t, kOwnRam> own_{};
  std::array<Page, 2> pages_{};

  // ---- the program's registers ----
  std::uint16_t bank_ = 0; // of the program, in pages: 15 bits
  std::uint8_t pc_ = 0;
  Flags flags_;
  std::uint32_t a_ = 0;
  std::uint16_t next_bank_ = 0;
  std::uint64_t product_ = 0; // 48 bits
  std::uint32_t data_ = 0;    // of the bus
  std::uint32_t address_ = 0;
  std::uint32_t table_data_ = 0;
  std::uint32_t ram_data_ = 0;
  std::uint32_t ram_address_ = 0;
  std::array<std::uint32_t, 16> general_{};
  std::array<std::uint32_t, 8> stack_{};

  // ---- its control ----
  bool locked_up_ = false;
  bool halted_ = true;
  bool quiet_ = false; // no interrupt at the end
  bool ended_ = false;
  bool line_ = false;
  bool one_rom_ = true;
  std::uint8_t rom_time_ = 3;
  std::uint8_t ram_time_ = 3;
  bool sleeps_ = false;
  std::uint8_t sleep_left_ = 0; // none: until it is woken
  std::array<std::uint8_t, 32> vectors_{};

  // ---- its pages ----
  std::uint8_t page_ = 0;
  bool page_wanted_ = false; // by the console
  bool loads_ = false;
  std::uint16_t loaded_ = 0;
  std::uint32_t base_ = 0;
  std::uint16_t start_bank_ = 0;
  std::uint8_t start_pc_ = 0;

  // ---- a copy ----
  bool copies_ = false;
  std::uint32_t source_ = 0;
  std::uint32_t target_ = 0;
  std::uint16_t length_ = 0;
  std::uint16_t copied_ = 0;

  // ---- an access of the program, which goes on meanwhile ----
  std::uint8_t access_left_ = 0;
  bool access_writes_ = false;
  std::uint32_t access_address_ = 0;
};

} // namespace vitrine::devices
