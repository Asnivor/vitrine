// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Tim Douglas
// Derived from: MAME @ db241df3f0 src/devices/sound/asc.cpp and asc.h, BSD-3-Clause (see easc.h)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/easc/easc.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int kRegisters = 0x800;
constexpr std::uint8_t kChipVersion = 0xb0;
constexpr std::uint8_t kRate44100 = 3;
constexpr std::uint16_t kFifoMask = EnhancedSoundChip::kFifoSize - 1;
constexpr std::uint16_t kHalf = EnhancedSoundChip::kFifoSize / 2;
constexpr std::uint16_t kNearlyFull = EnhancedSoundChip::kFifoSize - 1;
constexpr std::uint8_t kConverterOn = 0x80;
constexpr int kFormatMask = 3;
constexpr int kBlockSamples = 28;
constexpr std::uint32_t kWhole = 0x10000;

} // namespace

void EnhancedSoundChip::reset() {
  channels_ = {};
  registers_.fill(0);
  registers_[kInterruptOff] = registers_[kInterruptOff + kNextChannel] = 1;
  interrupt_ = false;
}

void EnhancedSoundChip::clear_fifos() {
  for (Channel& channel : channels_) {
    channel.read = channel.write = channel.count = 0;
  }
}

void EnhancedSoundChip::set_status(std::size_t index, std::uint8_t bits, bool on) {
  const auto mask = static_cast<std::uint8_t>(bits << (2 * index));
  if (on) {
    registers_[kFifoStatus] |= mask;
  } else {
    registers_[kFifoStatus] &= static_cast<std::uint8_t>(~mask);
  }
}

void EnhancedSoundChip::push(std::size_t index, std::uint8_t value) {
  Channel& channel = channels_[index];
  channel.fifo[channel.write] = value;
  channel.write = (channel.write + 1) & kFifoMask;
  channel.count = std::min<std::uint16_t>(channel.count + 1, kFifoSize);
  if (channel.count < kHalf) {
    set_status(index, kEmptyOrFull, false);
    return;
  }
  set_status(index, kHalfEmpty, false);
  if (channel.count >= kNearlyFull) {
    set_status(index, kEmptyOrFull, true);
  }
}

// The next byte. Compressed sound runs on through an empty FIFO's old bytes.
std::uint8_t EnhancedSoundChip::pop(std::size_t index) {
  Channel& channel = channels_[index];
  const std::uint8_t value = channel.fifo[channel.read];
  const std::uint16_t count = channel.count;
  if (count != 0) {
    channel.read = (channel.read + 1) & kFifoMask;
    --channel.count;
  }
  set_status(index, kHalfEmpty, count < kHalf);
  set_status(index, kEmptyOrFull, count == 0);
  if (count < kHalf && (reg(kInterruptOff, index) & 1) == 0) {
    interrupt_ = true;
  }
  return value;
}

// The next sample of compressed sound: blocks of 28 with a byte before them that names a filter and a shift.
int EnhancedSoundChip::decode(std::size_t index, int format) {
  Channel& channel = channels_[index];
  if (channel.block_place == 0) {
    channel.parameters = pop(index);
    channel.byte_place = 0;
  }
  const int filter = kFilters + static_cast<int>(index) * kNextChannel + ((channel.parameters >> 4) & 3) * 2;
  const int shift = std::min(channel.parameters & 0x0f, 12);
  const auto first = static_cast<std::int8_t>(registers_[static_cast<std::size_t>(filter) + 1]);
  const auto second = static_cast<std::int8_t>(registers_[static_cast<std::size_t>(filter)]);

  // 8, 4 or 2 bits a sample, the lowest of a byte first
  const int bits = 16 >> format;
  if (channel.byte_place == 0) {
    channel.byte = pop(index);
  }
  const int field = (channel.byte >> (channel.byte_place * bits)) & ((1 << bits) - 1);
  channel.byte_place = static_cast<std::uint8_t>((channel.byte_place + 1) % (8 / bits));
  const auto raw = static_cast<std::int16_t>(static_cast<std::uint16_t>(field << (16 - bits)));

  constexpr int kFraction = 6;
  constexpr int kRound = 1 << (kFraction - 1);
  const int predicted = (first * channel.last + second * channel.before_last + kRound) >> kFraction;
  const int sample = std::clamp((raw >> shift) + predicted, -32768, 32767);
  channel.before_last = channel.last;
  channel.last = sample;
  channel.block_place = static_cast<std::uint8_t>((channel.block_place + 1) % kBlockSamples);
  return sample;
}

void EnhancedSoundChip::tick() {
  if ((registers_[kMode] & 1) == 0) {
    set_status(1, kHalfEmpty, true); // (off, it tells of a half-empty second FIFO; the outputs stay where they are)
    return;
  }
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    Channel& channel = channels_[index];
    std::uint32_t samples = 1;
    if ((reg(kFormat, index) & kConverterOn) != 0) {
      channel.phase += channel.step;
      samples = channel.phase / kWhole;
      channel.phase %= kWhole;
    }
    const int format = reg(kFormat, index) & kFormatMask;
    for (; samples != 0; --samples) {
      if (format != 0) {
        channel.level = decode(index, format);
        continue;
      }
      const bool empty = channel.count == 0;
      const int sample = (static_cast<int>(pop(index)) - 0x80) * 256;
      channel.level = empty ? channel.level : sample; // an empty FIFO leaves the output where it is
    }
  }
}

std::uint8_t EnhancedSoundChip::peek(int address) const {
  if (address < kRegisters) {
    const Channel& channel = channels_[address < static_cast<int>(kFifoSize) ? 0 : 1];
    return channel.fifo[static_cast<std::size_t>(address & kFifoMask)];
  }
  switch (address - kRegisters) {
  case kVersion:
    return kChipVersion;
  case kClockRate:
    return kRate44100;
  default:
    return registers_[static_cast<std::size_t>(address - kRegisters)];
  }
}

std::uint8_t EnhancedSoundChip::read(int address) {
  const std::uint8_t value = peek(address);
  // Reading the status ends the interrupt, unless the second FIFO is still below half; the bits stay.
  if (address == kRegisters + kFifoStatus && (value & (kHalfEmpty << 2)) == 0) {
    interrupt_ = false;
  }
  return value;
}

void EnhancedSoundChip::write(int address, std::uint8_t value) {
  if (address >= kRegisters) {
    write_register(address - kRegisters, value);
  } else {
    push(address < static_cast<int>(kFifoSize) ? 0 : 1, value);
  }
}

void EnhancedSoundChip::write_register(int which, std::uint8_t value) {
  const std::size_t channel = which >= kRateHigh + kNextChannel ? 1 : 0;
  const auto place = static_cast<std::size_t>(which);
  switch (which) {
  case kVersion:
  case kControl:
  case kClockRate:
  case kFifoStatus:
    return;
  case kMode:
    if ((value & 1) != registers_[kMode]) {
      clear_fifos();
    }
    registers_[kMode] = value & 1;
    set_status(1, kEmptyOrFull, true);
    return;
  case kFifoMode:
    if ((value & 0x80) != 0) {
      clear_fifos();
      set_status(0, kEmptyOrFull, true);
      set_status(1, kEmptyOrFull, true);
    }
    break;
  case kTest:
    registers_[kFifoStatus] |= 0x0f;
    interrupt_ = true;
    break;
  case kInterruptOff:
  case kInterruptOff + kNextChannel:
    value &= 1;
    if (value != 0) {
      interrupt_ = false;
    } else if (registers_[place] != 0 && (registers_[kFifoStatus] & (kHalfEmpty << (2 * channel))) != 0) {
      interrupt_ = true;
    }
    break;
  default:
    break;
  }
  registers_[place] = value;
  if (which == kRateHigh + static_cast<int>(channel) * kNextChannel ||
      which == kRateLow + static_cast<int>(channel) * kNextChannel) {
    channels_[channel].step = ((std::uint32_t{reg(kRateHigh, channel)} << 8) | reg(kRateLow, channel)) + 1;
  }
}

void EnhancedSoundChip::sync_state(emu::StateArchive& archive) {
  archive.section("EnhancedSoundChip", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync_array("Fifo", std::span(channel.fifo));
      archive.sync("Read", channel.read);
      archive.sync("Write", channel.write);
      archive.sync("Count", channel.count);
      archive.sync("Step", channel.step);
      archive.sync("Phase", channel.phase);
      archive.sync("Level", channel.level);
      archive.sync("Last", channel.last);
      archive.sync("BeforeLast", channel.before_last);
      archive.sync("Parameters", channel.parameters);
      archive.sync("BlockPlace", channel.block_place);
      archive.sync("Byte", channel.byte);
      archive.sync("BytePlace", channel.byte_place);
      if (archive.is_reading()) { // indices from a file
        channel.read &= kFifoMask;
        channel.write &= kFifoMask;
        channel.byte_place &= 3;
      }
    }
    archive.sync_array("Registers", std::span(registers_));
    archive.sync("Interrupt", interrupt_);
  });
}

} // namespace vitrine::devices
