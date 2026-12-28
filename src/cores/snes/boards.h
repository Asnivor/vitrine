// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa
// ares/sfc/coprocessor/{necdsp,armdsp,obc1,sharprtc,superfx,sa1,hitachidsp,sdd1,spc7110,epsonrtc,mcc}/*,
// ares/sfc/expansion/satellaview/* Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/snes/header.h"
#include "devices/cpu/arm/arm32.h"
#include "devices/cpu/hg51b/hg51b.h"
#include "devices/cpu/superfx/superfx.h"
#include "devices/cpu/upd7725/upd7725.h"
#include "devices/logic/sdd1/sdd1.h"
#include "devices/logic/spc7110/spc7110.h"
#include "devices/rtc/rtc4513/rtc4513.h"
#include "devices/soc/sa1/sa1.h"
#include "devices/storage/cartridge/bs_memory/bs_memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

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

// Seta's ST018 (Hayazashi Nidan Morita Shougi 2): an ARM60 with its ROM, RAM and a port to the console on one chip. How
// fast its memories are isn't known, so each access is one clock.
class ArmBoard {
public:
  static constexpr std::size_t kProgramSize = 0x20000;
  static constexpr std::size_t kDataSize = 0x8000;
  static constexpr std::size_t kRomSize = kProgramSize + kDataSize;

  explicit ArmBoard(int crystal);

  bool load(std::span<const std::uint8_t> rom); // the program, then the data
  void power_on();
  void run(int clocks);
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

  // ---- the ARM's bus ----
  struct Page {
    std::uint8_t* bytes;
    bool writable;
    std::int32_t first;
    std::int32_t next;
  };
  [[nodiscard]] Page memory(std::uint32_t physical);
  [[nodiscard]] std::uint32_t read_device(std::uint32_t address, bool byte);
  void write_device(std::uint32_t address, std::uint32_t value, bool byte);

private:
  static constexpr std::size_t kRamSize = 0x4000;

  // A byte on its way from one side to the other.
  struct Mail {
    std::uint8_t value = 0;
    bool waits = false;

    std::uint8_t take() { return std::exchange(waits, false) ? value : std::uint8_t{0}; }
    void sync_state(emu::StateArchive& archive) {
      archive.sync("mail", value);
      archive.sync("mail_waits", waits);
    }
  };

  void reset();
  [[nodiscard]] std::uint8_t status() const;

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  devices::Arm32<ArmBoard> cpu_;
  Divider divider_;
  std::int64_t time_ = 0;   // that the ARM should have reached
  std::int32_t starts_ = 0; // clocks until it begins, after a reset
  Mail to_console_;
  Mail to_arm_;
  bool held_ = false; // in reset
  bool signal_ = false;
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

// A Satellaview memory pack in a cartridge with a game of its own, which can only read it.
class PackBoard {
public:
  explicit PackBoard(devices::BsMemory& pack) : pack_(&pack) {}

  void power_on() { pack_->power_on(); }
  void run(int clocks) { pack_->run(clocks); }
  [[nodiscard]] std::uint8_t read(std::uint32_t address, std::uint8_t /*open*/) const { return pack_->read(address); }
  void write(std::uint32_t address, std::uint8_t value) { pack_->write(address, value); }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const { return pack_->peek(address); }
  void sync_state(emu::StateArchive& archive) { pack_->sync_state(archive); }

private:
  devices::BsMemory* pack_;
};

// The Satellaview's base cartridge with its MCC, which puts the ROM, half a megabyte of RAM and the memory pack where
// the program wants them; and the receiver under the console, which gets nothing but the time.
class BsxBoard {
public:
  static constexpr std::size_t kSaveRam = 0x8000;

  BsxBoard(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, devices::BsMemory* pack, int crystal)
      : rom_(rom), ram_(ram), pack_(pack), download_(kDownload), crystal_(crystal) {}

  void power_on();
  void run(int clocks);
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kDownload = 0x80000;
  static constexpr std::size_t kSwitches = 16;
  static constexpr std::uint32_t kReceiver = 0x2188;
  static constexpr std::size_t kReceiverSize = 0x18;
  enum class Place : std::uint8_t { Nothing, Rom, Download, Pack };
  // What the bank of a write to 5000h chooses.
  enum Switch : std::uint8_t {
    kInterrupt = 1,
    kHighMap = 2,
    kRamLow = 3,
    kRamHigh = 4,
    kRamPlace = 5, // two bits
    kRomLow = 7,
    kRomHigh = 8,
    kOutsideLow = 9, // a memory that this cartridge hasn't got
    kOutsideHigh = 10,
    kOutsidePlace = 11,
    kPackCommands = 12,
    kPackWritable = 13,
    kCommit = 14
  };
  struct Found {
    Place what;
    std::uint32_t at;
  };
  [[nodiscard]] Found find(std::uint32_t address) const;
  [[nodiscard]] bool is_ram(std::uint32_t address, bool high_half) const;
  [[nodiscard]] bool is_outside(std::uint32_t address, bool high_half) const;
  void commit();
  std::uint8_t read_receiver(unsigned number, std::uint8_t open);
  void write_receiver(unsigned number, std::uint8_t value);
  std::uint8_t next_of_time();

  std::span<const std::uint8_t> rom_;
  std::span<std::uint8_t> ram_;
  devices::BsMemory* pack_;
  std::vector<std::uint8_t> download_;
  std::array<bool, kSwitches> switches_{}; // as they are
  std::array<bool, kSwitches> next_{};     // and will be when the program says so
  std::array<std::uint8_t, kReceiverSize> receiver_{};
  std::uint8_t time_place_ = 0;
  std::int64_t crystal_;
  std::int64_t clocks_ = 0;
  std::int32_t second_ = 0; // of the day: it begins at midnight when the console is switched on
  std::int32_t told_second_ = 0;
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
