// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scu/scu_dsp.cpp, include/ymir/hw/scu/scu_dsp.hpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Which of the SCU's three buses an address is on. It moves data only from one to another.
enum class ScuBus : std::uint8_t { A, B, Work, None };
[[nodiscard]] constexpr ScuBus scu_bus(std::uint32_t address) {
  address &= 0x7FFFFFF;
  if (address >= 0x2000000 && address < 0x5900000) {
    return ScuBus::A;
  }
  if (address >= 0x5A00000 && address < 0x5FC0000) {
    return ScuBus::B;
  }
  return address >= 0x6000000 ? ScuBus::Work : ScuBus::None;
}

// The processor for geometry inside the Saturn's SCU: 256 instructions of 32 bits, each with up to six parts at once,
// and four banks of 64 words. It has half of the SH-2's clock. `Memory` is what its transfers reach:
//   std::uint32_t scu_read(std::uint32_t address, int bytes);
//   void scu_write(std::uint32_t address, std::uint32_t value, int bytes);
class ScuDsp {
public:
  void power_on() { *this = {}; }
  void reset();

  [[nodiscard]] bool running() const { return (executing_ || stepping_) && !paused_; }
  // For so many of its own clocks, or until it stops. True if it has ended with an interrupt.
  template <class Memory>
  bool run(int clocks, Memory& memory);

  // The four ports. The program's and the data's memories are shut while it runs.
  [[nodiscard]] std::uint32_t read_control();
  void write_control(std::uint32_t value);
  void write_program(std::uint32_t value);
  void set_data_address(std::uint8_t value) { data_address_ = value; }
  [[nodiscard]] std::uint32_t read_data();
  void write_data(std::uint32_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint64_t k48 = 0xFFFFFFFFFFFF;
  static constexpr std::uint32_t kReach = 0x7FFFFFF;
  static constexpr int kToProgram = 4;

  // A bank is counted on once at an instruction's end, however many of its parts have used it.
  struct Used {
    std::uint8_t read = 0;    // by bits: whose word has been on a bus
    std::uint8_t counted = 0; // by bits: whose address goes on
  };

  void next();
  void calculate(int operation);
  [[nodiscard]] bool holds(int condition) const;
  [[nodiscard]] std::uint32_t& word(int bank) {
    const auto at = static_cast<std::size_t>(bank);
    return data_[at][at_[at]];
  }
  void count(int bank) {
    auto& at = at_[static_cast<std::size_t>(bank)];
    at = (at + 1) & 63;
  }

  template <class Memory>
  void settle(int bank, Memory& memory) {
    if (moving_ && bank == bank_) {
      transfer(memory);
    }
  }
  template <class Memory>
  std::uint32_t source(int index, Used& used, Memory& memory);
  template <class Memory>
  void store(int index, std::uint32_t value, Used& used, Memory& memory);
  template <class Memory>
  void operate(std::uint32_t op, Memory& memory);
  template <class Memory>
  void load(std::uint32_t op, Memory& memory);
  template <class Memory>
  void start_transfer(std::uint32_t op, Memory& memory);
  template <class Memory>
  void transfer(Memory& memory);
  void jump(std::uint32_t op);
  void loop(std::uint32_t op);

  std::array<std::uint32_t, 256> program_{};
  std::array<std::array<std::uint32_t, 64>, 4> data_{};
  std::array<std::uint8_t, 4> at_{};
  bool executing_ = false, paused_ = false, ended_ = false, stepping_ = false;
  std::uint8_t pc_ = 0, data_address_ = 0;
  std::uint32_t fetched_ = 0;
  bool sign_ = false, zero_ = false, carry_ = false, overflow_ = false;
  std::uint64_t alu_ = 0, accumulator_ = 0, product_ = 0; // of 48 bits
  std::int32_t x_ = 0, y_ = 0;
  std::uint8_t top_ = 0;
  std::uint16_t loops_ = 0;
  bool repeating_ = false;

  bool moving_ = false, outward_ = false, hold_ = false;
  std::uint8_t length_ = 0;
  std::uint8_t bank_ = 0; // or the program
  std::uint32_t read_from_ = 0, write_to_ = 0, outside_ = 0, step_ = 0;
  std::uint8_t program_at_ = 0;
};

} // namespace vitrine::devices

#include "devices/soc/saturn_scu/scu_dsp.inl"
