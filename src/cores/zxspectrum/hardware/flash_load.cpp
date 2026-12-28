// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 1999-2016 Philip Kendall, Darren Salt, Witold Filipczyk
// Copyright (c) 2015 UB880D
// Copyright (c) 2016 Fredrick Meunier
// Derived from: Fuse @ be08653c4b tape.c (tape_load_trap, trap_load_block), fuse-emulator.sourceforge.net
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/hardware/flash_load.h"

#include "cores/zxspectrum/machine/spectrum_base.h"
#include "devices/storage/tape/tape_block.h"

#include <cstdint>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kFlagC = 0x01;
constexpr std::uint16_t kTrapFromStart = 0x056B - 0x0556;  // LD-BYTES to its first RET NZ
constexpr std::uint16_t kRetFromTrap = 0x05E2 - 0x056B;    // ... and on to the RET

// A block that only describes the tape (text, archive info, groups): skipped over, as Fuse does.
bool metadata(const devices::TapeBlock& b) {
  return b.data.empty() && b.periods.empty() && b.pause_tstates == 0 && b.command == devices::TapeCommand::None;
}

// CP n on A: the flags only (the Z80's own rules for a subtraction, with bits 5 and 3 from n).
std::uint8_t cp_flags(std::uint8_t a, std::uint8_t n) {
  const int result = a - n;
  const auto r = static_cast<std::uint8_t>(result);
  std::uint8_t f = 0x02;                                    // N
  f |= r & 0x80;                                            // S
  f |= r == 0 ? 0x40 : 0;                                   // Z
  f |= n & 0x28;                                            // 5, 3
  f |= (a & 0x0F) < (n & 0x0F) ? 0x10 : 0;                  // H
  f |= ((a ^ n) & (a ^ r) & 0x80) != 0 ? 0x04 : 0;          // P/V: overflow
  f |= result < 0 ? kFlagC : 0;                             // C
  return f;
}

} // namespace

bool flash_load(SpectrumBase& m) {
  // the 48K BASIC ROM, whichever of a model's ROMs that is, or the Timex 2068's EXROM (the same code at &00FC):
  // LD-BYTES's INC D, its RET NZ, and the RET every load returns through
  const auto trap = m.flash_trap_;
  const auto load_ret = static_cast<std::uint16_t>(trap + kRetFromTrap);
  if (m.peek_memory(static_cast<std::uint16_t>(trap - kTrapFromStart)) != 0x14 || m.peek_memory(trap) != 0xC0 ||
      m.peek_memory(load_ret) != 0xC9) {
    return false;
  }
  auto& tape = m.tape();
  auto& deck = tape.deck();
  if (!deck.loaded() || deck.playing()) {
    return false;  // no tape, or one already playing: it loads as it is
  }
  const auto& blocks = deck.blocks();
  int index = deck.current_block();
  if (deck.position() != 0) {
    return false;  // part way through a block (Fuse: not at its pilot)
  }
  while (index < static_cast<int>(blocks.size()) && metadata(blocks[static_cast<std::size_t>(index)])) {
    ++index;
  }
  if (index >= static_cast<int>(blocks.size())) {
    return false;
  }
  const auto& block = blocks[static_cast<std::size_t>(index)];
  if (block.type != devices::TapeBlockType::StandardSpeedData) {
    return false;  // a turbo or custom block: the ROM (or the tape's own loader) plays it for real
  }

  auto& cpu = m.cpu();
  auto& r = cpu.Regs;
  const auto de = cpu.reg16(Cpu::E, Cpu::D);
  const auto& data = block.data;
  const int length = static_cast<int>(data.size());
  if (length != de + 2) {
    return false;  // a part load (Fuse doesn't trap those either)
  }

  // ---- trap_load_block ----
  // On exit, as the ROM leaves them: A the parity (if checked), F's carry the result, B &B0 or 0,
  // C 1, DE down and IX up by the bytes loaded or verified, H the parity, L the last byte read,
  // AF' &0145 (once past the flag byte).
  std::uint16_t ix = cpu.reg16(Cpu::Ixl, Cpu::Ixh);
  std::uint8_t f = static_cast<std::uint8_t>(r[Cpu::F]);
  const bool verify = (r[Cpu::F_s] & kFlagC) == 0;
  const int flag = r[Cpu::A_s];
  int read = length - 1;
  read = read > de ? de : read;
  int i = 0;
  std::uint8_t parity = data[0];
  std::uint8_t a = 0;
  std::uint8_t b = static_cast<std::uint8_t>(r[Cpu::B]);
  std::uint8_t l = parity;
  bool ok = false;
  if (de == 0) {
    // the ROM's zero-length bug: one byte read, not counted as data
    b = 0xB0;
    a = parity;
    f = cp_flags(a, 1);
  } else {
    r[Cpu::A_s] = 0x01;
    r[Cpu::F_s] = 0x45;
    if (parity == flag) {
      l = data[static_cast<std::size_t>(read)];  // the last byte (data[read - 1] past the flag byte)
      ok = true;
      for (i = 0; i < read; ++i) {
        const auto byte = data[static_cast<std::size_t>(i + 1)];
        parity ^= byte;
        if (verify) {
          if (m.peek_memory(static_cast<std::uint16_t>(ix + i)) != byte) {
            l = byte;
            ok = false;
            break;
          }
        } else {
          m.write_memory_mapped(static_cast<std::uint16_t>(ix + i), byte);
        }
      }
    }
    if (ok && de == i && read + 1 < length) {
      parity ^= data[static_cast<std::size_t>(read + 1)];
      a = parity;
      f = cp_flags(a, 1);  // carry set (success) when the parity is 0
      b = 0xB0;
    } else {
      if (ok) {
        // all read but no parity byte to follow (the ROM fails reading its first bit): B 255, INC B, L 1
        b = 0;
        l = 1;
        f = static_cast<std::uint8_t>((f & kFlagC) | 0x40 | 0x10);  // INC B to 0: Z and H; C kept
      }
      f = static_cast<std::uint8_t>(f & ~kFlagC);  // error_ret: a flag byte or verify mismatch, or the above
    }
  }
  r[Cpu::A] = a;
  r[Cpu::F] = f;
  r[Cpu::B] = b;
  r[Cpu::C] = 0x01;
  r[Cpu::H] = parity;
  r[Cpu::L] = l;
  cpu.set_reg16(Cpu::E, Cpu::D, static_cast<std::uint16_t>(de - i));
  cpu.set_reg16(Cpu::Ixl, Cpu::Ixh, static_cast<std::uint16_t>(ix + i));
  cpu.set_reg16(Cpu::PCl, Cpu::PCh, load_ret);

  // the tape on to the next block, stopped, ready for the next load (a turbo block then plays for real)
  int next = index + 1;
  deck.set_current_block(next < static_cast<int>(blocks.size()) ? next : 0);
  m.note_flash_load(index);
  return true;
}

} // namespace vitrine::cores::zx
