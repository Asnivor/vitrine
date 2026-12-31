// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scsp/{scsp.cpp,scsp_slot.cpp}, include/ymir/hw/scsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/sound/scsp/scsp.h"

#include <algorithm>
#include <bit>

namespace vitrine::devices {
namespace {

constexpr std::uint16_t kSilent = 0x3FF, kFirstLevel = 0x280, kInaudible = 0x3C0;
constexpr std::uint8_t kNoScaling = 15;

enum Interrupt : unsigned { kTransferEnd = 4, kByHand = 5, kTimerA = 6, kEverySample = 10 };

template <unsigned Bits>
constexpr std::int32_t extend(std::uint32_t value) {
  return static_cast<std::int32_t>(value << (32 - Bits)) >> (32 - Bits);
}

// The octave is a number from -8 to 7; with the eighth bit turned over, one from 0 to 15.
constexpr int octave_of(unsigned bits) { return static_cast<int>(bits ^ 8U) - 8; }

// An envelope's step for each rate, over eight of its beats.
constexpr std::array<std::array<std::uint8_t, 8>, 4> kSlowSteps{
    {{0, 1, 0, 1, 0, 1, 0, 1}, {0, 1, 0, 1, 1, 1, 0, 1}, {0, 1, 1, 1, 0, 1, 1, 1}, {0, 1, 1, 1, 1, 1, 1, 1}}};
constexpr std::array<std::array<std::uint8_t, 8>, 4> kFastSteps{
    {{1, 1, 1, 1, 1, 1, 1, 1}, {1, 1, 1, 2, 1, 1, 1, 2}, {2, 1, 2, 1, 2, 1, 2, 1}, {1, 2, 2, 2, 1, 2, 2, 2}}};

unsigned envelope_step(unsigned rate, std::uint64_t samples) {
  constexpr unsigned kFast = 0x30, kFastest = 0x3C, kMost = 8;
  if (rate < 2) {
    return 0;
  }
  const unsigned shift = rate >= kFast ? 1 : 12 - rate / 4;
  if ((samples & ((1U << shift) - 1)) != 0) {
    return 0;
  }
  if (rate >= kFastest) {
    return kMost;
  }
  const auto beat = static_cast<std::size_t>(samples >> shift & 7);
  if (rate >= kFast) {
    return static_cast<unsigned>(kFastSteps[rate & 3][beat]) << (rate - kFast) / 4;
  }
  // The two slowest that move share one pattern.
  return kSlowSteps[rate & 3][beat];
}

constexpr std::array<std::uint16_t, 32> kWaveTimes{1020, 892, 764, 636, 508, 444, 380, 316, 252, 220, 188,
                                                   156,  124, 108, 92,  76,  60,  52,  44,  36,  28,  24,
                                                   20,   16,  12,  10,  8,   6,   4,   3,   2,   1};

} // namespace

// --- Registers -------------------------------------------------------------------------------------------------------

void Scsp::reset() {
  for (Slot& slot : slots_) {
    clear(slot);
  }
  dsp_.reset();
  stack_.fill(0);
  stack_at_ = slot_ = 0;
  noise_ = 1;
  samples_ = 0;
  key_asked_ = key_now_ = end_held_ = false;
  sum_.fill(0);
  output_.fill(0);
  volume_ = watched_ = 0;
  timers_.fill({});
  enabled_ = pending_ = host_enabled_ = host_pending_ = 0;
  levels_.fill(0);
  transfer_memory_ = 0;
  transfer_register_ = transfer_length_ = transfer_mode_ = 0;
}

void Scsp::clear(Slot& slot) {
  slot = {};
  slot.phase = Phase::Release;
  slot.level = slot.heard_level = kSilent;
  decode(slot);
}

void Scsp::decode(Slot& slot) {
  const auto& words = slot.registers;
  const auto bits = [&words](std::size_t word, unsigned at, unsigned count) {
    return static_cast<std::uint8_t>(words[word] >> at & ((1U << count) - 1));
  };
  const auto bit = [&words](std::size_t word, unsigned at) { return (words[word] >> at & 1) != 0; };
  constexpr std::array<std::uint16_t, 4> kTurned{0x0000, 0x7FFF, 0x8000, 0xFFFF};
  slot.start = static_cast<std::uint32_t>(bits(0, 0, 4)) << 16 | words[1];
  slot.eight_bits = bit(0, 4);
  slot.loop = static_cast<Loop>(bits(0, 5, 2));
  slot.source = static_cast<Source>(bits(0, 7, 2));
  slot.turned = kTurned[bits(0, 9, 2)];
  slot.key = bit(0, 11);
  slot.loop_start = words[2];
  slot.loop_end = words[3];
  slot.rates = {bits(4, 0, 5), bits(4, 6, 5), bits(4, 11, 5), bits(5, 0, 5)};
  slot.holds = bit(4, 5);
  slot.decay_level = bits(5, 5, 5);
  slot.scaling = bits(5, 10, 4);
  slot.links = bit(5, 14);
  slot.bypasses = bit(5, 15);
  slot.total_level = bits(6, 0, 8);
  slot.direct = bit(6, 8);
  slot.no_stack = bit(6, 9);
  slot.modulation_y = bits(7, 0, 6);
  slot.modulation_x = bits(7, 6, 6);
  slot.modulation_level = bits(7, 12, 4);
  slot.frequency = (words[8] & 0x7FF) ^ 0x400;
  slot.octave = bits(8, 11, 4);
  slot.tremolo = bits(9, 0, 3);
  slot.tremolo_shape = bits(9, 3, 2);
  slot.vibrato = bits(9, 5, 3);
  slot.vibrato_shape = bits(9, 8, 2);
  slot.wave_rate = bits(9, 10, 5);
  slot.resets_wave = bit(9, 15);
  slot.mix_level = bits(10, 0, 3);
  slot.mix_input = bits(10, 3, 4);
  slot.effect_pan = bits(11, 0, 5);
  slot.effect_level = bits(11, 5, 3);
  slot.direct_pan = bits(11, 8, 5);
  slot.direct_level = bits(11, 13, 3);
  slot.wrap = 0xFFFF'FFFF;
  if (bit(8, 15)) { // the lowest of these bits that the loop's end has
    for (const std::uint32_t size : {0x80U, 0x100U, 0x200U, 0x400U}) {
      if ((slot.loop_end & size) != 0) {
        slot.wrap &= size - 1;
      }
    }
  }
  // An attack that is too fast doesn't move.
  slot.stuck =
      slot.scaling != kNoScaling && slot.rates[0] + std::clamp(slot.scaling + octave_of(slot.octave), 0, 15) >= 0x20;
}

std::uint16_t Scsp::read(std::uint32_t offset) const {
  offset &= 0xFFE;
  if (offset < 0x400) {
    const std::size_t word = offset / 2 & 15;
    return word < 12 ? slots_[offset >> 5].registers[word] : std::uint16_t{0};
  }
  if (offset >= 0x700) {
    return dsp_.read(offset);
  }
  if (offset >= 0x600) {
    return offset < 0x680 ? static_cast<std::uint16_t>(stack_[offset / 2 & 63]) : std::uint16_t{0};
  }
  switch (offset) {
  case 0x404: // of the MIDI plug, which nothing is in: both its queues are empty
    return 0x0900;
  case 0x408: {
    const Slot& slot = slots_[watched_];
    return static_cast<std::uint16_t>(slot.heard_level >> 5 | static_cast<unsigned>(slot.phase) << 5 |
                                      (slot.sample >> 12 & 15) << 7);
  }
  case 0x416:
    return transfer_mode_;
  case 0x41E:
    return enabled_;
  case 0x420:
    return pending_;
  case 0x424:
  case 0x426:
  case 0x428:
    return levels_[(offset - 0x424) / 2];
  case 0x42A:
    return host_enabled_;
  case 0x42C:
    return host_pending_;
  default:
    return 0;
  }
}

void Scsp::write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  offset &= 0xFFE;
  value &= mask;
  const auto merge = [mask, value](std::uint16_t old) { return static_cast<std::uint16_t>((old & ~mask) | value); };
  constexpr std::uint16_t kInterrupts = 0x7FF, kHand = 1U << kByHand;
  if (offset < 0x400) {
    constexpr std::array<std::uint16_t, 12> kKept{0x0FFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
                                                  0x0FFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x00FF, 0xFFFF};
    constexpr std::uint16_t kKeys = 0x1000;
    const std::size_t word = offset / 2 & 15;
    if (word < kKept.size()) {
      Slot& slot = slots_[offset >> 5];
      slot.registers[word] = merge(slot.registers[word]) & kKept[word];
      key_asked_ = key_asked_ || (word == 0 && (value & kKeys) != 0);
      decode(slot);
    }
    return;
  }
  if (offset >= 0x700) {
    dsp_.write(offset, value, mask);
    return;
  }
  if (offset >= 0x600) {
    if (offset < 0x680) {
      std::int16_t& place = stack_[offset / 2 & 63];
      place = static_cast<std::int16_t>(merge(static_cast<std::uint16_t>(place)));
    }
    return;
  }
  const bool low = (mask & 0xFF) != 0, high = (mask & 0xFF00) != 0;
  switch (offset) {
  case 0x400:
    volume_ = low ? value & 15 : volume_;
    break;
  case 0x402:
    dsp_.set_ring(merge(dsp_.ring()));
    break;
  case 0x408:
    watched_ = high ? static_cast<std::uint8_t>(value >> 11) : watched_;
    break;
  case 0x412:
    transfer_memory_ = (transfer_memory_ & 0xF0000) | (merge(static_cast<std::uint16_t>(transfer_memory_)) & 0xFFFEU);
    break;
  case 0x414: {
    const std::uint16_t word = merge(static_cast<std::uint16_t>((transfer_memory_ >> 16) << 12 | transfer_register_));
    transfer_memory_ = (transfer_memory_ & 0xFFFF) | static_cast<std::uint32_t>(word >> 12) << 16;
    transfer_register_ = word & 0xFFE;
    break;
  }
  case 0x416: {
    const std::uint16_t word = merge(static_cast<std::uint16_t>(transfer_mode_ | transfer_length_));
    transfer_length_ = word & 0xFFE;
    transfer_mode_ = word & 0x7000;
    if (high) {
      transfer();
    }
    break;
  }
  case 0x418:
  case 0x41A:
  case 0x41C: {
    Timer& timer = timers_[(offset - 0x418) / 2];
    if (low) {
      timer.reload = static_cast<std::uint8_t>(value);
      timer.loads = true;
    }
    if (high) {
      timer.rate = value >> 8 & 7;
    }
    break;
  }
  case 0x41E:
    enabled_ = merge(enabled_) & kInterrupts;
    break;
  case 0x420:
    if (low) {
      pending_ = static_cast<std::uint16_t>((pending_ & ~kHand) | (value & kHand));
    }
    break;
  case 0x422:
    pending_ = static_cast<std::uint16_t>(pending_ & ~value);
    break;
  case 0x424:
  case 0x426:
  case 0x428:
    if (low) {
      levels_[(offset - 0x424) / 2] = static_cast<std::uint8_t>(value);
    }
    break;
  case 0x42A:
    host_enabled_ = merge(host_enabled_) & kInterrupts;
    break;
  case 0x42C:
    if (low) {
      host_pending_ = static_cast<std::uint16_t>((host_pending_ & ~kHand) | (value & kHand));
    }
    break;
  case 0x42E:
    host_pending_ = static_cast<std::uint16_t>(host_pending_ & ~value);
    break;
  default:
    break;
  }
}

void Scsp::raise(unsigned interrupt) {
  pending_ = static_cast<std::uint16_t>(pending_ | 1U << interrupt);
  host_pending_ = static_cast<std::uint16_t>(host_pending_ | 1U << interrupt);
}

// The highest level among those that wait. All from the eighth on share its level.
unsigned Scsp::interrupt_level() const {
  const unsigned waiting = static_cast<unsigned>(pending_) & enabled_;
  if (waiting == 0) {
    return 0;
  }
  unsigned asked = (waiting & 0xFF) | ((waiting & 0x700) != 0 ? 0x80U : 0U);
  unsigned level = 0;
  for (std::size_t bit = levels_.size(); bit-- > 0;) {
    if ((asked & levels_[bit]) != 0) {
      asked &= levels_[bit];
      level |= 1U << bit;
    }
  }
  return level;
}

// Between the memory and its own registers, all at once.
void Scsp::transfer() {
  constexpr std::uint16_t kZeroes = 0x4000, kToMemory = 0x2000, kGoes = 0x1000;
  if ((transfer_mode_ & kGoes) == 0) {
    return;
  }
  const bool zeroes = (transfer_mode_ & kZeroes) != 0, to_memory = (transfer_mode_ & kToMemory) != 0;
  const std::uint32_t count = transfer_length_ == 0 ? 0x800U : transfer_length_ / 2U;
  for (std::uint32_t index = 0; index < count; ++index) {
    const std::size_t place = transfer_memory_ & (kSpace - 2);
    if (to_memory) {
      const std::uint16_t value = zeroes ? std::uint16_t{0} : read(transfer_register_);
      if (place < kMemory) {
        memory_[place] = static_cast<std::uint8_t>(value >> 8);
        memory_[place + 1] = static_cast<std::uint8_t>(value);
      }
    } else if ((transfer_register_ & 0xFFE) != 0x416) {
      write(transfer_register_,
            zeroes ? std::uint16_t{0} : static_cast<std::uint16_t>(memory_[place] << 8 | memory_[place + 1]), 0xFFFF);
    }
    transfer_memory_ = (transfer_memory_ + 2) & (kSpace - 2);
    transfer_register_ = (transfer_register_ + 2) & 0xFFE;
  }
  transfer_length_ = 0;
  transfer_mode_ = static_cast<std::uint16_t>(transfer_mode_ & ~kGoes);
  raise(kTransferEnd);
}

// --- The slots -------------------------------------------------------------------------------------------------------

void Scsp::key(Slot& slot) {
  if ((slot.phase == Phase::Release) != slot.key) {
    return;
  }
  if (!slot.key) {
    slot.phase = Phase::Release;
    return;
  }
  slot.active = true;
  slot.phase = Phase::Attack;
  slot.level = slot.heard_level = slot.stuck ? std::uint16_t{0} : kFirstLevel;
  slot.sample = slot.fraction = slot.next_fraction = 0;
  slot.modulation = 0;
  slot.reverse = slot.looping = false;
  slot.first = slot.second = slot.output = 0;
}

std::int32_t Scsp::wave(unsigned shape, unsigned at, bool with_sign) const {
  constexpr unsigned kSaw = 0, kSquare = 1, kTriangle = 2;
  unsigned value = 0;
  switch (shape) {
  case kSaw:
    value = at & 0xFE;
    break;
  case kSquare:
    value = with_sign ? (at < 0x80 ? 0x7EU : 0x80U) : (at < 0x80 ? 0U : 0xFEU);
    break;
  case kTriangle:
    if (with_sign) { // it begins at nothing, a quarter of the way up
      const unsigned from = (at + 64) & 0xFF;
      value = ((from < 0x80 ? from : 0xFF - from) * 2 - 0x80) & 0xFF;
    } else {
      value = (at < 0x80 ? at : 0xFF - at) * 2;
    }
    break;
  default:
    value = (with_sign ? noise_ ^ 0x80 : noise_) & 0xFE;
    break;
  }
  return with_sign ? extend<8>(value) : static_cast<std::int32_t>(value);
}

void Scsp::advance_phase(Slot& slot) {
  std::int32_t vibrato = 0;
  if (slot.vibrato != 0) {
    vibrato = wave(slot.vibrato_shape, slot.wave_at, true) >> (7 - slot.vibrato);
    vibrato = vibrato * (slot.frequency >> 4) >> 6;
  }
  if (++slot.wave_count >= kWaveTimes[slot.wave_rate]) {
    slot.wave_count = 0;
    ++slot.wave_at;
  }
  if (slot.resets_wave) {
    slot.wave_at = 0;
  }
  if (!slot.active) {
    slot.fraction = 0;
    return;
  }
  slot.fraction = slot.next_fraction;
  const std::uint32_t step = static_cast<std::uint32_t>(slot.frequency + vibrato) << (slot.octave ^ 8U) >> 4;
  slot.next_fraction = (slot.next_fraction & 0x3FFF) + step;
}

// A sample's end stops or turns it only once, though the slot that comes after has a part in it.
void Scsp::advance_sample(Slot& slot) {
  slot.sample += slot.fraction >> 14;
  const bool held = end_held_;
  end_held_ = false;
  if (!slot.active) {
    return;
  }
  if (!slot.looping) {
    if (static_cast<std::uint16_t>(slot.sample + 1) > slot.loop_start) {
      slot.looping = end_held_ = true;
      if (slot.loop == Loop::Reverse) {
        slot.sample -= static_cast<std::uint32_t>(slot.loop_start) + slot.loop_end;
        slot.reverse = true;
      }
    }
    return;
  }
  const auto next = static_cast<std::uint16_t>((slot.reverse ? ~slot.sample : slot.sample) + 1);
  const bool backwards = slot.reverse && (slot.loop == Loop::Reverse || slot.loop == Loop::Alternate);
  const bool crossed = next > (backwards ? slot.loop_start : slot.loop_end);
  end_held_ = crossed && (slot.loop != Loop::Off || !held);
  if (slot.reverse == crossed) {
    return;
  }
  const std::uint32_t length = static_cast<std::uint32_t>(slot.loop_end) - slot.loop_start;
  switch (slot.loop) {
  case Loop::Off:
    if (!held) {
      slot.active = slot.reverse = slot.looping = false;
    }
    break;
  case Loop::Normal:
    slot.sample += slot.reverse ? length : 0U - length;
    break;
  case Loop::Reverse:
    slot.sample -= length;
    break;
  case Loop::Alternate:
    slot.reverse = !slot.reverse;
    if (slot.reverse) {
      slot.sample -= slot.loop_end * 2U;
    } else {
      slot.sample += slot.loop_start * 2U;
    }
    break;
  }
}

std::int16_t Scsp::sample_at(const Slot& slot, std::uint32_t sample, std::uint32_t fraction) const {
  const std::uint32_t phase = (fraction >> 8 & 0x3F) + ((static_cast<std::uint32_t>(slot.modulation) & 0x1F) << 1);
  const std::int32_t whole = extend<11>(static_cast<std::uint32_t>(slot.modulation >> 5));
  const std::int32_t place = extend<17>((sample + static_cast<std::uint32_t>(whole) + (phase >> 6)) & slot.wrap);
  if (slot.eight_bits) {
    const std::size_t at = (slot.start + static_cast<std::uint32_t>(place)) & (kSpace - 1);
    return static_cast<std::int16_t>(memory_[at] << 8);
  }
  const std::size_t at = (slot.start + static_cast<std::uint32_t>(place) * 2U) & (kSpace - 2);
  return static_cast<std::int16_t>(memory_[at] << 8 | memory_[at + 1]);
}

void Scsp::fetch_first(Slot& slot) {
  constexpr unsigned kModulates = 5;
  if (slot.source != Source::Memory || !slot.active) {
    return;
  }
  slot.modulation = 0;
  if (slot.modulation_level >= kModulates) {
    const std::int32_t sum = (slot.x + slot.y) & 0x3F'FFFE;
    slot.modulation = extend<16>(static_cast<std::uint32_t>(sum << 5 >> (16 - slot.modulation_level)));
  }
  const auto sample = static_cast<std::uint16_t>(slot.reverse ? ~slot.sample : slot.sample);
  slot.first = sample_at(slot, sample, slot.reverse ? ~slot.fraction : slot.fraction);
}

void Scsp::fetch_second(Slot& slot, const Slot& next) {
  if (slot.source == Source::Memory) {
    if (!slot.active) {
      return;
    }
    const auto sample = static_cast<std::uint16_t>((slot.reverse ? ~slot.sample : slot.sample) + 1);
    // By the next slot's fraction, a fault of the chip.
    slot.second = sample_at(slot, sample, next.reverse ? ~next.fraction : next.fraction);
  } else {
    slot.first = slot.source == Source::Noise ? static_cast<std::int16_t>((noise_ & 0xFF) << 8) : std::int16_t{0};
  }
  slot.first = static_cast<std::int16_t>(slot.first ^ slot.turned);
  slot.second = static_cast<std::int16_t>(slot.second ^ slot.turned);
}

void Scsp::interpolate(Slot& slot) {
  slot.output = slot.first;
  if (slot.source == Source::Memory) {
    const std::uint32_t fraction = slot.reverse ? ~slot.fraction : slot.fraction;
    const std::uint32_t phase = (fraction >> 8 & 0x3F) + ((static_cast<std::uint32_t>(slot.modulation) & 0x1F) << 1);
    slot.output =
        static_cast<std::int16_t>(slot.first + ((slot.second - slot.first) * static_cast<int>(phase & 0x3F) >> 6));
  }
  slot.tremolo_now = 0;
  if (slot.tremolo != 0) {
    slot.tremolo_now = static_cast<std::uint8_t>(wave(slot.tremolo_shape, slot.wave_at, false) >> (7 - slot.tremolo));
  }
  advance_envelope(slot);
}

void Scsp::advance_envelope(Slot& slot) {
  const unsigned rate = slot.rates[static_cast<std::size_t>(slot.phase)];
  int scaled = static_cast<int>(rate);
  if (slot.scaling != kNoScaling) {
    scaled += std::clamp(slot.scaling + octave_of(slot.octave), 0, 15);
  }
  const unsigned step = envelope_step(static_cast<unsigned>(std::min(scaled * 2, 0x3F)), samples_ + 1);
  const std::uint16_t heard = slot.heard_level, level = slot.level;
  slot.heard_level = slot.bypasses || (slot.phase == Phase::Attack && slot.holds) ? std::uint16_t{0} : level;
  if (slot.phase == Phase::Attack) {
    if (!slot.stuck && step > 0 && level > 0 && rate > 0) {
      slot.level = static_cast<std::uint16_t>(level + (-(level + 1) * static_cast<int>(step) >> 4));
    }
    if (slot.links ? slot.looping : level == 0) {
      slot.phase = Phase::Decay1;
    }
  } else {
    if (slot.phase == Phase::Decay1 && level >> 5 == slot.decay_level) {
      slot.phase = Phase::Decay2;
    }
    if (rate > 0) {
      slot.level = std::min(static_cast<std::uint16_t>(level + step), kSilent);
    }
  }
  if (heard >= kInaudible && !slot.bypasses) {
    slot.active = slot.reverse = slot.looping = false;
  }
}

void Scsp::attenuate(Slot& slot) {
  if (slot.source == Source::Memory && !slot.active) {
    slot.output = slot.heard_level < kInaudible ? static_cast<std::int16_t>(slot.turned) : std::int16_t{0};
  } else if (!slot.direct) {
    slot.output =
        static_cast<std::int16_t>(slot.output * ((slot.attenuation & 0x3F) ^ 0x7F) >> ((slot.attenuation >> 6) + 7));
  }
}

void Scsp::add(std::int32_t value, unsigned level, unsigned pan) {
  constexpr unsigned kFraction = 14, kOff = 15;
  if (level == 0) {
    return;
  }
  value = value * (1 << kFraction) >> (level ^ 7U);
  const unsigned amount = pan & 15;
  std::int32_t softer = 0;
  if (amount != kOff) {
    softer = value >> (amount >> 1);
    if ((amount & 1) != 0) {
      softer -= softer >> 2;
    }
  }
  const bool left = (pan & 0x10) != 0;
  sum_[0] += (left ? value : softer) >> kFraction;
  sum_[1] += (left ? softer : value) >> kFraction;
}

void Scsp::finish_sample() {
  for (std::size_t side = 0; side < sum_.size(); ++side) {
    std::int64_t value = 0;
    if (volume_ != 0) {
      const unsigned down = volume_ ^ 15U;
      value = static_cast<std::int64_t>(sum_[side]) * 256 >> (down >> 1);
      if ((down & 1) != 0) {
        value -= value >> 2;
      }
      value >>= 8;
    }
    output_[side] = static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -0x8000, 0x7FFF));
  }
  sum_.fill(0);
}

void Scsp::set_music(std::int16_t left, std::int16_t right) {
  dsp_.set_input(0, left);
  dsp_.set_input(1, right);
}

// Seven slots are in work at once, each a stage further than the next.
bool Scsp::step() {
  const auto before = [this](unsigned count) -> Slot& { return slots_[(slot_ - count) % kSlots]; };
  const unsigned last = (slot_ - 6U) % kSlots;
  Slot& seventh = slots_[last];
  if (!seventh.no_stack) {
    stack_[(stack_at_ - 6U) & 63] = seventh.output;
  }
  // The DSP's four steps are spread over the slot's work, where that makes a difference.
  const bool leaps = dsp_.can_leap();
  const auto dsp_step = [&] {
    if (!leaps) {
      dsp_.step(memory());
    }
  };
  dsp_step();

  dsp_.mix(seventh.mix_input, seventh.mix_level == 0 ? 0 : seventh.output * 16 >> (seventh.mix_level ^ 7));
  constexpr unsigned kModulates = 5;
  Slot& second = before(1);
  if (second.modulation_level >= kModulates) {
    second.x = stack_[(stack_at_ - 1U + second.modulation_x) & 63];
  }
  fetch_first(before(2));
  dsp_step();

  if (second.modulation_level >= kModulates) {
    second.y = stack_[(stack_at_ - 1U + second.modulation_y) & 63];
  }
  dsp_step();

  Slot& first = slots_[slot_];
  noise_ = noise_ >> 1 | ((noise_ >> 5 ^ noise_) & 1) << 16;
  if (slot_ == 0) {
    key_now_ = key_asked_;
    key_asked_ = false;
  }
  if (key_now_) {
    key(first);
  }
  advance_phase(first);
  advance_sample(second);
  fetch_second(before(2), before(1));
  interpolate(before(3));
  Slot& fifth = before(4);
  if (fifth.source != Source::Memory || fifth.active) {
    fifth.attenuation = std::min<std::int32_t>(fifth.tremolo_now + fifth.heard_level + fifth.total_level * 4, kSilent);
  }
  attenuate(before(5));
  if (leaps) {
    dsp_.leap(memory());
  } else {
    dsp_.step(memory());
  }

  constexpr unsigned kEffects = 16, kInputs = 18;
  add(seventh.output, seventh.direct_level, seventh.direct_pan);
  if (last < kEffects) {
    add(dsp_.effect(last), seventh.effect_level, seventh.effect_pan);
  } else if (last < kInputs) {
    add(dsp_.input(last & 1), seventh.effect_level, seventh.effect_pan);
  }
  const bool finished = last == kSlots - 1;
  if (finished) {
    finish_sample();
  }
  stack_at_ = (stack_at_ + 1) & 63;
  if (++slot_ == kSlots) {
    slot_ = 0;
    ++samples_;
    for (unsigned index = 0; index < timers_.size(); ++index) {
      Timer& timer = timers_[index];
      if ((samples_ & ((1U << timer.rate) - 1)) == 0) {
        timer.count = timer.loads ? timer.reload : static_cast<std::uint8_t>(timer.count + 1);
        timer.loads = false;
        if (timer.count == 0xFF) {
          raise(kTimerA + index);
        }
      }
    }
    raise(kEverySample);
  }
  return finished;
}

void Scsp::sync_state(emu::StateArchive& archive) {
  archive.section("scsp", 1, [&] {
    archive.sync_array("memory", memory());
    for (Slot& slot : slots_) {
      archive.sync_array("registers", std::span(slot.registers));
      archive.sync("active", slot.active);
      archive.sync("reverse", slot.reverse);
      archive.sync("looping", slot.looping);
      archive.sync("phase", slot.phase);
      archive.sync("level", slot.level);
      archive.sync("heard_level", slot.heard_level);
      archive.sync("sample", slot.sample);
      archive.sync("fraction", slot.fraction);
      archive.sync("next_fraction", slot.next_fraction);
      archive.sync("x", slot.x);
      archive.sync("y", slot.y);
      archive.sync("modulation", slot.modulation);
      archive.sync("wave_count", slot.wave_count);
      archive.sync("wave_at", slot.wave_at);
      archive.sync("tremolo_now", slot.tremolo_now);
      archive.sync("first", slot.first);
      archive.sync("second", slot.second);
      archive.sync("output", slot.output);
      archive.sync("attenuation", slot.attenuation);
      if (archive.is_reading()) {
        decode(slot);
        slot.phase = static_cast<Phase>(static_cast<unsigned>(slot.phase) & 3);
        slot.attenuation = std::clamp<std::int32_t>(slot.attenuation, 0, kSilent);
      }
    }
    dsp_.sync_state(archive);
    archive.sync_array("stack", std::span(stack_));
    archive.sync("stack_at", stack_at_);
    archive.sync("slot", slot_);
    archive.sync("noise", noise_);
    archive.sync("samples", samples_);
    archive.sync("key_asked", key_asked_);
    archive.sync("key_now", key_now_);
    archive.sync("end_held", end_held_);
    archive.sync_array("sum", std::span(sum_));
    archive.sync_array("sound", std::span(output_));
    archive.sync("volume", volume_);
    archive.sync("watched", watched_);
    for (Timer& timer : timers_) {
      archive.sync("rate", timer.rate);
      archive.sync("reload", timer.reload);
      archive.sync("count", timer.count);
      archive.sync("loads", timer.loads);
    }
    archive.sync("enabled", enabled_);
    archive.sync("pending", pending_);
    archive.sync("host_enabled", host_enabled_);
    archive.sync("host_pending", host_pending_);
    archive.sync_array("levels", std::span(levels_));
    archive.sync("transfer_memory", transfer_memory_);
    archive.sync("transfer_register", transfer_register_);
    archive.sync("transfer_length", transfer_length_);
    archive.sync("transfer_mode", transfer_mode_);
    if (archive.is_reading()) {
      slot_ %= kSlots;
      watched_ %= kSlots;
      volume_ &= 15;
      for (Timer& timer : timers_) {
        timer.rate &= 7;
      }
    }
  });
}

} // namespace vitrine::devices
