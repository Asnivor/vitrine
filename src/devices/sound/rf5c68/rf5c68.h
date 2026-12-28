// SPDX-License-Identifier: BSD-3-Clause AND MIT
// copyright-holders:Olivier Galibert,Aaron Giles
// Derived from: MAME @ db241df3f0 src/devices/sound/rf5c68.cpp and rf5c68.h
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/pcm.sv (the RF5C164), Copyright (c) 2026 krikzz
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Ricoh's RF5C68 PCM sound source (the FM Towns, Sega's System 18): eight channels of 8-bit samples with a sign bit from
// 64 KB of wave memory, each with its pitch, loop, level and place, mixed to 10 bits. Time is the chip's own clock, counted
// from power-on; it makes a sample every 384 clocks. The caller's synth must run at that clock.
//
// With it goes the FM Towns' interrupt: a flag for each pair of 4 KB banks, set as a channel leaves the bank.
//
// The Mega-CD has the RF5C164, whose channels' addresses can be read, and go back to their starts while the chip is off.
class Rf5c68 {
public:
  static constexpr int kClocksPerSample = 384;
  static constexpr std::size_t kMemorySize = 0x10000;

  enum class Part : std::uint8_t { Rf5c68, Rf5c164 };

  explicit Rf5c68(Part part = Part::Rf5c68) : part_(part), memory_(kMemorySize, 0xFF) {}

  void reset();
  void run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start);

  // Registers 0 to 8.
  void write(int reg, std::uint8_t value);
  // The RF5C164's 10h to 1Fh: where each channel is, the lower byte first.
  [[nodiscard]] std::uint8_t read_address(int reg) const;
  // The 4 KB window on the wave memory.
  [[nodiscard]] std::uint8_t read_memory(std::uint32_t offset) const { return memory_[bank_ | (offset & 0xFFF)]; }
  void write_memory(std::uint32_t offset, std::uint8_t value) { memory_[bank_ | (offset & 0xFFF)] = value; }

  // The flags of the banks left since they were last taken.
  [[nodiscard]] std::uint8_t banks_left() const { return banks_left_; }
  std::uint8_t take_banks_left();
  // The next sample's clock while a channel plays, or INT64_MAX.
  [[nodiscard]] std::int64_t next_event() const;

  // The gain in 256ths from the chip's 16-bit scale to the synth, and whether the machine lets the sound out.
  void set_gain(int gain) { gain_ = gain; }

  // For a synth that doesn't run at the chip's clock: `synth` of its clocks are `chip` of the chip's.
  void set_time_base(int synth, int chip) {
    synth_clocks_ = synth;
    chip_clocks_ = chip;
  }

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint8_t level = 0;
    std::uint8_t pan = 0;
    std::uint8_t start = 0;
    std::uint16_t step = 0;
    std::uint16_t loop = 0;
    std::uint32_t position = 0; // 16 bits of address over 11 of fraction
  };

  [[nodiscard]] bool playing() const { return on_ && channels_off_ != 0xFF; }
  void sample(Channel& channel, int& left, int& right);
  void leave_bank(std::uint32_t address);
  [[nodiscard]] bool stop_ahead(const Channel& channel) const;

  void rewind();

  Part part_;
  std::int64_t synth_clocks_ = 1;
  std::int64_t chip_clocks_ = 1;
  std::array<Channel, 8> channels_{};
  std::vector<std::uint8_t> memory_;
  std::uint32_t bank_ = 0;
  int selected_ = 0;
  bool on_ = false;
  std::uint8_t channels_off_ = 0xFF;
  std::uint8_t banks_left_ = 0;
  std::int64_t sample_at_ = 0;
  int left_ = 0;
  int right_ = 0;
  int gain_ = 256;
};

} // namespace vitrine::devices
