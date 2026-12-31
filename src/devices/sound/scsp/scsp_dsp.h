// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scsp/scsp_dsp.cpp, include/ymir/hw/scsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::devices {

class ScspDspCode;

// The signal processor inside the SCSP: 128 steps a sample, for echoes and filters.
class ScspDsp {
public:
  using Memory = std::span<std::uint8_t, 0x80000>;

  ScspDsp();
  ~ScspDsp();
  ScspDsp(const ScspDsp&) = delete;
  ScspDsp& operator=(const ScspDsp&) = delete;

  void reset();
  void step(Memory memory);
  // Four steps at once, where none of them writes to the memory: it makes no difference when, then. Only if can_leap().
  void leap(Memory memory);
  [[nodiscard]] bool can_leap() const { return (at_ & 3) == 0 && !writes_ && (at_ >= length_ || leaps_[at_ / 4]); }
  // Its program as code of the host, once it stays the same. It changes nothing but the speed.
  void use_recompiler(bool on);

  // Offsets of 16 bits from 700h to EE3h of the chip's registers.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  // The ring of its delays: where it begins, in 8K, and its length.
  void set_ring(std::uint16_t value);
  [[nodiscard]] std::uint16_t ring() const { return ring_; }

  // The slots' ways in, added up over a sample, with four bits of fraction.
  void mix(unsigned input, std::int32_t value);
  void set_input(unsigned channel, std::int16_t value) { inputs_[channel] = value; }
  [[nodiscard]] std::int16_t input(unsigned channel) const { return inputs_[channel]; }
  [[nodiscard]] std::int16_t effect(unsigned index) const { return effects_[index]; }

  void sync_state(emu::StateArchive& archive);

private:
  friend class ScspDspCode;
  struct Instruction {
    std::uint8_t temp_read, temp_write, input_read, input_write, y_select, coefficient, effect, address, shift;
    bool writes_temp, writes_input, x_input, table, writes_memory, reads_memory, writes_effect, latches_address;
    bool latches_fraction, latches_y, negates, zero, adds_shifter, whole, next_address, adds_address;
  };
  static Instruction decode(std::uint64_t code);
  void find_length();
  void changed(); // the program did
  void count_step(unsigned steps);
  static std::intptr_t packed(std::intptr_t value);
  void access_memory(Memory memory);

  std::array<std::uint64_t, 128> codes_{};
  std::array<Instruction, 128> program_{};
  std::array<std::int32_t, 128> temp_{};
  std::array<std::int32_t, 32> sound_{};
  std::array<std::uint16_t, 64> coefficients_{};
  std::array<std::uint16_t, 32> addresses_{};
  std::array<std::int32_t, 32> mix_{};
  std::array<std::int16_t, 16> effects_{};
  std::array<std::int16_t, 2> inputs_{};
  std::uint16_t ring_ = 0;

  std::uint8_t at_ = 0;
  std::uint32_t length_ = 0; // past the last step that does something
  std::int32_t input_ = 0;
  std::uint32_t shifter_ = 0, y_ = 0;
  std::uint16_t fraction_ = 0, address_ = 0, decrement_ = 0;
  std::uint8_t half_ = 0; // of the mixing memory that is being filled, 0 or 16
  std::uint16_t untouched_ = 0xFFFF;
  bool reads_ = false, reads_whole_ = false, writes_ = false;
  std::uint32_t read_value_ = 0, memory_address_ = 0;
  std::uint16_t write_value_ = 0;

  // Nothing that is seen
  static constexpr unsigned kSettled = 64; // samples
  std::unique_ptr<ScspDspCode> code_;
  std::array<bool, 32> leaps_{};
  unsigned settles_ = 0; // so many samples more, then the program is translated
};

} // namespace vitrine::devices
