// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa
// ares/sfc/coprocessor/{necdsp,obc1,sharprtc,superfx,sa1,hitachidsp,sdd1,spc7110,epsonrtc}/* Modifications: Copyright
// (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/snes/header.h"
#include "devices/cpu/hg51b/hg51b.h"
#include "devices/cpu/superfx/superfx.h"
#include "devices/cpu/upd7725/upd7725.h"
#include "devices/logic/sdd1/sdd1.h"
#include "devices/logic/spc7110/spc7110.h"
#include "devices/rtc/rtc4513/rtc4513.h"
#include "devices/soc/sa1/sa1.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::cores::snes {

// What the cartridges have besides plain memories. Each of these has the same functions, and the cartridge calls the
// one that it has. They get the console's clocks in portions, always before they are asked for something.

// Turns the console's clocks into those of a crystal on the cartridge.
class Divider {
public:
  Divider(int hz, int crystal) : hz_(hz), crystal_(crystal) {}
  int take(int clocks) {
    rest_ += std::int64_t{clocks} * hz_;
    const std::int64_t whole = rest_ / crystal_;
    rest_ -= whole * crystal_;
    return static_cast<int>(whole);
  }
  void reset() { rest_ = 0; }
  void sync_state(emu::StateArchive& archive) { archive.sync("rest", rest_); }

private:
  std::int64_t hz_;
  std::int64_t crystal_;
  std::int64_t rest_ = 0;
};

// NEC's signal processors: Nintendo's DSP-1 to DSP-4, and Seta's ST010 and ST011, whose RAM a battery keeps.
class NecBoard {
public:
  // `line` is the address line that chooses between data and status.
  NecBoard(Chip chip, std::uint32_t line, int crystal);

  bool load(std::span<const std::uint8_t> rom) { return dsp_.load(rom); }
  void power_on();
  void run(int clocks) { dsp_.run(divider_.take(clocks)); }
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);
  [[nodiscard]] std::span<std::uint8_t> kept();

private:
  [[nodiscard]] bool is_ram(std::uint32_t address) const {
    return dsp_.kind() == devices::Upd7725::Kind::Upd96050 && (address & 0x080000) != 0;
  }

  devices::Upd7725 dsp_;
  std::uint32_t line_;
  Divider divider_;
};

// Nintendo's OBC1 (Metal Combat): it finds an object's bytes in a table in the cartridge's RAM.
class Obc1Board {
public:
  explicit Obc1Board(std::span<std::uint8_t> ram) : ram_(ram) {}

  void power_on();
  void run(int /*clocks*/) {}
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kFirst = 0x1FF0;
  static constexpr unsigned kRest = 0x1FF4; // two bits of each of four objects
  static constexpr unsigned kTable = 0x1FF5;
  static constexpr unsigned kObject = 0x1FF6;

  [[nodiscard]] unsigned place(unsigned address) const;

  std::span<std::uint8_t> ram_; // 8K
  std::uint16_t table_ = 0;
  std::uint8_t object_ = 0;
};

// The Super FX, through which the console sees the cartridge's memories.
class SuperFxBoard {
public:
  SuperFxBoard(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, int crystal)
      : fx_(rom, ram), ram_(ram), divider_(kSpeed, crystal) {}

  void power_on();
  void run(int clocks) { fx_.run(divider_.take(clocks)); }
  [[nodiscard]] bool interrupts() const { return fx_.interrupts(); }
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kSpeed = 21'440'000;
  enum class Place : std::uint8_t { Nothing, Registers, Rom, Ram };
  struct Found {
    Place what;
    std::uint32_t at;
  };
  [[nodiscard]] static Found find(std::uint32_t address);

  devices::SuperFx fx_;
  std::span<std::uint8_t> ram_;
  Divider divider_;
};

// The SA-1, through which the console sees the cartridge's memories.
class Sa1Board {
public:
  Sa1Board(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, bool pal) : chip_(rom, ram, pal) {}

  void power_on() { chip_.reset(); }
  void run(int clocks, std::uint32_t console) { chip_.run(clocks, console); }
  [[nodiscard]] bool interrupts() const { return chip_.interrupts(); }
  std::uint8_t read(std::uint32_t address, std::uint8_t open) { return chip_.console_read(address, open); }
  void write(std::uint32_t address, std::uint8_t value) { chip_.console_write(address, value); }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const { return chip_.peek(address); }
  void sync_state(emu::StateArchive& archive) { chip_.sync_state(archive); }

private:
  devices::Sa1 chip_;
};

// Capcom's Cx4, which has the ROM for itself at times.
class Cx4Board {
public:
  Cx4Board(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, int crystal)
      : chip_(rom, ram), divider_(devices::Hg51b::kSpeed, crystal) {}

  bool load(std::span<const std::uint8_t> table) { return chip_.load(table); }
  void power_on() {
    chip_.power_on();
    divider_.reset();
  }
  void run(int clocks) { chip_.run(divider_.take(clocks)); }
  [[nodiscard]] bool interrupts() const { return chip_.interrupts(); }
  [[nodiscard]] std::uint8_t read(std::uint32_t address, std::uint8_t open) const {
    return chip_.console_read(address, open);
  }
  void write(std::uint32_t address, std::uint8_t value) { chip_.console_write(address, value); }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const { return chip_.peek(address); }
  void sync_state(emu::StateArchive& archive) {
    chip_.sync_state(archive);
    divider_.sync_state(archive);
  }

private:
  devices::Hg51b chip_;
  Divider divider_;
};

// The S-DD1, before the ROM.
class Sdd1Board {
public:
  explicit Sdd1Board(std::span<const std::uint8_t> rom) : chip_(rom) {}

  void power_on() { chip_.reset(); }
  void run(int /*clocks*/) {}
  void watch_dma(unsigned number, std::uint8_t value) { chip_.watch_dma(number, value); }
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void sync_state(emu::StateArchive& archive) { chip_.sync_state(archive); }

private:
  devices::Sdd1 chip_;
};

// The SPC7110, before both ROMs and the RAM, with Epson's clock in one of its cartridges.
class Spc7110Board {
public:
  static constexpr std::size_t kProgram = 0x100000; // the first ROM; the data's follows
  static constexpr std::size_t kWithThird = 0x700000;

  // `clock` is where the clock's registers are kept, if there is one.
  Spc7110Board(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, std::span<std::uint8_t> clock,
               int crystal);

  void power_on();
  void run(int clocks);
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void sync_state(emu::StateArchive& archive);

private:
  std::span<const std::uint8_t> third_; // a third ROM, of a translation
  devices::Spc7110 chip_;
  std::optional<devices::Rtc4513> clock_;
  Divider divider_;
};

// Sharp's clock (Daikaijuu Monogatari II). It begins on the first of January 1995 and goes by the console's time, so
// that a movie sees the same.
class SharpClock {
public:
  static constexpr std::size_t kKept = 13; // the date and time, in the cartridge's battery

  SharpClock(std::span<std::uint8_t> digits, int crystal) : digits_(digits), crystal_(crystal) {}

  void power_on();
  void run(int clocks);
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Ready, Command, Read, Write };
  // Its thirteen digits, with the ones before the tens; the year counts from 1000.
  enum Digit : std::uint8_t { kSecond = 0, kMinute = 2, kHour = 4, kDay = 6, kMonth = 8, kYear = 9, kWeekday = 12 };

  [[nodiscard]] int two(Digit at) const { return digits_[at] + digits_[at + 1U] * 10; }
  void put_two(Digit at, int value);
  [[nodiscard]] int year() const { return 1000 + digits_[kYear] + digits_[10] * 10 + digits_[11] * 100; }
  void tick();
  void next_day();
  void find_weekday();

  std::span<std::uint8_t> digits_;
  std::int64_t crystal_;
  std::int64_t clocks_ = 0;
  Mode mode_ = Mode::Read;
  std::int8_t index_ = -1;
};

} // namespace vitrine::cores::snes
