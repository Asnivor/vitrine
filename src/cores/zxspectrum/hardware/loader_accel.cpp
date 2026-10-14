// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 2006 Philip Kendall
// Derived from: Fuse loader.c (acceleration_detector, do_acceleration, check_for_acceleration),
//   fuse-emulator.sourceforge.net
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/hardware/loader_accel.h"

#include "cores/zxspectrum/machine/spectrum_base.h"
#include "devices/storage/tape/deck/tape_deck.h"

namespace vitrine::cores::zx {

namespace {

// Fuse's acceleration_detector: the bytes from `pc` (six before the end of the IN) as a state
// machine over the edge loops of the known loaders. 1 increasing (INC B), 2 decreasing (DEC B),
// 0 none.
int detect(SpectrumBase& m, std::uint16_t pc, std::uint16_t in_end) {
  int state = 0;
  int count = 0;
  for (;;) {
    const int b = m.read_memory_mapped(pc);
    pc = static_cast<std::uint16_t>(pc + 1);
    ++count;
    switch (state) {
    case 0:
      state = b == 0x03 ? 28 : b == 0x04 ? 1 : 13;  // JR NZ's data byte (Alkatraz); INC B; maybe DI's loader
      break;
    case 1:
      if (b == 0x20) {
        state = 40;  // JR NZ: the Alkatraz variant
      } else if (b == 0xC8) {
        state = 2;   // RET Z
      } else {
        return 0;
      }
      break;
    case 2: if (b != 0x3E) return 0; state = 3; break;                      // LD A,nn
    case 3: if (b != 0x00 && b != 0x7F && b != 0xFF) return 0; state = 4; break;  // Search Loader, ROM, Dinaload
    case 4: if (b != 0xDB) return 0; state = 5; break;                      // IN A,(nn)
    case 5: if (b != 0xFE) return 0; state = 6; break;
    case 6:
      if (b == 0x1F) {
        state = 7;   // RRA
      } else if (b == 0xA9) {
        state = 24;  // XOR C: the Search Loader
      } else {
        return 0;
      }
      break;
    case 7:
      if (b == 0x00 || b == 0xA7 || b == 0xC8 || b == 0xD0) {
        state = 8;   // NOP (Bleepload), AND A (Microsphere), RET Z (Paul Owens), RET NC (the ROM)
      } else if (b == 0xA9) {
        state = 9;   // XOR C: Speedlock
      } else {
        return 0;
      }
      break;
    case 8: if (b != 0xA9) return 0; state = 9; break;    // XOR C
    case 9: if (b != 0xE6) return 0; state = 10; break;   // AND nn
    case 10: if (b != 0x20) return 0; state = 11; break;
    case 11: if (b != 0x28) return 0; state = 12; break;  // JR Z
    case 12: return b == 0x100 - count ? 1 : 0;           // back to the loop's start
    // Digital Integration
    case 13: state = 14; break;
    case 14: if (b != 0x05) return 0; state = 15; break;  // DEC B
    case 15: if (b != 0xC8) return 0; state = 16; break;  // RET Z
    case 16: if (b != 0xDB) return 0; state = 17; break;  // IN A,(nn)
    case 17: if (b != 0xFE) return 0; state = 18; break;
    case 18: if (b != 0xA9) return 0; state = 19; break;  // XOR C
    case 19: if (b != 0xE6) return 0; state = 20; break;  // AND nn
    case 20: if (b != 0x40) return 0; state = 21; break;
    case 21: if (b != 0xCA) return 0; state = 22; break;  // JP Z,nnnn
    case 22: if (b != ((in_end - 4) & 0xFF)) return 0; state = 23; break;
    case 23: return b == ((in_end - 4) >> 8) ? 2 : 0;
    // the Search Loader
    case 24: if (b != 0xE6) return 0; state = 25; break;  // AND nn
    case 25: if (b != 0x40) return 0; state = 26; break;
    case 26:
      if (b == 0x28) {
        state = 12;  // JR Z: Space Crusade
      } else if (b == 0xD8) {
        state = 27;  // RET C
      } else {
        return 0;
      }
      break;
    case 27: if (b != 0x00) return 0; state = 11; break;  // NOP
    // Alkatraz
    case 28: if (b != 0xC3) return 0; state = 29; break;  // JP nnnn
    case 29: state = 30; break;
    case 30: state = 31; break;
    case 31: if (b != 0xDB) return 0; state = 32; break;  // IN A,(nn)
    case 32: if (b != 0xFE) return 0; state = 33; break;
    case 33: if (b != 0x1F) return 0; state = 34; break;  // RRA
    case 34: if (b != 0xC8) return 0; state = 35; break;  // RET Z
    case 35: if (b != 0xA9) return 0; state = 36; break;  // XOR C
    case 36: if (b != 0xE6) return 0; state = 37; break;  // AND nn
    case 37: if (b != 0x20) return 0; state = 38; break;
    case 38: if (b != 0x28) return 0; state = 39; break;  // JR Z,nn
    case 39: return b == 0xF1 || b == 0xF3 ? 1 : 0;
    // the Alkatraz variant
    case 40: if (b != 0x01) return 0; state = 41; break;  // JR NZ's data byte
    case 41: if (b != 0xC9) return 0; state = 31; break;  // RET
    default: return 0;
    }
  }
}

} // namespace

void LoaderAccel::reset() {
  mode_ = kNone;
  last_block_ = last_position_ = -1;
  pending_ = false;
}

void LoaderAccel::on_ear_read(SpectrumBase& m, devices::TapeDeck& deck, std::int64_t cycle, std::uint16_t pc) {
  // an IN somewhere else: not the loop being accelerated
  if (mode_ != kNone && pc != pc_) {
    mode_ = kNone;
  }
  if (mode_ == kNone) {
    mode_ = detect(m, static_cast<std::uint16_t>(pc - 6), pc);
    pc_ = pc;
  }
  if (mode_ == kNone || pending_) {
    return;
  }
  // An edge since the last one taken here came by itself: this IN sees it, and the loop ends as it
  // would. Taking the next edge as well would lose one (Fuse's bug #387), so this time, wait.
  const int block = deck.current_block();
  const int position = deck.position();
  if (block != last_block_ || position != last_position_) {
    last_block_ = block;
    last_position_ = position;
    return;
  }
  const int pulse = deck.pulse_length_class();  // 0 unknown, 1 short, 2 long
  if (pulse == 0) {
    return;  // a pilot, a sync, a pause or a block of raw pulses: as it comes
  }
  deck.next_edge_now(cycle);
  last_block_ = deck.current_block();
  last_position_ = deck.position();
  long_pulse_ = pulse == 2;
  level_ = deck.ear_level();
  pending_ = true;
}

// Fuse's do_acceleration: B a count beyond (or short of) the loader's threshold for the pulse's
// length, C's bit 5 the new level, the carry set, and the loop's RET.
void LoaderAccel::apply(SpectrumBase& m) {
  pending_ = false;
  auto& cpu = m.cpu();
  auto& r = cpu.Regs;
  const bool b_high = long_pulse_ != (mode_ == kDecreasing);
  r[Cpu::B] = b_high ? 0xFE : 0x00;
  // C's bit 5 is the level the loop compares the EAR bit (after RRA) with: the new one. (Fuse sets it
  // from the level before its jump to the edge, inverted; here the level is taken after it.)
  r[Cpu::C] = static_cast<std::uint8_t>((r[Cpu::C] & ~0x20) | (level_ ? 0x20 : 0x00));
  r[Cpu::F] = static_cast<std::uint8_t>(r[Cpu::F] | 0x01);
  std::uint16_t sp = cpu.reg16(Cpu::SPl, Cpu::SPh);
  const std::uint8_t lo = m.read_memory_mapped(sp);
  const std::uint8_t hi = m.read_memory_mapped(static_cast<std::uint16_t>(sp + 1));
  cpu.set_reg16(Cpu::SPl, Cpu::SPh, static_cast<std::uint16_t>(sp + 2));
  cpu.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(lo | (hi << 8)));
}

void LoaderAccel::sync_state(emu::StateArchive& ar) {
  ar.sync("accel_mode", mode_);
  ar.sync("accel_pc", pc_);
  ar.sync("accel_last_block", last_block_);
  ar.sync("accel_last_position", last_position_);
  ar.sync("accel_pending", pending_);
  ar.sync("accel_long", long_pulse_);
  ar.sync("accel_level", level_);
}

} // namespace vitrine::cores::zx
