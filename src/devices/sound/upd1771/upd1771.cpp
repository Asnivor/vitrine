// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd177x/upd177x.cpp, upd177xd.cpp, copyright-holders Wilbert Pol

#include "devices/sound/upd1771/upd1771.h"

#include <utility>

namespace vitrine::devices {
namespace {

// The first mode register.
constexpr unsigned kLongWave = 0x01; // 64 steps, not 32
constexpr unsigned kToneInterrupt = 0x02;
constexpr unsigned kNoiseSign = 0x08;
constexpr unsigned kNoiseFast = 0x10;
// The second.
constexpr unsigned kNoiseFaster = 0x01;

constexpr bool bit(unsigned value, unsigned number) { return ((value >> number) & 1U) != 0; }
constexpr std::uint8_t byte(unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); }

} // namespace

void Upd1771::load(std::span<const std::uint8_t> rom) {
  for (std::size_t index = 0; index < rom_.size(); ++index) {
    const std::size_t at = 2 * index;
    rom_[index] = at + 1 < rom.size() ? static_cast<std::uint16_t>(rom[at] | (rom[at + 1] << 8)) : std::uint16_t{0};
  }
}

void Upd1771::hold_reset(bool held) {
  if (held && !held_) {
    const auto rom = rom_;
    const auto ram = ram_;
    const std::uint8_t noise1 = noise1_;
    const std::uint8_t noise2 = noise2_;
    *this = Upd1771{};
    rom_ = rom;
    ram_ = ram;
    noise1_ = noise1;
    noise2_ = noise2;
  }
  held_ = held;
}

void Upd1771::step() {
  if (held_) {
    return;
  }
  if (second_half_) {
    second_half_ = false;
    run_noise();
    return;
  }
  run_timer();
  const unsigned code = rom_[pc_ % rom_.size()];
  ++pc_;
  if (skip_) {
    skip_ = false;
  } else {
    execute(code);
  }
  run_noise();
}

void Upd1771::push_pc() {
  const std::size_t at = kStack + 2U * sp_;
  ram_[at] = byte(pc_);
  ram_[at + 1] = byte(static_cast<unsigned>(pc_ >> 8));
  sp_ = (sp_ + 1) & 7;
}
void Upd1771::pull_pc() {
  sp_ = (sp_ - 1) & 7;
  const std::size_t at = kStack + 2U * sp_;
  pc_ = static_cast<std::uint16_t>(ram_[at] | (ram_[at + 1] << 8));
}

// N counts down in ones, twos, fours or eights, the more the smaller it is, and each range has a routine of its own.
void Upd1771::run_timer() {
  constexpr unsigned kLeast = 8;
  if (n_ < kLeast) {
    return;
  }
  if (timer_ > 0) {
    --timer_;
  }
  if (timer_ > 0) {
    return;
  }
  struct Range {
    unsigned from;
    unsigned steps;
    std::uint16_t routine;
  };
  constexpr std::array<Range, 4> kRanges = {{{0x40, 1, 0x2C}, {0x20, 2, 0x28}, {0x10, 4, 0x24}, {kLeast, 8, 0x20}}};
  std::size_t range = 0;
  while (n_ < kRanges[range].from) {
    ++range;
  }
  if ((mode0_ & kToneInterrupt) != 0 && !in_tone_) {
    push_pc();
    saved_skip_ = skip_;
    skip_ = false;
    saved_a_ = a_;
    pc_ = kRanges[range].routine;
    in_tone_ = true;
  }
  timer_ = byte(n_ * kRanges[range].steps);
}

void Upd1771::run_noise() {
  const bool faster = (mode1_ & kNoiseFaster) != 0;
  const unsigned watched = (mode0_ & kNoiseFast) != 0 ? (faster ? 5U : 8U) : (faster ? 6U : 9U);
  const unsigned before = counter_;
  ++counter_;
  if (!bit(before ^ counter_, watched)) {
    return;
  }
  noise1_ = static_cast<std::uint8_t>(((noise1_ << 1) | (bit(noise1_, 6) != bit(noise1_, 5) ? 1 : 0)) & 0x7F);
  const bool feedback = (mode0_ & kNoiseSign) != 0 ? bit(noise2_, 0) : bit(noise2_, 2) != bit(noise2_, 1);
  noise2_ = static_cast<std::uint8_t>(((noise2_ << 1) | (feedback ? 0 : 1)) & 7);
}

std::uint8_t Upd1771::operate(Operation operation, unsigned left, unsigned right) {
  constexpr unsigned kLargest = 0xFF;
  switch (operation) {
  case Operation::Add:
    return byte(left + right);
  case Operation::And:
    return byte(left & right);
  case Operation::Subtract:
    return byte(left - right);
  case Operation::Or:
    return byte(left | right);
  case Operation::Xor:
    return byte(left ^ right);
  case Operation::AddSkip:
    skip_ = left + right > kLargest;
    return byte(left + right);
  case Operation::AndSkip:
    skip_ = (left & right) == 0;
    return byte(left & right);
  case Operation::SubtractSkip:
    skip_ = left < right;
    return byte(left - right);
  case Operation::SkipNoCarry:
    skip_ = left + right <= kLargest;
    break;
  case Operation::SkipCarry:
    skip_ = left + right > kLargest;
    break;
  case Operation::SkipBitsOn:
    skip_ = (left & right) != 0;
    break;
  case Operation::SkipBitsOff:
    skip_ = (left & right) == 0;
    break;
  case Operation::SkipNoBorrow:
    skip_ = left >= right;
    break;
  case Operation::SkipBorrow:
    skip_ = left < right;
    break;
  case Operation::SkipNotEqual:
    skip_ = left != right;
    break;
  case Operation::SkipEqual:
    skip_ = left == right;
    break;
  }
  return byte(left);
}

void Upd1771::execute(unsigned code) {
  constexpr unsigned kAddress = 0x0FFF;
  constexpr unsigned kOther = 0x0100; // the instruction's second operand is another one
  const unsigned constant = code & 0xFF;
  switch (code >> 12) {
  case 0x0:
    plain(code);
    break;
  case 0x1:
    moves(code);
    break;
  case 0x2:
    if ((code & 0x0F00) == kOther) { // MVI MD0,n
      mode0_ = byte(code & 0x7F);
    }
    break;
  case 0x3:
    switch (code & 0x0F00) {
    case 0x0100:
      mode1_ = byte(code & 0x1F);
      break;
    case 0x0200:
      at_h() = byte(constant);
      break;
    case 0x0400:
      a_ = byte(constant);
      break;
    case 0x0800:
      h_ = byte(code & 0x3F);
      break;
    default:
      break;
    }
    break;
  case 0x4:
  case 0x5: // MVI Rr,n
    ram_[(code >> 8) & 0x1F] = byte(constant);
    break;
  case 0x6:
    pc_ = static_cast<std::uint16_t>((pc_ & ~kAddress) | (code & kAddress));
    break;
  case 0x7:
    push_pc();
    pc_ = static_cast<std::uint16_t>((pc_ & ~kAddress) | (code & kAddress));
    break;
  case 0x8:
  case 0x9:
    if ((code & kOther) == 0) {
      a_ = operate(operation_of(code), a_, constant);
    }
    break;
  case 0xA:
  case 0xB:
    if ((code & kOther) == 0) {
      at_h() = operate(operation_of(code), at_h(), constant);
    } else {
      h_ = operate(operation_of(code), h_, code & 0x3F) & 0x3F;
    }
    break;
  case 0xC:
  case 0xD: {
    const bool by_h = (code & 1) != 0;
    std::uint8_t& memory = by_h ? at_h() : ram_[register_of(code)];
    if ((code & 8) != 0) {
      memory = operate(operation_of(code), memory, a_);
    } else {
      a_ = operate(operation_of(code), a_, memory);
    }
    break;
  }
  default:
    small_constants(code);
    break;
  }
}

void Upd1771::plain(unsigned code) {
  switch (code) {
  case 0x0002: // OUT PA
    port_a_ = a_;
    break;
  case 0x0004: // OUT PB
    port_b_ = a_;
    break;
  case 0x0008: // MOV X,RG
    x_ = noise1_;
    break;
  case 0x0201: // MOV N,A
    n_ = a_;
    break;
  case 0x0208: // MOV X,A
    x_ = a_ & 0x7F;
    break;
  case 0x0401: // IN PA
    a_ = port_a_;
    break;
  case 0x0402: // IN PB
    a_ = port_b_;
    break;
  case 0x0404: // RAR
    a_ = byte(static_cast<unsigned>((a_ >> 1) | (a_ << 7)));
    break;
  case 0x0408: // RAL
    a_ = byte(static_cast<unsigned>((a_ << 1) | (a_ >> 7)));
    break;
  case 0x0502: // OUT DA
    level_ = complement_ ? static_cast<std::uint8_t>(~a_) : a_;
    negative_ = mixed_sign_;
    break;
  case 0x0504: // MUL1, a step of A = X * Y / 32
    a_ = bit(y_, 0) ? a_ : static_cast<std::uint8_t>(a_ >> 1);
    y_ >>= 1;
    break;
  case 0x050C: // MUL2
    a_ = byte(static_cast<unsigned>((a_ + (bit(y_, 0) ? x_ : 0)) & 0xFF) >> 1);
    y_ >>= 1;
    break;
  case 0x0801: // RETS
    skip_ = true;
    pull_pc();
    break;
  case 0x0800: // RET
    pull_pc();
    break;
  case 0x090F: // RETI
    pull_pc();
    a_ = saved_a_;
    skip_ = saved_skip_;
    in_tone_ = false;
    break;
  default: // NOP, and STF, MON, JMPA and OFF, which aren't known well enough
    break;
  }
}

std::uint8_t Upd1771::table_byte(std::size_t pair) const {
  const unsigned address = ram_[pair] | (static_cast<unsigned>(ram_[pair + 1]) << 8);
  const unsigned word = rom_[(address >> 1) % rom_.size()];
  return byte((address & 1) != 0 ? word >> 8 : word);
}

void Upd1771::moves(unsigned code) {
  std::uint8_t& memory = ram_[register_of(code)];
  switch (code & 0x0E0F) {
  case 0x0000: // MOV Y,Rr
    y_ = memory & 0x1F;
    break;
  case 0x0005: // MOV A,Rr
    a_ = memory;
    break;
  case 0x000A: // MOV H,Rr
    h_ = memory & 0x3F;
    break;
  case 0x0201: // MOV Rr,A
    memory = a_;
    break;
  case 0x0202: // MOV Rr,H
    memory = h_;
    break;
  case 0x0205: // XCHG Rr,A
    std::swap(memory, a_);
    break;
  case 0x020A: { // XCHG Rr,H
    const std::uint8_t old = h_;
    h_ = memory & 0x3F;
    memory = old;
    break;
  }
  case 0x0405: // MOV A,(H)
    a_ = at_h();
    break;
  case 0x0409: // MIX Rr
    mix(code);
    break;
  case 0x0601: // MOV (H),A
    at_h() = a_;
    break;
  case 0x0605: // XCHG (H),A
    std::swap(at_h(), a_);
    break;
  case 0x0801: // TBL0 A,(Rr)
    a_ = table_byte(register_of(code) & 0x1E);
    second_half_ = true;
    break;
  case 0x0802: { // TBL0 X,(Rr)
    const std::uint8_t value = table_byte(register_of(code) & 0x1E);
    tone_sign_ = bit(value, 7);
    x_ = value & 0x7F;
    second_half_ = true;
    break;
  }
  case 0x0804: // TBL0 Y,(Rr)
    y_ = table_byte(register_of(code) & 0x1E) & 0x1F;
    second_half_ = true;
    break;
  default:
    break;
  }
}

// The tone and the noise, each a magnitude with a sign of its own. If the signs differ and the difference comes out
// below nought, or if the sum has nine bits, the converter gets the complement.
void Upd1771::mix(unsigned code) {
  const unsigned noise = ram_[register_of(code)];
  const bool noise_sign = (mode0_ & kNoiseSign) != 0 && bit(noise2_, 2);
  if (tone_sign_ != noise_sign) {
    complement_ = noise < a_;
    mixed_sign_ = tone_sign_ == complement_; // that of the greater
    a_ = byte(noise - a_);
  } else {
    complement_ = noise + a_ > 0xFF;
    mixed_sign_ = tone_sign_ != complement_;
    a_ = byte(noise + a_);
  }
}

// A register and a constant of four bits.
void Upd1771::small_constants(unsigned code) {
  constexpr unsigned kNothing = 0xFFFF; // the ROM's unused words
  if (code == kNothing) {
    return;
  }
  std::uint8_t& memory = ram_[register_of(code)];
  const unsigned constant = code & 0x0F;
  // A step through a wave of 32 or 64 samples: the bits above stay.
  const auto step_wave = [&](unsigned mask, bool skips, bool keeps) {
    const unsigned sum = (memory & mask) + constant;
    if (skips) {
      skip_ = sum > mask;
    }
    if (!keeps) {
      memory = byte((memory & ~mask) | (sum & mask));
    }
  };
  switch ((code >> 9) & 0x0F) {
  case 0:
    memory = operate(Operation::Add, memory, constant);
    break;
  case 1:
    memory = operate(Operation::AddSkip, memory, constant);
    break;
  case 2:
    memory = operate(Operation::Subtract, memory, constant);
    break;
  case 3:
    memory = operate(Operation::SubtractSkip, memory, constant);
    break;
  case 4:
    operate(Operation::SkipNoCarry, memory, constant);
    break;
  case 5:
    operate(Operation::SkipCarry, memory, constant);
    break;
  case 6:
    operate(Operation::SkipNoBorrow, memory, constant);
    break;
  case 7:
    operate(Operation::SkipBorrow, memory, constant);
    break;
  case 8: // ADI5
    step_wave(0x1F, false, false);
    break;
  case 9: // ADIMS
    step_wave((mode0_ & kLongWave) != 0 ? 0x3F : 0x1F, true, false);
    break;
  case 12: // TADI5
    step_wave(0x1F, true, true);
    break;
  default:
    break;
  }
}

void Upd1771::sync_state(emu::StateArchive& archive) {
  archive.section("upd1771", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("pc", pc_);
    archive.sync("sp", sp_);
    archive.sync("a", a_);
    archive.sync("saved_a", saved_a_);
    archive.sync("h", h_);
    archive.sync("n", n_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("port_a", port_a_);
    archive.sync("port_b", port_b_);
    archive.sync("mode0", mode0_);
    archive.sync("mode1", mode1_);
    archive.sync("timer", timer_);
    archive.sync("counter", counter_);
    archive.sync("noise1", noise1_);
    archive.sync("noise2", noise2_);
    archive.sync("level", level_);
    archive.sync("skip", skip_);
    archive.sync("saved_skip", saved_skip_);
    archive.sync("tone_sign", tone_sign_);
    archive.sync("mixed_sign", mixed_sign_);
    archive.sync("complement", complement_);
    archive.sync("negative", negative_);
    archive.sync("in_tone", in_tone_);
    archive.sync("second_half", second_half_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::devices
