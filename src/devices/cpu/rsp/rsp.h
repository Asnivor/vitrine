// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/rsp/pipeline.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices::rsp {

using Vector = std::array<std::uint16_t, 8>;

// N64brew, Reality Signal Processor, CPU Core. Everything observable
// lives here. The instruction cache below is only a view of IMEM.
struct State {
  std::array<std::uint32_t, 32> r{};
  std::array<Vector, 32> v{};
  std::array<std::int64_t, 8> accumulator{};
  std::uint16_t vco = 0, vcc = 0, vce = 0;
  std::uint16_t input = 0, output = 0;
  bool double_precision = false;
  std::uint32_t pc = 0;
  std::uint32_t next = 4;
  Pipeline pipeline;
  std::array<std::uint8_t, 4096> data{}, code{};
};

struct Instruction {
  unsigned op, rs, rt, rd, shift;
  std::uint32_t immediate;
};

constexpr Instruction decode(std::uint32_t word) {
  const unsigned major = word >> 26;
  // SPECIAL and REGIMM have their own function fields.
  const unsigned rt = (word >> 16) & 31;
  const unsigned op = major == 0 ? 64 + (word & 63) : major == 1 ? 128 + rt : major;
  return {op, (word >> 21) & 31, rt, (word >> 11) & 31, (word >> 6) & 31, word & 0xffff};
}

// What a transfer adds to its register.
constexpr std::uint32_t transfer_offset(const Instruction& i) {
  const unsigned scale = i.rd < 4 ? i.rd : (i.rd == 6 || i.rd == 7) ? 3 : 4;
  return (((i.immediate & 127) ^ 64) - 64) << scale;
}

class Processor {
public:
  void power() {
    state_ = {};
    all_changed();
  }
  const State& state() const { return state_; }
  void set_pc(std::uint32_t pc) {
    state_.pipeline = {};
    state_.pc = pc & 0xffc;
    state_.next = (state_.pc + 4) & 0xffc;
  }

  std::uint32_t word(std::uint32_t address) const {
    const auto& memory = (address & 4096) ? state_.code : state_.data;
    const auto offset = address & 0xffc;
    return (std::uint32_t{memory[offset]} << 24) | (memory[offset + 1] << 16) |
           (memory[offset + 2] << 8) | memory[offset + 3];
  }
  void write_byte(std::uint32_t address, std::uint8_t value) {
    if (address & 4096) {
      if (state_.code[address & 4095] == value) {
        return;
      }
      state_.code[address & 4095] = value;
      const auto slot = (address & 4095) >> 2;
      changed_from_ = std::min(changed_from_, slot);
      changed_to_ = std::max(changed_to_, slot);
      valid_[slot] = false;
      valid_[(slot - 1) & 1023] = false; // it knows whether this one pairs with it
    } else {
      state_.data[address & 4095] = value;
    }
  }

  template <class Archive>
  void sync_state(Archive& archive) {
    archive.sync_array("rsp_registers", std::span(state_.r));
    for (auto& reg : state_.v) {
      archive.sync_array("vector", std::span(reg));
    }
    archive.sync_array("accumulator", std::span(state_.accumulator));
    archive.sync("vco", state_.vco);
    archive.sync("vcc", state_.vcc);
    archive.sync("vce", state_.vce);
    archive.sync("div_in", state_.input);
    archive.sync("div_out", state_.output);
    archive.sync("div_double", state_.double_precision);
    archive.sync("rsp_pc", state_.pc);
    archive.sync("rsp_next", state_.next);
    auto& pipeline = state_.pipeline;
    archive.sync("rsp_single", pipeline.single);
    archive.sync("rsp_taken", pipeline.taken);
    archive.sync("rsp_redirect", pipeline.redirect);
    for (auto& stage : pipeline.history) {
      archive.sync("rsp_scalar_write", stage.scalar);
      archive.sync("rsp_vector_write", stage.vector);
      archive.sync("rsp_load", stage.load);
    }
    archive.sync_array("dmem", std::span(state_.data));
    archive.sync_array("imem", std::span(state_.code));
    if (archive.is_reading()) {
      all_changed();
    }
  }

  // How far into run() the instruction is that is asking the board for something.
  [[nodiscard]] unsigned elapsed() const { return elapsed_; }

  // The board owns HALT, single stepping and the SP and DP registers.
  // Give control back on BREAK or a control write even with time left.
  template <class Bus>
  unsigned run(Bus& bus, unsigned cycles, bool* stepped = nullptr) {
    return interpret(bus, cycles, 0, stepped, false).cycles;
  }

private:
  template <class Bus>
  friend class Recompiler;

  struct Ran {
    unsigned cycles;
    bool stopped;
  };
  // `before`: the cycles of this run() that are over already. With `pause` it also comes back where a jump has led.
  template <class Bus>
  Ran interpret(Bus& bus, unsigned cycles, unsigned before, bool* stepped, bool pause) {
    auto& pipeline = state_.pipeline;
    for (unsigned elapsed = 0; elapsed < cycles; ++elapsed) {
      elapsed_ = before + elapsed;
      if (pipeline.redirect) {
        pipeline.redirect = false;
        pipeline.advance();
        continue;
      }
      const auto& first = fetch(state_.pc);
      const auto& second = fetch(state_.next);
      const bool follows = state_.next == ((state_.pc + 4) & 0xffc);
      const bool pair =
          !stepped && !pipeline.single && (follows ? first.pairs_with_next : first.access.pairs(second.access));
      if (pipeline.blocked(first.access) || (pair && pipeline.blocked(second.access))) {
        pipeline.advance();
        continue;
      }
      const bool redirect = pipeline.taken;
      pipeline.taken = false;
      bool stop = execute(bus, first.instruction);
      state_.r[0] = 0;
      auto writes = first.access.writes;
      pipeline.single = first.access.branch;
      if (pair) {
        stop |= execute(bus, second.instruction);
        state_.r[0] = 0;
        writes.vector |= second.access.writes.vector;
        writes.scalar |= second.access.writes.scalar;
        writes.load |= second.access.writes.load;
        pipeline.single = second.access.branch;
      }
      pipeline.advance(writes);
      pipeline.redirect = redirect;
      if (redirect && (state_.pc & 4)) {
        pipeline.single = true;
      }
      if (stepped) {
        *stepped = true;
      }
      if (stop || stepped || (pause && redirect)) {
        return {elapsed + 1, stop};
      }
    }
    return {cycles, false};
  }

  struct Decoded {
    Instruction instruction;
    Access access;
    bool pairs_with_next = false;
  };

  void all_changed() {
    valid_.fill(false);
    changed_from_ = 0;
    changed_to_ = 1023;
  }
  const Decoded& fetch(unsigned pc) {
    const unsigned slot = (pc & 0xffc) >> 2;
    if (!valid_[slot]) {
      const auto made = [this](unsigned at) {
        const auto i = decode(word(4096 + 4 * (at & 1023)));
        return Decoded{i, access(i.op, i.rs, i.rt, i.rd, i.shift, i.immediate & 63)};
      };
      decoded_[slot] = made(slot);
      decoded_[slot].pairs_with_next = decoded_[slot].access.pairs(made(slot + 1).access);
      valid_[slot] = true;
    }
    return decoded_[slot];
  }

  static constexpr std::uint32_t extend(std::uint32_t value, unsigned sign) {
    return (value ^ sign) - sign;
  }
  std::uint32_t load(std::uint32_t address, unsigned count) const {
    std::uint32_t result = 0;
    for (unsigned i = 0; i < count; ++i) {
      result = (result << 8) | state_.data[(address + i) & 4095];
    }
    return result;
  }
  void store(std::uint32_t address, std::uint32_t value, unsigned count) {
    while (count) {
      state_.data[(address + --count) & 4095] = static_cast<std::uint8_t>(value);
      value >>= 8;
    }
  }
  template <class Bus>
  bool execute(Bus& bus, const Instruction& i);
  void transfer(const Instruction& i, std::uint32_t address);
  template <unsigned kind, bool writing>
  void move_bytes(const Instruction& i, std::uint32_t address);
  void cop2(const Instruction& i);
  void compute(const Instruction& i);
  template <unsigned op>
  void operate(const Instruction& i);
  void single_lane(const Instruction& i, const Vector& selected);

  State state_{};
  unsigned elapsed_ = 0; // of the present run() only
  std::array<Decoded, 1024> decoded_{};
  std::array<bool, 1024> valid_{};

  // For the recompiler: the words of IMEM that were written since it looked, the cycles that run() was given and those
  // that are left of them.
  std::uint32_t changed_from_ = 0, changed_to_ = 1023;
  std::uint32_t budget_ = 0, left_ = 0;
};

} // namespace vitrine::devices::rsp

#include "devices/cpu/rsp/scalar.inl"
#include "devices/cpu/rsp/transfers.inl"
#include "devices/cpu/rsp/vector.inl"
