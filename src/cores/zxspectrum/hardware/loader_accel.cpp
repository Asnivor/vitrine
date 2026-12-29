// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 2006 Philip Kendall
// Derived from: Fuse @ be08653c4b loader.c (acceleration_detector, do_acceleration, check_for_acceleration),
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
    const int b = m.peek_memory(pc);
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

// The shape of an edge loop in general, for loaders Fuse doesn't list (Ballbreaker II's, which
// tests the EAR bit with OR A : AND &40 rather than RRA : AND &20): INC B or DEC B : RET Z, LD A,n
// (or not), IN A,(&FE); then up to three of RRA, OR A, AND A, NOP, RET NC, RET C, RET Z; XOR C :
// AND n; and JR Z or JP Z back to the INC/DEC. Nothing else in the loop, so a pass changes only A, F
// and B. 1 increasing, 2 decreasing, 0 none.
int detect_shape(SpectrumBase& m, std::uint16_t in_end) {
  const auto at = [&](int address) { return static_cast<int>(m.peek_memory(static_cast<std::uint16_t>(address))); };
  if (at(in_end - 2) != 0xDB || at(in_end - 1) != 0xFE) {
    return 0;
  }
  int start = -1;
  if (at(in_end - 4) == 0x3E && at(in_end - 5) == 0xC8 && (at(in_end - 6) == 0x04 || at(in_end - 6) == 0x05)) {
    start = in_end - 6;
  } else if (at(in_end - 3) == 0xC8 && (at(in_end - 4) == 0x04 || at(in_end - 4) == 0x05)) {
    start = in_end - 4;
  }
  if (start < 0) {
    return 0;
  }
  int i = in_end;
  for (int n = 0; n < 3; ++n) {
    const int b = at(i);
    if (b == 0x1F || b == 0xB7 || b == 0xA7 || b == 0x00 || b == 0xD0 || b == 0xD8 || b == 0xC8) {
      ++i;
    } else {
      break;
    }
  }
  if (at(i) != 0xA9 || at(i + 1) != 0xE6) {
    return 0;
  }
  i += 3;
  const bool back = (at(i) == 0x28 && ((i + 2 + static_cast<std::int8_t>(at(i + 1))) & 0xFFFF) == (start & 0xFFFF)) ||
                    (at(i) == 0xCA && (at(i + 1) | (at(i + 2) << 8)) == (start & 0xFFFF));
  if (!back) {
    return 0;
  }
  return at(start) == 0x04 ? 1 : 2;
}

// The first contended cycle in [from, to] (absolute cycles; `now` is the cycle at the machine's
// current frame position), or INT64_MAX.
std::int64_t first_contended(SpectrumBase& m, std::int64_t now, std::int64_t from, std::int64_t to) {
  const auto frame_now = m.current_frame_cycle();
  for (auto c = from; c <= to; ++c) {
    if (m.ula().contention_value(static_cast<int>(frame_now + (c - now))) != 0) {
      return c;
    }
  }
  return INT64_MAX;
}

// The cycles from one IN's read to the next's, for a loop whose code is in uncontended memory: the
// loop's own length, plus the ULA's delays on the next IN's I/O cycle (the T-states in `mask`, from
// SpectrumBase::io_contention_mask). Its first T-state starts 3 cycles before the read would come,
// uncontended. (Checked against the loops themselves, run in screen time: the ROM's, Ballbreaker
// II's and Robocop's, every pass the same length.)
int pass_length(SpectrumBase& m, std::int64_t read_frame_cycle, int pass, int mask) {
  auto t = read_frame_cycle + pass - 3;
  int delay = 0;
  for (int s = 1; s <= 4; ++s) {
    if (((mask >> s) & 1) != 0) {
      const int d = m.ula().contention_value(static_cast<int>(t));
      delay += d;
      t += d;
    }
    ++t;
  }
  return pass + delay;
}

} // namespace

void LoaderAccel::reset() {
  mode_ = kNone;
  pass_ = seen_ = 0;
  last_block_ = last_position_ = -1;
  pending_ = false;
  after_exit_ = false;
  scanned_from_ = -1;
}

void LoaderAccel::on_ear_read(SpectrumBase& m, devices::TapeDeck& deck, std::int64_t cycle, std::uint16_t pc) {
  const int block = deck.current_block();
  const int position = deck.position();
  // an IN somewhere else: not the loop being accelerated
  if (mode_ != kNone && pc != pc_) {
    mode_ = kNone;
  }
  if (mode_ == kNone) {
    mode_ = detect(m, static_cast<std::uint16_t>(pc - 6), pc);
    if (mode_ == kNone) {
      mode_ = detect_shape(m, pc);
    }
    pc_ = pc;
    pass_ = seen_ = 0;
    last_in_ = cycle;
    last_level_ = deck.ear_level();
    after_exit_ = false;
    last_block_ = block;
    last_position_ = position;
    return;
  }
  // A pass's length: two INs in a row here, with no contention between them - in contended time a
  // pass's length varies with where its IN falls, so only the uncontended length is the loop's own.
  // Not from an IN that saw an edge: the loop ended there, and the time back to it is the loader's.
  const auto since = cycle - last_in_;
  last_in_ = cycle;
  // Taken only when two in a row agree: a loader that leaves its loop without an edge (Robocop's, on a
  // pulse too long) comes back 149 cycles later, which once taken as its 59-cycle pass gave a count
  // far too small.
  if (!after_exit_ && since > 0 && since < 256 && first_contended(m, cycle, cycle - since, cycle) == INT64_MAX) {
    if (since == seen_) {
      pass_ = static_cast<int>(since);
    }
    seen_ = static_cast<int>(since);
  }
  after_exit_ = deck.ear_level() != last_level_;
  last_level_ = deck.ear_level();
  // An edge since the last IN here came by itself: this IN sees it, and the loop ends as it would.
  // (Fuse's bug #387: taking the next edge as well would lose one.)
  const bool moved = block != last_block_ || position != last_position_;
  last_block_ = block;
  last_position_ = position;
  if (moved || pending_ || pass_ == 0) {
    return;
  }
  const auto remaining = deck.cycles_to_next_edge(cycle);
  if (remaining <= 0) {
    return;
  }
  // the passes the loop would make before an IN saw the edge, and B after them
  const int b = m.cpu().Regs[Cpu::B];
  const int most = mode_ == kIncreasing ? 255 - b : b - 1;  // more, and the count runs out first
  if (most <= 0) {
    return;
  }
  std::int64_t passes = 0;
  std::int64_t past = 0;  // how far past the edge the IN that sees it reads
  // The loop's code in uncontended memory: only its IN's I/O cycle can be contended, by a known
  // pattern, so each pass's length is known, in screen time too, and the passes are stepped one by
  // one. The next IN's port: A as the loop's LD A,n sets it, or 0 as the loop's AND left it.
  const bool code_uncontended = !m.page_contended[static_cast<std::uint16_t>(pc - 8) >> 14] &&
                                !m.page_contended[static_cast<std::uint16_t>(pc + 12) >> 14];
  if (code_uncontended) {
    const int high = m.peek_memory(static_cast<std::uint16_t>(pc - 4)) == 0x3E ? m.peek_memory(static_cast<std::uint16_t>(pc - 3)) : 0;
    const int mask = m.io_contention_mask(static_cast<std::uint16_t>(high << 8 | m.peek_memory(static_cast<std::uint16_t>(pc - 1))));
    const auto frame_now = m.current_frame_cycle();
    std::int64_t t = 0;
    while (t < remaining) {
      if (passes == most) {
        return;  // the count runs out first: the loader times out, in its own time
      }
      t += mask == 0 ? pass_ : pass_length(m, frame_now + t, pass_, mask);
      ++passes;
    }
    past = t - remaining;
  } else {
    // In contended memory every fetch can be held: only passes in uncontended time are skipped, each
    // then exactly pass_; where the span meets contention the loop runs itself, and is looked at again
    // at its next IN. (Plus D's System Tape, its loader moved into screen time by the +D's interrupt
    // hook, failed with a count one pass out.)
    passes = (remaining + pass_ - 1) / pass_;
    if (passes > most) {
      return;
    }
    const auto span_end = cycle + passes * pass_ + 8;
    if (scanned_from_ < 0 || cycle < scanned_from_ || cycle > first_contended_) {
      scanned_from_ = cycle;
      first_contended_ = first_contended(m, cycle, cycle, span_end);
    } else if (first_contended_ == INT64_MAX && span_end > scanned_from_) {
      first_contended_ = first_contended(m, cycle, cycle, span_end);  // (the clean stretch, extended)
      scanned_from_ = cycle;
    }
    if (first_contended_ <= span_end) {
      return;
    }
    past = passes * pass_ - remaining;
  }
  b_ = static_cast<std::uint8_t>(mode_ == kIncreasing ? b + passes : b - passes);
  deck.skip_edge(cycle, past);
  last_block_ = deck.current_block();
  last_position_ = deck.position();
  last_level_ = deck.ear_level();
  after_exit_ = true;  // this IN reads the edge's level: the loop ends
  pending_ = true;
}

// B as the skipped passes left it; the rest (the IN's new level, the loop's end, the loader's own
// code after it) happens as it would.
void LoaderAccel::apply(SpectrumBase& m) {
  pending_ = false;
  m.cpu().Regs[Cpu::B] = b_;
}

void LoaderAccel::sync_state(emu::StateArchive& ar) {
  ar.sync("accel_mode", mode_);
  ar.sync("accel_pc", pc_);
  ar.sync("accel_last_in", last_in_);
  ar.sync("accel_pass", pass_);
  ar.sync("accel_last_block", last_block_);
  ar.sync("accel_last_position", last_position_);
  ar.sync("accel_pending", pending_);
  ar.sync("accel_b", b_);
  if (ar.section_version() >= 4) {
    ar.sync("accel_last_level", last_level_);
    ar.sync("accel_after_exit", after_exit_);
  } else if (ar.is_reading()) {
    last_level_ = after_exit_ = false;
  }
  if (ar.section_version() >= 5) {
    ar.sync("accel_seen", seen_);
  } else if (ar.is_reading()) {
    seen_ = pass_;
  }
  if (ar.is_reading()) {
    scanned_from_ = -1;  // (derived: found again)
  }
}

} // namespace vitrine::cores::zx
