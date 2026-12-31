// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scsp/scsp_dsp.cpp, include/ymir/hw/scsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/sound/scsp/scsp_dsp_code.h"

#include "devices/sound/scsp/scsp_dsp.h"

#include <algorithm>

namespace vitrine::devices {

using recompiler::Emitter;
using recompiler::Math;
using recompiler::Operand;
using recompiler::Size;
using recompiler::When;
using recompiler::Width;

namespace {

constexpr std::uint32_t kKeepsInput = 0x32; // from here on the input stays what it is

Operand number(std::intptr_t value) { return Emitter::number(value); }
// What stays in the host's registers over the four steps. Signed numbers fill the whole register.
Operand state() { return Emitter::saved(0); }
Operand memory() { return Emitter::saved(1); }
Operand decrement() { return Emitter::saved(2); }
Operand shifter() { return Emitter::saved(3); }
Operand input() { return Emitter::saved(4); }
Operand temps() { return Emitter::saved(5); }

} // namespace

ScspDspCode::ScspDspCode() : memory_(Emitter::supported() ? kCodeBytes : 0) {}

void ScspDspCode::make(const ScspDsp& dsp) {
  drop();
  memory_.drop();
  const auto writes = [&dsp](unsigned step) { return dsp.program_[step % dsp.program_.size()].writes_memory; };
  const auto place = [&dsp](const auto& member) {
    return Emitter::at(state(), reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&dsp));
  };
  constexpr unsigned kRound = 128;
  for (unsigned first = 0; first < dsp.length_; first += kSteps) {
    // What one step asks for is done in the next, or in the one after it if that also reads.
    if (writes(first + kRound - 2) || writes(first + kRound - 1) || writes(first) || writes(first + 1) ||
        writes(first + 2)) {
      continue;
    }
    Emitter& e = emitter_;
    const unsigned last = std::min(first + kSteps, dsp.length_) - 1;
    e.begin(true);
    e.move(Size::kU16, decrement(), place(dsp.decrement_));
    e.move(Size::k32, shifter(), place(dsp.shifter_));
    e.move(Size::kS32, input(), place(dsp.input_));
    e.math(Math::kAdd, Width::k64, temps(), state(), number(place(dsp.temp_).value));
    const ScspDsp::Instruction* reads = nullptr;
    for (unsigned at = first; at <= last; ++at) {
      make_step(dsp, at, last);
      reads = dsp.program_[at].reads_memory ? &dsp.program_[at] : reads;
    }
    e.move(Size::k32, place(dsp.shifter_), shifter());
    e.move(Size::k32, place(dsp.input_), input());
    e.move(Size::kU8, place(dsp.reads_), number(dsp.program_[last].reads_memory ? 1 : 0));
    e.move(Size::kU8, place(dsp.writes_), number(dsp.program_[last].writes_memory ? 1 : 0));
    if (reads != nullptr) {
      e.move(Size::kU8, place(dsp.reads_whole_), number(reads->whole ? 1 : 0));
    }
    e.leave();
    if (const void* const code = e.finish(memory_); code != nullptr) {
      pieces_[first / kSteps] = recompiler::as_frame(code);
    }
  }
}

void ScspDspCode::make_step(const ScspDsp& dsp, unsigned at, unsigned last) {
  using Instruction = ScspDsp::Instruction;
  Emitter& e = emitter_;
  const auto place = [&dsp](const auto& member) {
    return Emitter::at(state(), reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&dsp));
  };
  // Of a register's lower 32 bits the lowest so many, with their sign
  const auto extend = [&e](Operand value, int bits, int doubled = 0) {
    constexpr int kWidth = 32;
    e.math(Math::kShiftLeft, Width::k32, value, value, number(kWidth - bits));
    e.math(Math::kShiftRightSigned, Width::k32, value, value, number(kWidth - bits - doubled));
  };
  const auto shifts = [](const Instruction& step) {
    return step.writes_effect || step.writes_temp || step.writes_memory || step.latches_fraction ||
           (step.latches_address && step.shift == 3);
  };
  const auto loads = [](const Instruction& step) { return step.input_read < kKeepsInput; };
  const Instruction& now = dsp.program_[at];
  const Instruction* const next = at < last ? &dsp.program_[at + 1] : nullptr;
  const Instruction& before = dsp.program_[(at + dsp.program_.size() - 1) % dsp.program_.size()];
  // A sum that the next step doesn't look at is lost.
  const bool sums = next == nullptr || shifts(*next) || (next->adds_shifter && !next->zero);
  const bool wants_temp = sums && (!now.x_input || (!now.zero && !now.adds_shifter));
  const bool wants_input = now.latches_y || (now.latches_address && now.shift != 3) || (sums && now.x_input);
  const Operand r0 = Emitter::scratch(0), product = Emitter::scratch(1), r2 = Emitter::scratch(2);
  const Operand shifted = Emitter::scratch(3), temp = Emitter::scratch(4), r5 = Emitter::scratch(5);

  if (loads(now) && (wants_input || next == nullptr || !loads(*next))) {
    if (now.input_read < 0x20) {
      e.move(Size::kS32, input(), place(dsp.sound_[now.input_read]));
    } else if (now.input_read < 0x30) { // of the half that isn't being filled
      e.move(Size::kU8, r0, place(dsp.half_));
      e.math(Math::kXor, Width::k64, r0, r0, number(16));
      e.math(Math::kShiftLeft, Width::k64, r0, r0, number(2));
      e.math(Math::kAdd, Width::k64, r0, r0, state());
      e.move(Size::kS32, input(), Emitter::at(r0, place(dsp.mix_[now.input_read & 15U]).value));
      e.math(Math::kShiftLeft, Width::k64, input(), input(), number(4));
    } else {
      e.move(Size::kS16, input(), place(dsp.inputs_[now.input_read & 1U]));
      e.math(Math::kShiftLeft, Width::k64, input(), input(), number(8));
    }
  }
  if (wants_temp) {
    e.math(Math::kAdd, Width::k64, temp, decrement(), number(now.temp_read));
    e.math(Math::kAnd, Width::k64, temp, temp, number(0x7F));
    e.move(Size::kS32, temp, Emitter::at(temps(), temp, 2));
  }
  if (sums) {
    constexpr int kSpare = 64 - 13; // y has 13 bits
    switch (now.y_select) {
    case 0:
      e.move(Size::kU16, product, place(dsp.fraction_));
      break;
    case 1:
      e.move(Size::kU16, product, place(dsp.coefficients_[now.coefficient]));
      break;
    case 2:
      e.move(Size::kU32, product, place(dsp.y_));
      e.math(Math::kShiftRight, Width::k64, product, product, number(11));
      break;
    default:
      e.move(Size::kU32, product, place(dsp.y_));
      e.math(Math::kShiftRight, Width::k64, product, product, number(4));
      e.math(Math::kAnd, Width::k64, product, product, number(0xFFF));
      break;
    }
    e.math(Math::kShiftLeft, Width::k64, product, product, number(kSpare));
    e.math(Math::kShiftRightSigned, Width::k64, product, product, number(kSpare));
    e.math(Math::kMultiply, Width::k64, product, product, now.x_input ? input() : temp);
    e.math(Math::kShiftRightSigned, Width::k64, product, product, number(12));
  }
  if (now.latches_y) {
    e.math(Math::kAnd, Width::k32, r0, input(), number(0xFF'FFFF));
    e.move(Size::k32, place(dsp.y_), r0);
  }
  if (shifts(now)) {
    constexpr std::int32_t kMost = 0x7F'FFFF, kLeast = -0x80'0000;
    e.move(Size::k32, shifted, shifter());
    extend(shifted, 26, now.shift == 1 || now.shift == 2 ? 1 : 0);
    if ((now.shift & 2) == 0) {
      e.move(Size::k32, r0, number(kMost));
      e.compare(Width::k32, shifted, number(kMost), When::kGreater);
      e.select(When::kGreater, shifted, r0, shifted);
      e.move(Size::k32, r0, number(kLeast));
      e.compare(Width::k32, shifted, number(kLeast), When::kLess);
      e.select(When::kLess, shifted, r0, shifted);
    } else {
      extend(shifted, 24);
    }
  }
  if (now.latches_fraction) {
    e.math(Math::kShiftRight, Width::k32, r0, shifted, number(now.shift == 3 ? 0 : 11));
    e.math(Math::kAnd, Width::k32, r0, r0, number(now.shift == 3 ? 0xFFF : 0x1FFF));
    e.move(Size::kU16, place(dsp.fraction_), r0);
  }
  if (sums) {
    if (!now.zero) {
      e.math(now.negates ? Math::kSubtract : Math::kAdd, Width::k32, product, product,
             now.adds_shifter ? shifter() : temp);
    }
    e.math(Math::kAnd, Width::k32, shifter(), product, number(0x3FF'FFFF));
  }
  if (now.writes_effect) {
    e.math(Math::kShiftRight, Width::k32, r0, shifted, number(8));
    e.move(Size::kU16, place(dsp.effects_[now.effect]), r0);
  }
  if (now.writes_temp) {
    e.math(Math::kAdd, Width::k64, r2, decrement(), number(now.temp_write));
    e.math(Math::kAnd, Width::k64, r2, r2, number(0x7F));
    e.move(Size::k32, Emitter::at(temps(), r2, 2), shifted);
  }
  if (now.writes_input) {
    e.move(Size::k32, r0, place(dsp.read_value_));
    extend(r0, 24);
    e.move(Size::k32, place(dsp.sound_[now.input_write]), r0);
  }
  if (before.reads_memory) {
    constexpr int kWords = 0x40000;
    e.move(Size::kU32, r0, place(dsp.memory_address_));
    e.move(Size::k32, r2, number(0));
    const recompiler::Jump nothing = e.jump_if(When::kNotBelow, Width::k32, r0, number(kWords));
    e.move(Size::kU16, r2, Emitter::at(memory(), r0, 1));
    e.turn_bytes(Size::kU16, r2, r2);
    e.here(nothing);
    if (before.whole) {
      e.math(Math::kShiftLeft, Width::k32, r2, r2, number(8));
      e.move(Size::k32, place(dsp.read_value_), r2);
    } else { // as from_float()
      constexpr int kMostShift = 11, kSpare = 8;
      e.math(Math::kShiftRight, Width::k32, product, r2, number(11));
      e.math(Math::kAnd, Width::k32, product, product, number(15));
      e.compare(Width::k32, product, number(kMostShift + 1), When::kBelow);
      e.set(r5, When::kBelow);
      e.math(Math::kShiftLeft, Width::k32, r5, r5, number(11));
      e.math(Math::kAnd, Width::k32, r0, r2, number(0x7FF));
      e.math(Math::kOr, Width::k32, r0, r0, r5);
      e.math(Math::kShiftLeft, Width::k32, r0, r0, number(kMostShift + kSpare));
      extend(r2, 16);
      e.math(Math::kShiftRightSigned, Width::k32, r2, r2, number(16));
      e.math(Math::kAnd, Width::k32, r2, r2, number(static_cast<std::int32_t>(0xC000'0000U)));
      e.math(Math::kXor, Width::k32, r0, r0, r2);
      e.move(Size::k32, r5, number(kMostShift));
      e.compare(Width::k32, product, number(kMostShift), When::kAbove);
      e.select(When::kAbove, product, r5, product);
      e.math(Math::kAdd, Width::k32, product, product, number(kSpare));
      e.math(Math::kShiftRightSigned, Width::k32, r0, r0, product);
      e.math(Math::kAnd, Width::k32, r0, r0, number(0xFF'FFFF));
      e.move(Size::k32, place(dsp.read_value_), r0);
    }
  }
  if (now.reads_memory || now.writes_memory || next == nullptr) {
    e.move(Size::kU16, r0, place(dsp.addresses_[now.address]));
    if (now.next_address) {
      e.math(Math::kAdd, Width::k32, r0, r0, number(1));
    }
    if (now.adds_address) {
      e.move(Size::kU16, r2, place(dsp.address_));
      extend(r2, 12);
      e.math(Math::kAdd, Width::k32, r0, r0, r2);
    }
    e.move(Size::kU16, r2, place(dsp.ring_));
    if (now.table) {
      e.math(Math::kAnd, Width::k32, r0, r0, number(0xFFFF));
    } else {
      e.math(Math::kAdd, Width::k32, r0, r0, decrement());
      e.math(Math::kShiftRight, Width::k32, product, r2, number(7));
      e.math(Math::kAnd, Width::k32, product, product, number(3));
      e.move(Size::k32, r5, number(0x2000));
      e.math(Math::kShiftLeft, Width::k32, r5, r5, product);
      e.math(Math::kSubtract, Width::k32, r5, r5, number(1));
      e.math(Math::kAnd, Width::k32, r0, r0, r5);
    }
    e.math(Math::kAnd, Width::k32, r2, r2, number(0x7F));
    e.math(Math::kShiftLeft, Width::k32, r2, r2, number(12));
    e.math(Math::kAdd, Width::k32, r0, r0, r2);
    e.math(Math::kAnd, Width::k32, r0, r0, number(0x7'FFFF));
    e.move(Size::k32, place(dsp.memory_address_), r0);
  }
  if (now.latches_address) {
    e.math(Math::kShiftRight, Width::k32, r0, now.shift == 3 ? shifted : input(), number(now.shift == 3 ? 12 : 16));
    e.math(Math::kAnd, Width::k32, r0, r0, number(0xFFF));
    e.move(Size::kU16, place(dsp.address_), r0);
  }
  if (now.writes_memory) {
    if (now.whole) {
      e.math(Math::kShiftRight, Width::k32, r0, shifted, number(8));
    } else {
      e.move(Size::kU32, r0, shifted);
      e.call(reinterpret_cast<const void*>(&ScspDsp::packed), 1);
    }
    e.move(Size::kU16, place(dsp.write_value_), r0);
  }
}

} // namespace vitrine::devices
