// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Tim Douglas
// Derived from: MAME @ db241df3f0 src/devices/sound/asc.cpp and asc.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/asc/asc.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int kFifoMask = AppleSoundChip::kBankSize - 1;
constexpr int kHalf = AppleSoundChip::kBankSize / 2;
constexpr int kNearlyFull = AppleSoundChip::kBankSize - 1;
constexpr std::uint32_t kPhaseMask = 0xffffff;
constexpr int kPhaseFraction = 15;
constexpr std::uint32_t kWaveMask = 0x1ff;
constexpr std::uint8_t kV8Version = 0xe8;

// Samples are unsigned about 0x80.
int signed_sample(std::uint8_t value) { return static_cast<int>(value) - 0x80; }

} // namespace

void AppleSoundChip::reset() {
  for (auto& bank : banks_) {
    bank.fill(0);
  }
  regs_.fill(0);
  phase_.fill(0);
  increment_.fill(0);
  fifos_ = {};
  levels_ = {};
  interrupt_ = false;
  if (model_ == Model::kV8) {
    regs_[kMode] = kFifo;
    regs_[kFifoStatus] = kEmptyOrFull;
  }
}

void AppleSoundChip::push(std::size_t bank, std::uint8_t value) {
  Fifo& fifo = fifos_[bank];
  banks_[bank][fifo.write] = value;
  fifo.write = static_cast<std::uint16_t>((fifo.write + 1) & kFifoMask);
  fifo.count = static_cast<std::uint16_t>(std::min<int>(fifo.count + 1, kBankSize));
  if (model_ == Model::kV8) {
    update_v8_status();
    interrupt_ = interrupt_ && regs_[kFifoStatus] != 0;
    return;
  }
  const std::size_t shift = 2 * bank;
  if (fifo.count < kHalf) {
    regs_[kFifoStatus] &= static_cast<std::uint8_t>(~(kEmptyOrFull << shift));
    return;
  }
  regs_[kFifoStatus] &= static_cast<std::uint8_t>(~(kHalfEmpty << shift));
  if (fifo.count >= kNearlyFull) {
    regs_[kFifoStatus] |= static_cast<std::uint8_t>(kEmptyOrFull << shift);
    interrupt_ = true;
  }
}

// The next sample, or the present level again if the FIFO is empty.
int AppleSoundChip::pop(std::size_t bank, int level) {
  Fifo& fifo = fifos_[bank];
  if (fifo.count == 0) {
    return level;
  }
  const int sample = signed_sample(banks_[bank][fifo.read]);
  fifo.read = static_cast<std::uint16_t>((fifo.read + 1) & kFifoMask);
  --fifo.count;
  return sample;
}

void AppleSoundChip::tick() {
  if (model_ == Model::kV8) {
    const int sample = pop(0, levels_.left);
    levels_ = {sample, sample};
    update_v8_status();
    interrupt_ = interrupt_ || (regs_[kFifoStatus] & kHalfEmpty) != 0;
    return;
  }
  switch (regs_[kMode] & 3) {
  case kFifo:
    tick_fifo();
    break;
  case kWavetable:
    tick_wavetable();
    break;
  default: // off: the outputs stay where they are
    break;
  }
}

// The V8's status always tells how the FIFO stands: the LC's ROM fills it for the start-up chime until it is full.
void AppleSoundChip::update_v8_status() {
  const int count = fifos_[0].count;
  const bool empty_or_full = count == 0 || count >= kNearlyFull;
  regs_[kFifoStatus] =
      static_cast<std::uint8_t>((count < kHalf ? kHalfEmpty : 0) | (empty_or_full ? kEmptyOrFull : 0));
}

void AppleSoundChip::tick_fifo() {
  const std::size_t banks = stereo() ? 2 : 1;
  for (std::size_t bank = 0; bank < banks; ++bank) {
    const int count = fifos_[bank].count;
    const int sample = pop(bank, bank == 0 ? levels_.left : levels_.right);
    if (bank == 0) {
      levels_.left = sample;
    }
    levels_.right = sample;
    // half empty: told once, as the count falls through the middle
    if (count == kHalf - 1) {
      const std::size_t shift = 2 * bank;
      regs_[kFifoStatus] |= static_cast<std::uint8_t>(kHalfEmpty << shift);
      regs_[kFifoStatus] &= static_cast<std::uint8_t>(~(kEmptyOrFull << shift));
      interrupt_ = true;
    }
  }
}

void AppleSoundChip::tick_wavetable() {
  int sum = 0;
  for (std::size_t voice = 0; voice < kVoices; ++voice) {
    phase_[voice] = (phase_[voice] + increment_[voice]) & kPhaseMask;
    const std::size_t place = ((phase_[voice] >> kPhaseFraction) & kWaveMask) + (voice & 1) * kHalf;
    sum += signed_sample(banks_[voice / 2][place]);
  }
  levels_ = {sum, sum};
}

std::uint8_t AppleSoundChip::peek(int address) const {
  if (address < kRegisters) {
    return banks_[address < kBankSize ? 0 : 1][static_cast<std::size_t>(address & kFifoMask)];
  }
  const int reg = address - kRegisters;
  if (reg == kVersion) {
    return model_ == Model::kV8 ? kV8Version : 0;
  }
  if (model_ == Model::kV8) {
    switch (reg) {
    case kMode:
    case kControl:
    case kFifoMode:
      return 1;
    case kWavetableControl:
    case kClockRate:
    case kBatmanControl:
      return 0;
    default:
      break;
    }
  }
  if (reg >= kWavetables && reg < kWavetablesEnd) {
    const std::uint32_t value = ((reg & 4) == 0 ? phase_ : increment_)[voice_of(reg)];
    return static_cast<std::uint8_t>(value >> (8 * (3 - (reg & 3))));
  }
  return regs_[static_cast<std::size_t>(reg)];
}

std::uint8_t AppleSoundChip::read(int address) {
  const std::uint8_t value = peek(address);
  if (address == kRegisters + kFifoStatus) {
    if (model_ == Model::kV8) {
      // the V8's bits stay, and hold the interrupt while the FIFO is below half
      interrupt_ = interrupt_ && (value & kHalfEmpty) != 0;
    } else {
      regs_[kFifoStatus] = 0;
      interrupt_ = false;
    }
  }
  return value;
}

void AppleSoundChip::write(int address, std::uint8_t value) {
  if (address >= kRegisters) {
    write_register(address - kRegisters, value);
    return;
  }
  const std::size_t bank = address < kBankSize ? 0 : 1;
  if (model_ == Model::kV8) {
    if (bank == 0) {
      push(0, value);
    }
    return;
  }
  if ((regs_[kMode] & 3) != kFifo) {
    banks_[bank][static_cast<std::size_t>(address & kFifoMask)] = value;
  } else if (bank == 0 || stereo()) {
    push(bank, value);
  }
}

void AppleSoundChip::write_register(int reg, std::uint8_t value) {
  if (reg >= kWavetables && reg < kWavetablesEnd) {
    std::uint32_t& place = ((reg & 4) == 0 ? phase_ : increment_)[voice_of(reg)];
    const int shift = 8 * (3 - (reg & 3));
    place = ((place & ~(std::uint32_t{0xff} << shift)) | (static_cast<std::uint32_t>(value) << shift)) & kPhaseMask;
    return;
  }
  const bool v8 = model_ == Model::kV8;
  switch (reg) {
  case kVersion:
    return;
  case kMode:
    if (v8) {
      return;
    }
    value &= 3;
    if (value != regs_[kMode]) {
      fifos_ = {};
    }
    break;
  case kFifoMode:
    if ((value & 0x80) != 0) { // clear the FIFOs
      fifos_ = {};
      if (v8) {
        update_v8_status();
      } else {
        regs_[kFifoStatus] |= static_cast<std::uint8_t>(kEmptyOrFull | (kEmptyOrFull << 2));
      }
    }
    break;
  case kFifoStatus:
    if (v8) {
      return;
    }
    // Flags written back raise the interrupt again: the Macintosh II's SwapMMUMode does it, after a write to VIA2's
    // port B has cleared the interrupt that was waiting there.
    regs_[kFifoStatus] = value & 0x0f;
    interrupt_ = interrupt_ || regs_[kFifoStatus] != 0;
    return;
  default:
    break;
  }
  regs_[static_cast<std::size_t>(reg)] = value;
}

void AppleSoundChip::sync_state(emu::StateArchive& archive) {
  archive.section("AppleSoundChip", 1, [&] {
    archive.sync_array("BankA", std::span(banks_[0]));
    archive.sync_array("BankB", std::span(banks_[1]));
    for (Fifo& fifo : fifos_) {
      archive.sync("Read", fifo.read);
      archive.sync("Write", fifo.write);
      archive.sync("Count", fifo.count);
    }
    archive.sync_array("Registers", std::span(regs_));
    archive.sync_array("Phase", std::span(phase_));
    archive.sync_array("Increment", std::span(increment_));
    archive.sync("Left", levels_.left);
    archive.sync("Right", levels_.right);
    archive.sync("Interrupt", interrupt_);
  });
  if (archive.is_reading()) {
    for (Fifo& fifo : fifos_) { // indices from a file
      fifo.read &= kFifoMask;
      fifo.write &= kFifoMask;
    }
  }
}

} // namespace vitrine::devices
