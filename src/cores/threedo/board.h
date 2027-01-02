// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do.{h,cpp} (the memory map, the video RAM's own commands, the ports),
// license BSD-3-Clause, copyright-holders Angelo Salese, Wilbert Pol

#pragma once

#include "cores/threedo/clio.h"
#include "cores/threedo/display.h"
#include "cores/threedo/madam.h"
#include "cores/threedo/memory.h"
#include "devices/cpu/arm/arm32.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::threedo {

// The 3DO's board: an ARM60, Madam and Clio round 3M of memory. Time is in ticks of 12.5 MHz, the processor's clock.
class Board {
public:
  static constexpr int kClock = 12'500'000;
  static constexpr int kFrameTicks = 208'542; // of a field, half a line more or less in turn
  static constexpr std::size_t kRomSize = 0x100000;
  static constexpr std::size_t kNvramSize = 0x8000;

  struct Sample {
    std::int32_t time; // in the field
    std::int16_t left;
    std::int16_t right;
  };

  // The ROM's bytes as the file has them. `kanji` may be empty.
  Board(std::span<const std::uint8_t> rom, std::span<const std::uint8_t> kanji);

  void power_on();
  void reset();
  // Runs one field, and gives its length in ticks.
  int run_field();

  // The words that the controllers send, the first pad's in the first word's top half; what is after the last is ones.
  void set_players(std::span<const std::uint32_t> words);
  [[nodiscard]] bool take_polled() { return std::exchange(polled_, false); }

  using Processor = devices::Arm32<Board>;
  Processor cpu{*this, devices::kArm60BigEndian, 1};
  Memory ram;
  Madam madam;
  Clio clio;
  Display display;

  [[nodiscard]] std::span<const Sample> samples() const { return std::span(samples_).first(sample_count_); }
  [[nodiscard]] std::span<std::uint8_t> nvram() { return nvram_; }
  // The saved games' memory with its file system and nothing in it. Consoles were sold so, and *Mad Dog McCree* waits
  // for ever where there is none.
  [[nodiscard]] static std::vector<std::uint8_t> empty_nvram();
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }

  // Without effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);

  // ---- for the processor ----
  struct Page {
    std::uint8_t* bytes;
    bool writable;
    int first;
    int next;
  };
  [[nodiscard]] Page memory(std::uint32_t physical);
  std::uint32_t read_device(std::uint32_t address, bool byte);
  void write_device(std::uint32_t address, std::uint32_t value, bool byte);

  // ---- for the sound processor ----
  [[nodiscard]] std::uint16_t dma_read(std::uint32_t address) const { return ram.read_half(address); }
  void dma_write(std::uint32_t address, std::uint16_t value) { ram.write_half(address, value); }

  void sync_state(emu::StateArchive& archive);

private:
  // Events are in 882ths of a tick, in which a line, a sample and a timer's period are whole numbers.
  static constexpr std::int64_t kFine = 882;
  static constexpr std::int64_t kFineLine = 700'700;    // 1560 dots of 24.545454 MHz
  static constexpr std::int64_t kFineSample = 250'000;  // 44100 Hz
  static constexpr std::int64_t kFineTimer = kFine / 2; // a clock of 25 MHz
  static constexpr int kLines = 262;                    // and one more in every other field

  [[nodiscard]] std::int64_t next_event() const;
  void advance(std::int64_t until);
  void catch_up(std::int64_t until);
  void begin_line();
  void take_sample();
  void transfer_sectors(std::int64_t ticks);
  void read_players();
  void after_write();
  void update_interrupt() { cpu.set_interrupts(false, clio.interrupting()); }
  std::uint32_t read_video_command(std::uint32_t offset);
  void write_video_command(std::uint32_t offset, std::uint32_t value, std::uint32_t mask);

  std::vector<std::uint8_t> rom_; // two banks, words little-endian
  std::array<std::uint8_t, kNvramSize> nvram_{};
  bool overlay_ = true; // the ROM is at 0 too
  bool kanji_ = false;
  std::uint32_t shift_out_ = 0;
  std::uint32_t shift_in_ = 0;
  std::array<std::uint32_t, 512> row_{}; // the video RAM's serial register
  std::uint32_t colour_ = 0;
  std::uint32_t daughter_address_ = 0;

  std::int64_t now_ = 0; // until when everything but the processor has run
  std::int64_t field_start_ = 0;
  std::int64_t next_line_ = 0; // fine
  std::int64_t next_sample_ = 0;
  std::int64_t next_timer_ = 0;
  std::int64_t players_done_ = 0;
  std::int64_t transfer_ticks_ = 0;
  std::int32_t line_ = 0;
  bool field_ = false;
  bool field_over_ = false;

  std::array<std::uint32_t, 10> players_{};
  bool polled_ = false;
  std::array<Sample, 1024> samples_{};
  std::size_t sample_count_ = 0;
};

} // namespace vitrine::cores::threedo
