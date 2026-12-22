// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/dma_sound.h"

namespace vitrine::cores::atarist {
namespace {
constexpr int kRates[] = {6258, 12517, 25033, 50066};
constexpr int kRepeat = 2;
constexpr int kMono = 0x80;
constexpr int kTransferCycles = 16 * 8;
} // namespace

DmaSound::DmaSound(int frequency) : frequency_(frequency) { synth_.set_rates(frequency, emu::kAudioSampleRate); }

void DmaSound::reset() {
  registers_.fill(0);
  position_ = 0;
  end_ = 0;
  phase_ = 0;
  wire_cycles_ = 0;
}

unsigned DmaSound::address(int reg) const {
  return (registers_[reg] & 63) * 65536u + registers_[reg + 2] * 256u + (registers_[reg + 4] & 0xfe);
}

void DmaSound::reload() {
  position_ = address(kStart);
  end_ = address(kEnd);
}

std::uint8_t DmaSound::access(int reg, bool write, std::uint8_t value) {
  if (reg >= kCounter && reg <= kCounter + 4 && (reg & 1) != 0) {
    return static_cast<std::uint8_t>(position_ >> (kCounter + 4 - reg) * 4);
  }
  if (write && (reg < kData || wire_cycles_ == 0)) {
    const bool active = playing();
    registers_[reg] = value;
    if (reg == kControl && playing() && !active) {
      reload();
      phase_ = 0;
    }
    if (reg == kData + 1) {
      data_ = registers_[kData] * 256 + value;
      mask_ = registers_[kMask] * 256 + registers_[kMask + 1];
      command_ = 0;
      wire_cycles_ = kTransferCycles;
    }
  }
  return registers_[reg];
}

void DmaSound::shift_wire(int cycles) {
  // Hatari dmaSnd.c Microwire transfer. Software polls the rotating
  // mask until it returns to its initial value after sixteen clocks.
  const int before = (wire_cycles_ + 7) / 8;
  wire_cycles_ = std::max(0, wire_cycles_ - cycles);
  for (int i = before; i > (wire_cycles_ + 7) / 8; --i) {
    if ((mask_ & 0x8000) != 0) {
      command_ = ((command_ << 1) | (data_ >> 15)) & 0x7ff;
    }
    data_ = (data_ << 1) & 0xffff;
    mask_ = ((mask_ << 1) | (mask_ >> 15)) & 0xffff;
  }
  registers_[kData] = static_cast<std::uint8_t>(data_ >> 8);
  registers_[kData + 1] = static_cast<std::uint8_t>(data_);
  registers_[kMask] = static_cast<std::uint8_t>(mask_ >> 8);
  registers_[kMask + 1] = static_cast<std::uint8_t>(mask_);
  if (wire_cycles_ == 0) {
    mixer_.command(command_);
  }
}

void DmaSound::output(int time, int left, int right) {
  synth_.add_delta(time, left - left_, right - right_);
  left_ = left;
  right_ = right;
}

bool DmaSound::advance(int cycles, int time, std::span<const std::uint8_t> ram, devices::Mc68901& mfp) {
  if (wire_cycles_ > 0) {
    shift_wire(cycles);
  }
  if (!playing()) {
    if (left_ != 0 || right_ != 0) {
      output(time, 0, 0);
    }
    return false;
  }
  phase_ += cycles * kRates[registers_[kMode] & 3];
  if (phase_ < frequency_) {
    return false;
  }
  phase_ -= frequency_;
  const auto sample = [&] {
    const int value = position_ < ram.size() ? static_cast<std::int8_t>(ram[position_]) : 0;
    position_ = (position_ + 1) & 0x3fffff;
    return value * 128;
  };
  const int left = sample();
  const int right = (registers_[kMode] & kMono) != 0 ? left : sample();
  output(time, left, right);
  if (position_ == end_) {
    mfp.set_timer_input(0, false); // XSINT at the frame boundary
    if ((registers_[kControl] & kRepeat) != 0) {
      reload();
      mfp.set_timer_input(0, true);
    } else {
      registers_[kControl] &= 0xfe;
    }
    return true;
  }
  return false;
}

emu::AudioView DmaSound::finish(int cycles, emu::AudioView psg) {
  const auto dma = synth_.end_frame(cycles);
  for (std::size_t i = 0; i < dma.size(); ++i) {
    samples_[i] = mixer_.mix(i & 1, dma[i], psg.samples[i]);
  }
  return {std::span(samples_).first(dma.size())};
}

void DmaSound::sync_state(emu::StateArchive& archive) {
  archive.section("STE sound", 1, [&] {
    archive.sync_array("Registers", std::span(registers_));
    archive.sync("Position", position_);
    archive.sync("End", end_);
    archive.sync("Wire", wire_cycles_);
    archive.sync("Mask", mask_);
    archive.sync("Data", data_);
    archive.sync("Command", command_);
    archive.sync("Phase", phase_);
    archive.sync("Left", left_);
    archive.sync("Right", right_);
    synth_.sync_state(archive);
    mixer_.sync_state(archive);
  });
}
} // namespace vitrine::cores::atarist
