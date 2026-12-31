// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scsp/scsp_dsp.cpp, include/ymir/hw/scsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/emitter.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

class ScspDsp;

// The DSP's program as instructions of the host, in pieces of four steps, which belong to one slot of the chip. Each
// does what ScspDsp::step() would four times. A piece in which something is written to the sound memory isn't made, as
// the slot reads there between its steps.
class ScspDspCode {
public:
  static constexpr unsigned kSteps = 4;

  ScspDspCode();

  [[nodiscard]] bool available() const { return memory_.available(); }
  void make(const ScspDsp& dsp);
  void drop() { pieces_.fill(nullptr); }
  // Null where there is none. It wants the DSP and its memory.
  [[nodiscard]] recompiler::Frame at(unsigned step) const { return pieces_[step / kSteps]; }

private:
  void make_step(const ScspDsp& dsp, unsigned at, unsigned last);

  static constexpr std::size_t kCodeBytes = std::size_t{1} << 18;
  recompiler::CodeMemory memory_;
  recompiler::Emitter emitter_;
  std::array<recompiler::Frame, 32> pieces_{};
};

} // namespace vitrine::devices
