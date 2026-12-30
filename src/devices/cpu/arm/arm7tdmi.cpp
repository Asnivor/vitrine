// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm7tdmi.h"

#include <span>
#include <utility>

namespace vitrine::devices {

unsigned Arm7State::bank_of(std::uint32_t psr) {
  switch (psr & kMode) {
  case kFiqMode:
    return 1;
  case kIrqMode:
    return 2;
  case kSupervisorMode:
    return 3;
  case kAbortMode:
    return 4;
  case kUndefinedMode:
    return 5;
  default:
    return 0;
  }
}

void Arm7State::change_bank(std::uint32_t mode) {
  const unsigned from = bank_of(cpsr_);
  const unsigned to = bank_of(mode);
  if (from == to) {
    return;
  }
  banked_[from] = {r_[kStack], r_[kLink]};
  r_[kStack] = banked_[to][0];
  r_[kLink] = banked_[to][1];
  if (from == 1 || to == 1) {
    for (std::size_t i = 0; i < fiq_high_.size(); ++i) {
      std::swap(r_[8 + i], fiq_high_[i]);
    }
  }
}

std::uint32_t& Arm7State::user_reg(unsigned index) {
  const unsigned bank = bank_of(cpsr_);
  if (bank != 0 && (index == kStack || index == kLink)) {
    return banked_[0][index - kStack];
  }
  if (bank == 1 && index >= 8 && index < kStack) {
    return fiq_high_[index - 8];
  }
  return r_[index];
}

void Arm7State::sync_state(emu::StateArchive& archive) {
  archive.sync_array("Registers", std::span(r_));
  archive.sync("CPSR", cpsr_);
  archive.sync_array("SPSR", std::span(spsr_));
  for (auto& bank : banked_) {
    archive.sync_array("Bank", std::span(bank));
  }
  archive.sync_array("FiqHigh", std::span(fiq_high_));
  for (Fetched& fetched : pipe_) {
    archive.sync("Fetched", fetched.word);
    archive.sync("Refused", fetched.aborted);
  }
}

} // namespace vitrine::devices
