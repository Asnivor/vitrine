// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/jaguar/blitter.h"
#include "cores/jaguar/cd_unit.h"
#include "cores/jaguar/jerry.h"
#include "cores/jaguar/memory.h"
#include "cores/jaguar/object_processor.h"
#include "cores/jaguar/tom.h"
#include "devices/cpu/jrisc/jrisc.h"
#include "devices/nvram/at29c010/at29c010.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::jaguar {

// All of the Jaguar but its 68000: the memory, Tom with GPU, blitter and object processor, Jerry with its DSP, and who
// of them has the bus when.
//
// Time goes in slices of at most 64 ticks. In each the bus is given out in the order of the chip's priorities: refresh,
// object processor, DSP, GPU, blitter, and what is left is the 68000's. See docs/jaguar.md.
class Board {
public:
  using Gpu = devices::JaguarRisc<Board, false>;
  using Dsp = devices::JaguarRisc<Board, true>;

  struct Sample {
    std::int64_t time;
    std::int16_t left;
    std::int16_t right;
  };

  // With the CD unit, whose drive goes by time and not by ticks, for the clock it is told; without it for 0.
  explicit Board(bool ntsc, int cd_clock_hz = 0);

  void power_on();
  void reset();

  // ---- a slice ----
  // Begins one at `now`: what is due happens, and the object processor and the DSP run. It returns the slice's end.
  std::int64_t begin_slice(std::int64_t now);
  // The GPU and the blitter, before the 68000 or, when it serves an interrupt, after it.
  void run_rest();
  [[nodiscard]] bool host_first() const { return tom_.host_first(); }
  // How much of the slice the others have had the bus so far.
  [[nodiscard]] int taken() const { return used_ < length() ? used_ : length(); }
  void set_host_stopped(bool stopped) { host_stopped_ = stopped; }

  // ---- the 68000's bus, `time` being its own ----
  [[nodiscard]] std::uint16_t host_read(std::uint32_t address, std::int64_t time);
  void host_write(std::uint32_t address, std::uint16_t value, std::int64_t time);
  void host_write_byte(std::uint32_t address, std::uint8_t value, std::int64_t time);
  // How much longer than its four clocks a cycle takes, in hundredths of a tick.
  [[nodiscard]] int host_wait(std::uint32_t address, bool write);

  // ---- for the tools: nothing changes by looking ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);

  // ---- for the RISC processors ----
  template <bool kDsp>
  std::uint32_t risc_read(std::uint32_t address, int bytes) {
    return read(address, bytes);
  }
  template <bool kDsp>
  void risc_write(std::uint32_t address, std::uint32_t value, int bytes) {
    write(address, value, bytes);
  }
  template <bool kDsp>
  int risc_wait(std::uint32_t address, int bytes, bool write, std::int64_t time) {
    return kDsp ? dsp_wait(address, bytes, write, time) : gpu_wait(address, bytes, write, time);
  }
  template <bool kDsp>
  std::uint32_t risc_local_read(std::uint32_t address) {
    return kDsp ? read_dsp_side(address) : read_blitter(address, gpu_.time());
  }
  template <bool kDsp>
  void risc_local_write(std::uint32_t address, std::uint32_t value) {
    if constexpr (kDsp) {
      write_dsp_side(address, value, dsp_.time());
    } else {
      write_blitter(address, value, gpu_.time());
    }
  }
  template <bool kDsp>
  void risc_calls_host() {
    if constexpr (kDsp) {
      jerry_.raise(1);
    } else {
      tom_.raise(Tom::Interrupt::Gpu);
    }
  }

  // ---- for the blitter ----
  [[nodiscard]] std::uint64_t blit_read(std::uint32_t address, int bytes);
  void blit_write(std::uint32_t address, int bytes, std::uint32_t value);
  void blit_write_phrase(std::uint32_t address, std::uint64_t value, std::uint64_t mask);
  [[nodiscard]] int blit_ticks(std::uint32_t address, int bytes, bool write);
  void blitter_done() { gpu_.interrupt(4); }

  // ---- for Jerry ----
  void play(std::int64_t time, std::int16_t left, std::int16_t right) { samples_.push_back({time, left, right}); }
  [[nodiscard]] std::vector<Sample>& samples() { return samples_; }

  [[nodiscard]] Memory& memory() { return memory_; }
  [[nodiscard]] Tom& tom() { return tom_; }
  [[nodiscard]] Jerry& jerry() { return jerry_; }
  [[nodiscard]] CdUnit* cd_unit() { return cd_unit_.get(); } // null without one
  // The Memory Track, a cartridge with flash memory for the discs' saves, is in, or not.
  void insert_memory_track(bool inserted);
  [[nodiscard]] devices::At29c010* memory_track() { return memory_track_.get(); }
  [[nodiscard]] Gpu& gpu() { return gpu_; }
  [[nodiscard]] Dsp& dsp() { return dsp_; }
  [[nodiscard]] std::array<std::uint32_t, 0x400>& wave_rom() { return wave_rom_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int length() const { return static_cast<int>(end_ - start_); }
  [[nodiscard]] std::uint32_t read(std::uint32_t address, int bytes);
  void write(std::uint32_t address, std::uint32_t value, int bytes);
  [[nodiscard]] std::uint16_t read_chip(std::uint32_t address, std::int64_t time);
  void write_chip(std::uint32_t address, std::uint16_t value, std::int64_t time);
  [[nodiscard]] std::uint32_t read_chip_long(std::uint32_t address, std::int64_t time);
  void write_chip_long(std::uint32_t address, std::uint32_t value, std::int64_t time);
  [[nodiscard]] std::uint32_t read_long_register(std::uint32_t address, std::int64_t time);
  void write_long_register(std::uint32_t address, std::uint32_t value, std::int64_t time);
  [[nodiscard]] std::uint32_t read_dsp_side(std::uint32_t address) const;
  void write_dsp_side(std::uint32_t address, std::uint32_t value, std::int64_t time);
  [[nodiscard]] std::uint32_t read_blitter(std::uint32_t address, std::int64_t time);
  void write_blitter(std::uint32_t address, std::uint32_t value, std::int64_t time);
  // The CD unit's registers are among the cartridge's addresses.
  [[nodiscard]] bool is_cd_unit(std::uint32_t address) const {
    return (address & ~(CdUnit::kRegistersSize - 1)) == CdUnit::kRegisters && cd_unit_ != nullptr;
  }
  [[nodiscard]] std::uint32_t read_cd_unit(std::uint32_t address, int bytes);
  void write_cd_unit(std::uint32_t address, std::uint32_t value, int bytes, std::int64_t time);

  // The Memory Track's ROM is on the lowest eight of the bus's 32 lines and its flash memory on those from D16 up: a
  // cartridge bus of 8 bits has the ROM alone, one of 32 bits a byte of each in every long word.
  [[nodiscard]] bool is_memory_track(std::uint32_t address) const {
    return memory_track_ != nullptr && address >= Memory::kCartridgeStart && address < Memory::kBootStart &&
           !memory_.unit_rom_shown() && tom_.rom_width() == 4 && !is_cd_unit(address);
  }
  [[nodiscard]] std::uint32_t read_memory_track(std::uint32_t address, int bytes, std::int64_t time);
  void write_memory_track(std::uint32_t address, std::uint32_t value, int bytes, std::int64_t time);

  [[nodiscard]] int gpu_wait(std::uint32_t address, int bytes, bool write, std::int64_t time);
  [[nodiscard]] int dsp_wait(std::uint32_t address, int bytes, bool write, std::int64_t time);
  [[nodiscard]] int take_bus(int ticks, int held, std::int64_t time);
  [[nodiscard]] int row_ticks(std::uint32_t address);
  void run_blitter(std::int64_t end);

  Memory memory_;
  ObjectProcessor objects_{memory_};
  Tom tom_;
  Jerry jerry_;
  std::unique_ptr<CdUnit> cd_unit_;
  std::unique_ptr<devices::At29c010> memory_track_;
  Gpu gpu_{*this};
  Dsp dsp_{*this};
  Blitter blitter_{*this};
  std::array<std::uint32_t, 0x400> wave_rom_{};
  std::vector<Sample> samples_;

  std::int64_t start_ = 0; // of the slice
  std::int64_t end_ = 0;
  std::int64_t refresh_ = 0;     // when the next is due
  std::int32_t used_ = 0;        // of the slice's bus time; more than it has is owed to the next
  std::int32_t open_row_ = -1;   // of the DRAM
  std::uint32_t host_latch_ = 0; // the half of a long register that waits for the other
  bool host_stopped_ = false;
  bool gpu_stands_ = false; // it wants the bus while the 68000 has an interrupt to serve
  bool blitting_ = false;   // only within a call
};

} // namespace vitrine::cores::jaguar
