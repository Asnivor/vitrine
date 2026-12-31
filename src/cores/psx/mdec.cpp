// SPDX-License-Identifier: ISC AND GPL-3.0-or-later
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ps1/mdec/{decoder,tables,io}.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
// Integer transform and colour arithmetic adapted to fixed FIFOs and the board clock.
// See licenses/ares-ISC.txt.
#include "cores/psx/mdec.h"

#include <algorithm>

namespace vitrine::cores::psx {
namespace {

constexpr unsigned kZigzag[] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

int narrow(int value, unsigned bits) {
  const int sign = 1 << (bits - 1);
  return ((value & (2 * sign - 1)) ^ sign) - sign;
}

} // namespace

unsigned Mdec::words() const {
  constexpr unsigned kWords[] = {8, 16, 48, 32};
  return kWords[depth()];
}

void Mdec::control(unsigned value) {
  if ((value & 0x80000000) != 0) {
    in_ = queued_ = out_ = ready_ = delay_ = consumed_ = 0;
    remaining_ = command_ = written_ = 0;
    staged_ = 0;
    prefetched_ = false;
    visible_ = 4;
    index_ = 64;
    block_ = 4;
  }
  control_ = value;
}

unsigned Mdec::status() const {
  const unsigned opcode = command_ >> 29;
  unsigned result = ((command_ >> 2) & 0x07800000) | (visible_ << 16);
  result |= opcode >= 1 && opcode <= 3 ? (remaining_ - 1) & 0xffff : command_ & 0xffff;
  if (!ready_) {
    result |= 0x80000000;
  }
  if (full()) {
    result |= 0x40000000;
  }
  if (!draining() || ready_) {
    result |= 0x20000000;
  }
  if (wants_input()) {
    result |= 0x10000000;
  }
  if (has_output()) {
    result |= 0x08000000;
  }
  return result;
}

void Mdec::write(unsigned word) {
  if (remaining_ == 0) {
    if (queued_ || delay_ || prefetched_) {
      return;
    }
    command_ = word;
    written_ = consumed_ = 0;
    visible_ = block_ = 4;
    index_ = 64;
    switch (word >> 29) {
    case 1:
      remaining_ = word & 0xffff;
      break;
    case 2:
      remaining_ = (word & 1) ? 32 : 16;
      break;
    case 3:
      remaining_ = 32;
      break;
    }
    return;
  }
  switch (command_ >> 29) {
  case 1:
    if (staged_ || queued_ >= 64) {
      return;
    }
    input_[(in_ + queued_) & 127] = static_cast<std::uint16_t>(word);
    input_[(in_ + queued_ + 1) & 127] = static_cast<std::uint16_t>(word >> 16);
    queued_ += 2;
    break;
  case 2:
    for (unsigned i = 0; i < 4; ++i) {
      quant_[written_ * 4 + i] = static_cast<std::uint8_t>(word >> (8 * i));
    }
    break;
  case 3:
    scale_[written_ * 2] = static_cast<std::int16_t>(word);
    scale_[written_ * 2 + 1] = static_cast<std::int16_t>(word >> 16);
    break;
  }
  ++written_;
  --remaining_;
}

unsigned Mdec::read() {
  if (ready_ == 0) {
    return 0;
  }
  const unsigned value = output_[out_];
  out_ = (out_ + 1) & 127;
  ++consumed_;
  --ready_;
  return value;
}

unsigned Mdec::destination(unsigned address) const {
  if (depth() < 2) {
    return address;
  }
  // DMA1 interleaves the eight rows of two neighbouring Y blocks.
  const auto interleaved = [this, address]<unsigned kWords>() { // divisions by a constant
    constexpr unsigned kStride = kWords / 8;
    const unsigned within = consumed_ % (kWords * 2), half = within >= kWords ? 1 : 0;
    const unsigned row = (within - half * kWords) / kStride;
    return (address + (row - 7 * half) * kStride * 4) & 0xffffff;
  };
  return depth() == 2 ? interleaved.template operator()<48>() : interleaved.template operator()<32>();
}

void Mdec::advance(unsigned clocks) {
  if (!(queued_ || delay_ || prefetched_) && !ready_) {
    return;
  }
  while (clocks && (queued_ || delay_ || prefetched_)) {
    if (delay_) {
      const unsigned span = std::min(delay_, clocks);
      delay_ -= span;
      clocks -= span;
      if (delay_ == 0) {
        transform();
        if (depth() >= 2 && block_ >= 4) {
          (block_ == 4 ? cr_ : cb_) = coefficients_;
        } else {
          pack();
        }
        block_ = depth() < 2 ? 4 : (block_ + 1) % 6;
      }
    } else if (prefetched_) {
      // Input can prefetch one complete coefficient block while the
      // output FIFO and its holding register wait for the CPU or DMA.
      if (blocked()) {
        return;
      }
      visible_ = block_;
      prefetched_ = false;
      delay_ = 448;
    } else {
      if (staged_ == 0) {
        if (queued_ < 64 && remaining_) {
          break;
        }
        staged_ = queued_;
      }
      consume(input_[in_]);
      in_ = (in_ + 1) & 127;
      --staged_;
      --queued_;
      --clocks;
    }
  }
  if (!delay_ && !prefetched_ && !blocked()) {
    visible_ = block_;
  }
}

unsigned Mdec::quiet() const {
  if (delay_) {
    return delay_;
  }
  if (prefetched_) {
    return blocked() ? ~0u : 1;
  }
  if (staged_) {
    return staged_;
  }
  return queued_ == 0 || (queued_ < 64 && remaining_) ? ~0u : queued_;
}

void Mdec::consume(unsigned code) {
  const bool dc = index_ == 64;
  if (dc) {
    if (code == 0xfe00) {
      return;
    }
    coefficients_.fill(0);
    factor_ = code >> 10;
    index_ = 0;
  } else {
    index_ += 1 + (code >> 10);
  }
  if (index_ < 64) {
    const int level = narrow(static_cast<int>(code), 10);
    const unsigned table = block_ >= 4 && depth() >= 2 ? 64 : 0;
    const int weight = quant_[table + index_];
    int value = level * 4;
    if (factor_) {
      value = dc ? level * weight * 2 : (level * weight * static_cast<int>(factor_)) >> 2;
      if (value && (value & 1) == 0) {
        value += value < 0 ? 1 : -1;
      }
    }
    coefficients_[factor_ ? kZigzag[index_] : index_] = std::clamp(value, -2048, 2047);
  }
  if (index_ >= 63) {
    index_ = 64;
    prefetched_ = true;
  }
}

void Mdec::transform() {
  Block temp{};
  // Products lose seven low bits individually. The first pass feeds
  // signed 13-bit intermediates into the transposed second pass.
  for (unsigned pass = 0; pass < 2; ++pass) {
    const auto& source = pass ? temp : coefficients_;
    auto& dest = pass ? coefficients_ : temp;
    Block weights;
    for (unsigned i = 0; i < 64; ++i) {
      weights[i] = scale_[i] >> (3 + pass);
    }
    for (unsigned y = 0; y < 8; ++y) {
      std::array<int, 8> sums{};
      for (unsigned i = 0; i < 8; ++i) {
        const int value = source[8 * i + y];
        if (value == 0) { // as most are
          continue;
        }
        for (unsigned x = 0; x < 8; ++x) {
          sums[x] += (value * weights[8 * i + x]) >> 7;
        }
      }
      for (unsigned x = 0; x < 8; ++x) {
        const int partial = narrow(sums[x], 17);
        dest[8 * y + x] = pass ? std::clamp((narrow(partial >> 7, 10) + 1) >> 1, -128, 127)
                               : narrow(partial >> 4, 13);
      }
    }
  }
}

void Mdec::emit(unsigned word) {
  output_[(out_ + ready_) & 127] = word;
  ++ready_;
}

void Mdec::pack() {
  const bool sign = (command_ & 0x4000000) != 0;
  const auto reduce = [sign](int level, unsigned bits) {
    const int bias = sign ? 0 : 128;
    const int shift = 8 - static_cast<int>(bits);
    const int maximum = (127 + bias) >> shift;
    const int rounded = (level + bias + ((1 << shift) >> 1)) >> shift;
    return static_cast<unsigned>(std::min(maximum, rounded)) & ((1u << bits) - 1);
  };
  unsigned count = 0;
  std::uint64_t accumulator = 0;
  for (unsigned i = 0; i < 64; ++i) {
    const int y = coefficients_[i];
    unsigned pixel = 0;
    unsigned bits = 0;
    if (depth() < 2) {
      bits = depth() ? 8 : 4;
      pixel = reduce(y, bits);
    } else {
      const unsigned at = (block_ & 1) * 4 + (block_ >> 1) * 32 + (i / 16) * 8 + (i & 7) / 2;
      const int r = cr_[at], b = cb_[at];
      const bool full = depth() == 2;
      const auto component = [&](int chroma) {
        const int value = y * 1024 + chroma;
        const int level = full ? (narrow(value >> 9, 10) + 1) >> 1 : narrow(value >> 10, 9);
        return reduce(std::clamp(level, -128, 127), full ? 8 : 5);
      };
      pixel = component(1436 * r);
      pixel |= component(((-352 * b) & ~127) + ((-732 * r) & ~31)) << (full ? 8 : 5);
      pixel |= component(1816 * b) << (full ? 16 : 10);
      if (!full && (command_ & 0x2000000)) {
        pixel |= 0x8000;
      }
      bits = full ? 24 : 16;
    }
    accumulator |= static_cast<std::uint64_t>(pixel) << count;
    count += bits;
    if (count >= 32) {
      emit(static_cast<unsigned>(accumulator));
      accumulator >>= 32;
      count -= 32;
    }
  }
}

void Mdec::sync_state(emu::StateArchive& archive) {
  archive.section("MDEC", 1, [&] {
    archive.sync_array("quant", std::span(quant_));
    archive.sync_array("scale", std::span(scale_));
    archive.sync_array("coefficients", std::span(coefficients_));
    archive.sync_array("cr", std::span(cr_));
    archive.sync_array("cb", std::span(cb_));
    archive.sync_array("input", std::span(input_));
    archive.sync_array("output", std::span(output_));
    archive.sync("in", in_);
    archive.sync("queued", queued_);
    archive.sync("out", out_);
    archive.sync("ready", ready_);
    archive.sync("command", command_);
    archive.sync("control", control_);
    archive.sync("remaining", remaining_);
    archive.sync("written", written_);
    archive.sync("block", block_);
    archive.sync("index", index_);
    archive.sync("factor", factor_);
    archive.sync("delay", delay_);
    archive.sync("consumed", consumed_);
    archive.sync("staged", staged_);
    archive.sync("visible", visible_);
    archive.sync("prefetched", prefetched_);
  });
}

} // namespace vitrine::cores::psx
