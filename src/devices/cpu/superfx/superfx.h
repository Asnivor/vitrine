// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/gsu/*, ares/sfc/coprocessor/superfx/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Argonaut's Super FX (the MARIO chip, GSU-1 and GSU-2): a processor in the cartridge with sixteen registers, a cache
// of 512 bytes, one byte of the ROM and one of the RAM fetched and stored while the program goes on, and instructions
// that set dots in the Super Nintendo's own kind of characters.
//
// It shares the cartridge's ROM and RAM with the console, which says whose they are. While the chip has to wait for one
// it does nothing. Time is in clocks of 21.4 MHz.
class SuperFx {
public:
  // `rom` and `ram` have to stay where they are.
  SuperFx(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram);

  void reset();
  void run(int clocks);

  // The registers, by the lower ten bits of their address.
  [[nodiscard]] std::uint8_t read(unsigned address);
  void write(unsigned address, std::uint8_t value);

  [[nodiscard]] bool interrupts() const { return interrupt_; }
  [[nodiscard]] bool has_rom() const { return running_ && rom_ours_; }
  [[nodiscard]] bool has_ram() const { return running_ && ram_ours_; }
  // The ROM, over and over.
  [[nodiscard]] std::uint8_t rom_at(std::uint32_t place) const {
    place &= rom_mask_;
    return place < rom_.size() ? rom_[place] : std::uint8_t{0};
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kRomPointer = 14;
  static constexpr unsigned kProgram = 15;
  static constexpr std::size_t kCacheSize = 512;
  static constexpr std::size_t kCacheRow = 16;

  // Eight dots in a row that aren't in the RAM yet.
  struct Dots {
    std::uint16_t place = 0xFFFF; // the row's number and the column's
    std::uint8_t set = 0;
    std::array<std::uint8_t, 8> colors{};
  };

  // ---- time and the memories ----
  void step(int clocks);
  [[nodiscard]] int access_time() const { return fast_ ? 5 : 6; }
  [[nodiscard]] std::uint8_t read_memory(std::uint32_t address) const;
  void write_ram(std::uint32_t place, std::uint8_t value);
  [[nodiscard]] std::uint8_t fetch(std::uint16_t address);
  [[nodiscard]] std::uint8_t next();
  [[nodiscard]] bool must_wait() const;
  [[nodiscard]] bool fetch_must_wait() const;
  void finish_rom();
  void finish_ram();
  [[nodiscard]] std::uint8_t buffered_rom();
  [[nodiscard]] std::uint8_t load(std::uint16_t address);
  void store(std::uint16_t address, std::uint8_t value);
  void store_word(std::uint16_t address, std::uint16_t value);
  [[nodiscard]] std::uint16_t load_word(std::uint16_t address);
  void begin_rom();
  void empty_cache() { cached_.fill(false); }

  // ---- the program ----
  void execute();
  void perform(std::uint8_t opcode);
  void perform_single(std::uint8_t opcode);
  void set(unsigned number, unsigned value);
  void set_result(unsigned value) { set(to_, value); }
  // The same with the flags of sign and nought.
  void give(unsigned value);
  void flag(unsigned value);
  [[nodiscard]] std::uint16_t source() const { return registers_[from_]; }
  void done(); // the prefixes are gone
  void branch(bool taken);
  void add(unsigned number);
  void subtract(unsigned number);
  void multiply(unsigned number);
  void multiply_long();
  void merge();
  void jump(unsigned number);
  void get_byte();
  void set_bank();
  void short_word(unsigned number);
  void long_word(unsigned number);
  void stop();

  // ---- dots ----
  [[nodiscard]] std::uint8_t made_color(std::uint8_t value) const;
  void plot(std::uint8_t x, std::uint8_t y);
  [[nodiscard]] std::uint8_t read_dot(std::uint8_t x, std::uint8_t y);
  void put(Dots& dots);
  [[nodiscard]] std::uint32_t row_place(unsigned x, unsigned y) const;
  [[nodiscard]] unsigned depth() const { return depth_mode_ == 0 ? 2 : depth_mode_ == 3 ? 8 : 4; }

  std::span<const std::uint8_t> rom_;
  std::span<std::uint8_t> ram_;
  std::uint32_t rom_mask_;
  std::uint32_t ram_mask_;

  int left_ = 0; // clocks to run; less than none after an instruction that was longer

  std::array<std::uint16_t, 16> registers_{};
  bool pointer_set_ = false; // R14 has been written, and the program's
  bool program_set_ = false;
  std::uint8_t from_ = 0;
  std::uint8_t to_ = 0;
  std::uint8_t pipe_ = 1; // the next instruction, already fetched

  bool zero_ = false;
  bool carry_ = false;
  bool sign_ = false;
  bool overflow_ = false;
  bool running_ = false;
  bool alt1_ = false;
  bool alt2_ = false;
  bool with_ = false;
  bool interrupt_ = false;
  std::uint8_t unused_flags_ = 0; // that can only be written and read

  std::uint8_t bank_ = 0;
  std::uint8_t rom_bank_ = 0;
  bool ram_bank_ = false;
  std::uint16_t cache_base_ = 0;
  std::uint8_t screen_ = 0;
  bool rom_ours_ = false;
  bool ram_ours_ = false;
  std::uint8_t height_ = 0;
  std::uint8_t depth_mode_ = 0;
  std::uint8_t color_ = 0;
  std::uint8_t options_ = 0;
  bool quiet_ = false; // no interrupt at the end
  bool fast_multiply_ = false;
  bool fast_ = false;

  int rom_wait_ = 0; // clocks until the byte at R14 is here
  std::uint8_t rom_byte_ = 0;
  int ram_wait_ = 0; // clocks until this one is stored
  std::uint16_t ram_address_ = 0;
  std::uint8_t ram_byte_ = 0;
  std::uint16_t last_address_ = 0;

  std::array<std::uint8_t, kCacheSize> cache_{};
  std::array<bool, kCacheSize / kCacheRow> cached_{};
  std::array<Dots, 2> dots_{};
};

} // namespace vitrine::devices
