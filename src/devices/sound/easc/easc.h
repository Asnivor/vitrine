// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Tim Douglas
// Derived from: MAME @ db241df3f0
//               src/devices/sound/asc.cpp and asc.h (the registers, the status bits and the interrupts),
// BSD-3-Clause Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Apple's Enhanced Sound Chip (343S1063) of the Macintosh Quadra 700, 900 and 950: two FIFOs of 1 KB played at 44.1
// kHz, each with a converter for lower rates and a decoder for compressed sound in the manner of a CD-ROM XA. It has no
// wavetables. See README.md.
//
// The machine calls tick() once per sample, 44,100 times a second, and takes the two levels after it.
class EnhancedSoundChip {
public:
  static constexpr std::uint32_t kSampleRate = 44100;
  static constexpr std::size_t kFifoSize = 0x400;
  static constexpr int kAddresses = 0x1000;

  struct Levels {
    int left = 0;
    int right = 0;
  };

  EnhancedSoundChip() { reset(); }
  void reset();

  // Addresses are 0 to 0xfff.
  std::uint8_t read(int address);
  void write(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int address) const;

  void tick();
  [[nodiscard]] Levels levels() const { return {channels_[0].level, channels_[1].level}; }
  // The three bits that the board's amplifiers take (0 silent, 7 loudest).
  [[nodiscard]] int volume() const { return registers_[kVolume] >> 5; }
  // The /INT output, true for asserted.
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive);

private:
  // Registers, from 0x800; the second channel's are 0x20 further on.
  enum Register : int {
    kVersion = 0x000,
    kMode = 0x001,
    kControl = 0x002,
    kFifoMode = 0x003,
    kFifoStatus = 0x004,
    kVolume = 0x006,
    kClockRate = 0x007,
    kTest = 0x600,
    kRateHigh = 0x704,
    kRateLow = 0x705,
    kFormat = 0x708,
    kInterruptOff = 0x709,
    kFilters = 0x710,
    kNextChannel = 0x020,
  };
  static constexpr std::size_t kRegisterCount = 0x800;
  // The status register; the second channel's are the same two, two bits up.
  static constexpr std::uint8_t kHalfEmpty = 0x01;
  static constexpr std::uint8_t kEmptyOrFull = 0x02;

  struct Channel {
    std::array<std::uint8_t, kFifoSize> fifo{};
    std::uint16_t read = 0;
    std::uint16_t write = 0;
    std::uint16_t count = 0;
    std::uint32_t step = 0; // samples of the FIFO's per sample out, 16.16
    std::uint32_t phase = 0;
    int level = 0;
    // the decoder's
    std::int32_t last = 0;
    std::int32_t before_last = 0;
    std::uint8_t parameters = 0;
    std::uint8_t block_place = 0;
    std::uint8_t byte = 0;
    std::uint8_t byte_place = 0;
  };

  void clear_fifos();
  void push(std::size_t index, std::uint8_t value);
  std::uint8_t pop(std::size_t index);
  int decode(std::size_t index, int format);
  void set_status(std::size_t index, std::uint8_t bits, bool on);
  [[nodiscard]] std::uint8_t reg(int which, std::size_t channel) const {
    return registers_[static_cast<std::size_t>(which) + channel * static_cast<std::size_t>(kNextChannel)];
  }
  void write_register(int which, std::uint8_t value);

  std::array<Channel, 2> channels_{};
  std::array<std::uint8_t, kRegisterCount> registers_{};
  bool interrupt_ = false;
};

} // namespace vitrine::devices
