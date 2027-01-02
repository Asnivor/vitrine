// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

namespace vitrine::cores::n64 {

// N64brew Audio Interface. Writing LENGTH commits the address and
// length together. The interrupt tells the CPU that a slot is free.
std::uint32_t Machine::read_ai(unsigned index) const {
  if (index != 3) {
    return ai_.length;
  }
  std::uint32_t status = ai_.enabled ? 1u << 25 : 0;
  if (ai_.length) {
    status |= 1u << 30;
  }
  if (ai_.next_length) {
    status |= 0x80000001;
  }
  if (ai_.bits) {
    const auto ticks = (cpu_.clocks() / 93750000) * video_hz_ +
                       (cpu_.clocks() % 93750000) * video_hz_ / 93750000;
    const auto period = ai_.rate + 1;
    const auto phase = static_cast<unsigned>(ticks % period);
    const auto half = (period + 1) / 2;
    status |= (half - 1 - phase % half) << 1;
    status |= (phase < half ? 1u : 0u) << 19;
    status |= static_cast<unsigned>((ticks / (ai_.bits + 1)) & 1) << 16;
  }
  return status;
}

void Machine::write_ai(unsigned index, std::uint32_t value) {
  switch (index) {
  case 0:
    if (!ai_.next_length) {
      ai_.next_address = value & 0xfffff8;
    }
    break;
  case 1:
    if (!ai_.next_length && (value & 0x3fff8)) {
      if (ai_.length) {
        ai_.next_length = value & 0x3fff8;
      } else {
        ai_.address = ai_.next_address;
        ai_.length = value & 0x3fff8;
        interrupt(Ai, true);
      }
    }
    break;
  case 2:
    ai_.enabled = (value & 1) != 0;
    break;
  case 3:
    interrupt(Ai, false);
    return;
  case 4:
    ai_.rate = value & 0x3fff;
    break;
  case 5:
    ai_.bits = value & 15;
    break;
  }
  if (!ai_.enabled || !ai_.bits) {
    deadlines_[AiSample] = UINT64_MAX;
  } else if (ai_.length && deadlines_[AiSample] == UINT64_MAX) {
    schedule_sample(cpu_.clocks());
  }
}

void Machine::schedule_sample(std::uint64_t now) {
  ai_.remainder += (ai_.rate + 1) * 93750000ull;
  schedule(AiSample, now + ai_.remainder / video_hz_);
  ai_.remainder %= video_hz_;
}

void Machine::sample(std::uint64_t now) {
  std::int32_t left = 0, right = 0;
  if (ai_.length) {
    // The low thirteen address bits advance separately. The carry is
    // applied to whichever buffer is current on the next sample.
    if (ai_.carry) {
      ai_.address = (ai_.address + 0x2000) & 0xffffff;
    }
    const auto pair = word(ai_.address);
    const auto mask = 0xffffu << (15 - ai_.bits);
    left = static_cast<std::int16_t>((pair >> 16) & mask);
    right = static_cast<std::int16_t>(pair & mask);
    const auto offset = (ai_.address + 4) & 0x1fff;
    ai_.carry = offset == 0;
    ai_.address = (ai_.address & ~0x1fffu) | offset;
    ai_.length -= 4;
    if (!ai_.length && ai_.next_length) {
      ai_.address = ai_.next_address;
      ai_.length = ai_.next_length;
      ai_.next_length = 0;
      interrupt(Ai, true);
    }
    schedule_sample(now);
  }
  if (synth_) {
    const auto time = static_cast<std::uint32_t>(now - audio_start_);
    synth_->add_delta(time, left - ai_.left, right - ai_.right);
  }
  ai_.left = left;
  ai_.right = right;
}

} // namespace vitrine::cores::n64
