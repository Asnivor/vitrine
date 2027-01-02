// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::emu {
class StateArchive;
}

namespace vitrine::devices {

// NEC's Memory Base 128 and Koei's Save-kun: 128K with a battery between a PC Engine and its controller. It listens to
// the two lines that go to the controller, and answers in the controller's place when it is called (README.md).
class MemoryBase {
public:
  static constexpr std::size_t kSize = 128 * 1024;

  MemoryBase();

  void reset();
  // The two lines: a bit of `data` (SEL) is taken when `clock` (CLR) rises.
  void write(bool clock, bool data);

  // Whether it answers and not the controller, and its four lines: bit 0 the memory's data, bit 2 that it is there.
  [[nodiscard]] bool answers() const { return answers_; }
  [[nodiscard]] std::uint8_t lines() const { return lines_; }

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint8_t> memory() const { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Step : std::uint8_t { Call, Called, Present, Request, Address, Bits, Bytes, Transfer, Trail };

  void take_bit(bool bit);
  void transfer_bit(bool bit);

  std::array<std::uint8_t, kSize> memory_;
  Step step_ = Step::Call;
  std::uint8_t call_ = 0;    // the last eight bits
  std::uint32_t value_ = 0;  // what comes in, lowest bit first
  std::uint32_t count_ = 0;  // bits of this step so far
  std::uint32_t place_ = 0;  // in bits
  std::uint32_t length_ = 0; // in bits
  bool reads_ = false;
  bool answers_ = false;
  bool leaves_ = false; // when the clock falls
  bool clock_ = false;
  std::uint8_t lines_ = 0;
};

} // namespace vitrine::devices
