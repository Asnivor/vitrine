// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scu/scu_dsp.cpp, include/ymir/hw/scu/scu_dsp.hpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/saturn_scu/scu_dsp.h"

#include <bit>
#include <span>

namespace vitrine::devices {

void ScuDsp::reset() {
  const auto program = program_;
  const auto data = data_;
  *this = {};
  program_ = program;
  data_ = data;
}

std::uint32_t ScuDsp::read_control() {
  const auto bit = [](bool on, unsigned at) { return on ? 1U << at : 0U; };
  const std::uint32_t value = pc_ | bit(executing_ && !paused_, 16) | bit(ended_, 18) | bit(overflow_, 19) |
                              bit(carry_, 20) | bit(zero_, 21) | bit(sign_, 22) | bit(moving_, 23);
  overflow_ = false;
  ended_ = false;
  return value;
}

void ScuDsp::write_control(std::uint32_t value) {
  const auto bit = [value](unsigned at) { return (value >> at & 1) != 0; };
  if (bit(15) && (!executing_ || paused_)) {
    pc_ = static_cast<std::uint8_t>(value);
    fetched_ = 0;
  }
  if (bit(25)) {
    paused_ = true;
  } else if (bit(26)) {
    paused_ = false;
  } else {
    executing_ = bit(16);
    stepping_ = bit(17);
  }
}

void ScuDsp::write_program(std::uint32_t value) {
  if (!executing_ || paused_) {
    program_[pc_++] = value;
  }
}

std::uint32_t ScuDsp::read_data() {
  if (executing_ && !paused_) {
    return 0xFFFFFFFF;
  }
  const std::uint8_t at = data_address_++;
  return data_[static_cast<std::size_t>(at >> 6)][static_cast<std::size_t>(at & 63)];
}

void ScuDsp::write_data(std::uint32_t value) {
  if (!executing_ || paused_) {
    const std::uint8_t at = data_address_++;
    data_[static_cast<std::size_t>(at >> 6)][static_cast<std::size_t>(at & 63)] = value;
  }
}

void ScuDsp::next() {
  if (repeating_) {
    if (loops_ == 0) {
      repeating_ = false;
      ++pc_;
    }
    loops_ = (loops_ - 1) & 0xFFF;
  } else {
    ++pc_;
  }
}

// Only the sum of 48 bits changes the upper sixteen.
void ScuDsp::calculate(int operation) {
  const auto a = static_cast<std::uint32_t>(accumulator_);
  const auto p = static_cast<std::uint32_t>(product_);
  std::uint32_t result = 0;
  switch (operation) {
  case 1:
    result = a & p;
    carry_ = false;
    break;
  case 2:
    result = a | p;
    carry_ = false;
    break;
  case 3:
    result = a ^ p;
    carry_ = false;
    break;
  case 4:
    result = a + p;
    carry_ = result < a;
    overflow_ = overflow_ || ((~(a ^ p) & (a ^ result)) >> 31) != 0;
    break;
  case 5:
    result = a - p;
    carry_ = a < p;
    overflow_ = overflow_ || (((a ^ p) & (a ^ result)) >> 31) != 0;
    break;
  case 6: {
    const std::uint64_t sum = accumulator_ + product_;
    zero_ = (sum & k48) == 0;
    sign_ = (sum >> 47 & 1) != 0;
    carry_ = (sum >> 48 & 1) != 0;
    overflow_ = overflow_ || ((~(accumulator_ ^ product_) & (accumulator_ ^ sum)) >> 47 & 1) != 0;
    alu_ = sum & k48;
    return;
  }
  case 8:
    result = a >> 1 | (a & 0x80000000);
    carry_ = (a & 1) != 0;
    break;
  case 9:
    result = std::rotr(a, 1);
    carry_ = (a & 1) != 0;
    break;
  case 10:
    result = a << 1;
    carry_ = a >> 31 != 0;
    break;
  case 11:
    result = std::rotl(a, 1);
    carry_ = a >> 31 != 0;
    break;
  case 15:
    result = std::rotl(a, 8);
    carry_ = (a >> 24 & 1) != 0;
    break;
  default:
    return;
  }
  zero_ = result == 0;
  sign_ = result >> 31 != 0;
  alu_ = (alu_ & ~std::uint64_t{0xFFFFFFFF}) | result;
}

// Any of the flags chosen by the lower four bits, or with bit 5 off none of them.
bool ScuDsp::holds(int condition) const {
  const bool any = ((condition & 1) != 0 && zero_) || ((condition & 2) != 0 && sign_) ||
                   ((condition & 4) != 0 && carry_) || ((condition & 8) != 0 && moving_);
  return any == ((condition & 32) != 0);
}

void ScuDsp::jump(std::uint32_t op) {
  next();
  const int condition = static_cast<int>(op >> 19 & 63);
  if ((op & 1U << 25) == 0 || condition == 0 || holds(condition)) {
    pc_ = static_cast<std::uint8_t>(op);
  }
}

void ScuDsp::loop(std::uint32_t op) {
  if ((op & 1U << 27) != 0) { // the next instruction over and over
    repeating_ = true;
    next();
    return;
  }
  if (loops_ != 0) {
    pc_ = top_;
  } else {
    next();
  }
  loops_ = (loops_ - 1) & 0xFFF;
}

void ScuDsp::sync_state(emu::StateArchive& archive) {
  archive.section("scu_dsp", 1, [&] {
    archive.sync_array("program", std::span(program_));
    for (auto& bank : data_) {
      archive.sync_array("data", std::span(bank));
    }
    archive.sync_array("at", std::span(at_));
    archive.sync("executing", executing_);
    archive.sync("paused", paused_);
    archive.sync("ended", ended_);
    archive.sync("stepping", stepping_);
    archive.sync("pc", pc_);
    archive.sync("data_address", data_address_);
    archive.sync("fetched", fetched_);
    archive.sync("sign", sign_);
    archive.sync("zero", zero_);
    archive.sync("carry", carry_);
    archive.sync("overflow", overflow_);
    archive.sync("alu", alu_);
    archive.sync("accumulator", accumulator_);
    archive.sync("product", product_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("top", top_);
    archive.sync("loops", loops_);
    archive.sync("repeating", repeating_);
    archive.sync("moving", moving_);
    archive.sync("outward", outward_);
    archive.sync("hold", hold_);
    archive.sync("length", length_);
    archive.sync("bank", bank_);
    archive.sync("read_from", read_from_);
    archive.sync("write_to", write_to_);
    archive.sync("outside", outside_);
    archive.sync("step", step_);
    archive.sync("program_at", program_at_);
  });
}

} // namespace vitrine::devices
