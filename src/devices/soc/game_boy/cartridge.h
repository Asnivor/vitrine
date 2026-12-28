// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/mbc.c, Core/memory.c, Core/timing.c, Core/camera.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A Game Boy cartridge: its ROM and RAM, and the board that chooses their banks, with what some of them have besides:
// a clock, a motor, a sensor of tilt, a camera.
class GameBoyCartridge {
public:
  enum class Board : std::uint8_t {
    None,
    Mbc1,
    Mbc1Multi,
    Mbc2,
    Mbc3,
    Mbc5,
    Mbc7,
    Mmm01,
    Huc1,
    Huc3,
    Camera,
    WisdomTree,
    MegaDuck
  };

  static constexpr std::size_t kLargest = 0x800000;
  static constexpr int kLevel = 100; // the tilt of a whole g

  // Throws std::runtime_error for what can't be a cartridge.
  static void check(std::span<const std::uint8_t> image);
  void insert(std::span<const std::uint8_t> image);
  // One for the Mega Duck, which has no header.
  static void check_mega_duck(std::span<const std::uint8_t> image);
  void insert_mega_duck(std::span<const std::uint8_t> image);
  void remove();
  void power_on();

  [[nodiscard]] bool present() const { return !rom_.empty(); }
  [[nodiscard]] Board board() const { return board_; }
  [[nodiscard]] bool has_battery() const { return has_battery_; }
  [[nodiscard]] bool has_motor() const { return has_motor_; }
  [[nodiscard]] bool knows_color() const { return present() && (rom_[kColorFlag] & 0x80) != 0; }
  [[nodiscard]] bool motor_runs() const { return motor_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  // The RAM and, after it, the clock's bytes.
  [[nodiscard]] std::span<std::uint8_t> battery_memory() { return ram_; }

  void set_tilt(int x, int y) { tilt_ = {x, y}; }

  // `bus` is what the last access left on the lines, for where nothing answers.
  std::uint8_t read(std::uint16_t address, std::uint8_t bus);
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke(std::uint16_t address, std::uint8_t value);

  // Ticks of 8.39 MHz; the camera's clock is the processor's, which stands still while that is halted.
  void run(unsigned ticks, bool processor_runs);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kColorFlag = 0x143;
  static constexpr std::size_t kBankSize = 0x4000;
  static constexpr std::size_t kRamBankSize = 0x2000;
  static constexpr std::size_t kClockSize = 10;

  // In the clock's bytes: MBC3's, twice, the second as the program last held them; or HuC3's.
  enum Mbc3Clock : std::uint8_t { kSeconds, kMinutes, kHours, kDays, kDaysHigh, kMbc3Clock };
  enum Huc3Clock : std::uint8_t { kMinuteOfDay = 0, kDayCount = 2, kAlarmMinute = 4, kAlarmDay = 6, kAlarmOn = 8 };

  void find_board();
  void update_banks();
  void write_board(std::uint16_t address, std::uint8_t value);
  void write_mmm01(std::uint16_t address, std::uint8_t value);
  void set_rom_banks(unsigned low, unsigned high);
  [[nodiscard]] std::size_t ram_offset(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t* clock() { return &ram_[ram_size_]; }
  void second_passed();
  [[nodiscard]] unsigned word_at(std::size_t at) const;
  void set_word(std::size_t at, unsigned value);

  std::uint8_t read_huc3(std::uint16_t address, std::uint8_t bus);
  void write_huc3(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_tilt(std::uint16_t address) const;
  void write_tilt(std::uint16_t address, std::uint8_t value);
  void clock_eeprom(bool in);
  void run_eeprom_command();
  void write_camera(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t camera_image(unsigned address) const;
  [[nodiscard]] int camera_light(int x, int y) const;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_; // and the clock
  std::size_t ram_size_ = 0;
  Board board_ = Board::None;
  bool has_battery_ = false;
  bool has_clock_ = false;
  bool has_motor_ = false;
  bool large_mbc3_ = false; // MBC30

  std::uint32_t low_bank_ = 0; // where they begin in the ROM
  std::uint32_t high_bank_ = 0;
  std::uint8_t ram_bank_ = 0;
  bool ram_on_ = false;
  std::array<std::uint8_t, 3> bank_{}; // the board's registers
  std::uint8_t mode_ = 0;
  bool motor_ = false;
  std::uint32_t clock_ticks_ = 0;
  std::uint8_t huc3_seconds_ = 0;

  struct Mmm01 {
    std::uint8_t rom_low = 0;
    std::uint8_t rom_mid = 0;
    std::uint8_t rom_high = 0;
    std::uint8_t rom_mask = 0;
    std::uint8_t ram_low = 0;
    std::uint8_t ram_high = 0;
    std::uint8_t ram_mask = 0;
    bool as_mbc1 = false;
    bool no_mode = false;
    bool multiplexed = false;
    bool locked = false;
  } mmm01_;
  struct Huc3 {
    std::uint8_t index = 0;
    std::uint8_t flags = 0;
    std::uint8_t value = 0;
  } huc3_;
  struct Mbc7 {
    std::array<std::uint16_t, 2> latch{};
    std::uint16_t command = 0;
    std::uint16_t shift = 0xFFFF; // what comes out
    std::uint8_t arguments = 0;   // bits still to come
    bool out = true;
    bool in = false;
    bool clocked = false;
    bool selected = false;
    bool writable = false;
  } mbc7_;
  std::array<std::uint8_t, 0x36> camera_{};
  std::int32_t camera_busy_ = 0;
  std::uint32_t camera_cycles_ = 0;
  std::array<int, 2> tilt_{};
};

} // namespace vitrine::devices
