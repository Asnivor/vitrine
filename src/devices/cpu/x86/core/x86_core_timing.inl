// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// How long everything takes. Included by x86_core.h.
//
// An instruction takes the clocks that Intel's manuals give it, which assume aligned operands, no wait states and an
// instruction that is already in the queue. What is added to them:
//   - more bus cycles for operands that aren't aligned or are wider than the bus, and wait states;
//   - the time the bus needs to fetch the instruction, as far as it hasn't had it already. The prefetcher works in the
//     clocks in which an instruction leaves the bus alone, up to the size of the queue. A jump empties the queue, so
//     the next instruction waits for its own bytes: that is the "m" in the manuals.
// The 80386's prefetcher and decoder are modelled more closely: see begin_decoding().
// The 80486 fetches from its cache, which isn't modelled: code and data are always taken to be there.

#pragma once

namespace vitrine::devices {

namespace x86_detail {

struct X86Clocks {
  std::uint8_t reg = 2, mem = 2;
};

// By processor: 80186, 80286, 80386, 80486.
constexpr std::array<std::array<X86Clocks, 256>, 4> make_clock_tables() {
  std::array<std::array<X86Clocks, 256>, 4> tables{};
  struct Row {
    int first, last;
    std::array<X86Clocks, 4> clocks;
  };
  constexpr Row kRows[] = {
      {0x06, 0x06, {{{9, 9}, {3, 3}, {2, 2}, {3, 3}}}},         // PUSH ES; the others below
      {0x07, 0x07, {{{8, 8}, {5, 5}, {5, 5}, {3, 3}}}},         // POP ES
      {0x0F, 0x0F, {{{0, 0}, {0, 0}, {0, 0}, {0, 0}}}},         // charge_extended()
      {0x27, 0x2F, {{{4, 4}, {3, 3}, {4, 4}, {2, 2}}}},         // DAA, DAS
      {0x37, 0x3F, {{{8, 8}, {3, 3}, {4, 4}, {3, 3}}}},         // AAA, AAS
      {0x40, 0x4F, {{{3, 3}, {2, 2}, {2, 2}, {1, 1}}}},         // INC, DEC
      {0x50, 0x57, {{{10, 10}, {3, 3}, {2, 2}, {1, 1}}}},       // PUSH
      {0x58, 0x5F, {{{10, 10}, {5, 5}, {4, 4}, {1, 1}}}},       // POP
      {0x60, 0x60, {{{36, 36}, {17, 17}, {24, 24}, {11, 11}}}}, // PUSHA
      {0x61, 0x61, {{{51, 51}, {19, 19}, {30, 30}, {9, 9}}}},   // POPA
      {0x62, 0x62, {{{34, 34}, {13, 13}, {10, 10}, {7, 7}}}},   // BOUND
      {0x63, 0x63, {{{2, 2}, {10, 11}, {20, 21}, {9, 9}}}},     // ARPL
      {0x68, 0x68, {{{10, 10}, {3, 3}, {2, 2}, {1, 1}}}},       // PUSH imm
      {0x69, 0x69, {{{23, 30}, {21, 24}, {0, 1}, {13, 13}}}},   // IMUL
      {0x6A, 0x6A, {{{10, 10}, {3, 3}, {2, 2}, {1, 1}}}},
      {0x6B, 0x6B, {{{23, 30}, {21, 24}, {0, 1}, {13, 13}}}},
      {0x6C, 0x6D, {{{14, 14}, {7, 7}, {15, 15}, {17, 17}}}}, // INS
      {0x6E, 0x6F, {{{14, 14}, {6, 6}, {14, 14}, {17, 17}}}}, // OUTS
      {0x70, 0x7F, {{{4, 4}, {3, 3}, {3, 3}, {1, 1}}}},       // Jcc, not taken
      {0x80, 0x83, {{{4, 16}, {3, 7}, {2, 7}, {1, 3}}}},
      {0x84, 0x85, {{{3, 10}, {2, 6}, {2, 5}, {1, 2}}}}, // TEST
      {0x86, 0x87, {{{4, 17}, {3, 5}, {3, 5}, {3, 5}}}}, // XCHG
      {0x88, 0x89, {{{2, 12}, {2, 3}, {2, 2}, {1, 1}}}}, // MOV
      {0x8A, 0x8B, {{{2, 9}, {2, 5}, {2, 4}, {1, 1}}}},
      {0x8C, 0x8C, {{{2, 11}, {2, 3}, {2, 2}, {3, 3}}}},
      {0x8D, 0x8D, {{{6, 6}, {3, 3}, {2, 2}, {1, 1}}}}, // LEA
      {0x8E, 0x8E, {{{2, 9}, {2, 5}, {2, 5}, {3, 3}}}},
      {0x8F, 0x8F, {{{20, 20}, {5, 5}, {5, 5}, {6, 6}}}},
      {0x90, 0x97, {{{3, 3}, {3, 3}, {3, 3}, {3, 3}}}}, // XCHG AX
      {0x90, 0x90, {{{3, 3}, {3, 3}, {3, 3}, {1, 1}}}},
      {0x98, 0x98, {{{2, 2}, {2, 2}, {3, 3}, {3, 3}}}},         // CBW
      {0x99, 0x99, {{{4, 4}, {2, 2}, {2, 2}, {3, 3}}}},         // CWD
      {0x9A, 0x9A, {{{23, 23}, {13, 13}, {20, 20}, {18, 18}}}}, // CALL far
      {0x9B, 0x9B, {{{6, 6}, {7, 7}, {7, 7}, {1, 1}}}},         // WAIT
      {0x9C, 0x9C, {{{9, 9}, {3, 3}, {8, 8}, {4, 4}}}},         // PUSHF
      {0x9D, 0x9D, {{{8, 8}, {6, 6}, {8, 8}, {9, 9}}}},         // POPF
      {0x9E, 0x9E, {{{3, 3}, {2, 2}, {3, 3}, {2, 2}}}},         // SAHF
      {0x9F, 0x9F, {{{2, 2}, {2, 2}, {2, 2}, {3, 3}}}},         // LAHF
      {0xA0, 0xA1, {{{8, 8}, {5, 5}, {4, 4}, {1, 1}}}},         // MOV with the accumulator
      {0xA2, 0xA3, {{{9, 9}, {3, 3}, {2, 2}, {1, 1}}}},
      {0xA4, 0xA5, {{{14, 14}, {7, 7}, {8, 8}, {7, 7}}}},     // MOVS
      {0xA6, 0xA7, {{{22, 22}, {8, 8}, {9, 9}, {8, 8}}}},     // CMPS
      {0xA8, 0xA9, {{{4, 4}, {3, 3}, {2, 2}, {1, 1}}}},       // TEST with the accumulator
      {0xAA, 0xAB, {{{10, 10}, {3, 3}, {5, 5}, {5, 5}}}},     // STOS
      {0xAC, 0xAD, {{{12, 12}, {5, 5}, {5, 5}, {5, 5}}}},     // LODS
      {0xAE, 0xAF, {{{15, 15}, {7, 7}, {8, 8}, {6, 6}}}},     // SCAS
      {0xB0, 0xBF, {{{3, 3}, {2, 2}, {2, 2}, {1, 1}}}},       // MOV imm
      {0xC0, 0xC1, {{{5, 17}, {5, 8}, {3, 7}, {2, 4}}}},      // shifts by a number
      {0xC2, 0xC3, {{{17, 17}, {12, 12}, {10, 10}, {5, 5}}}}, // RET
      {0xC4, 0xC5, {{{18, 18}, {7, 7}, {7, 7}, {6, 6}}}},     // LES, LDS
      {0xC6, 0xC7, {{{3, 12}, {2, 3}, {2, 2}, {1, 1}}}},
      {0xC8, 0xC8, {{{15, 15}, {11, 11}, {10, 10}, {14, 14}}}}, // ENTER
      {0xC9, 0xC9, {{{8, 8}, {5, 5}, {4, 4}, {5, 5}}}},         // LEAVE
      {0xCA, 0xCB, {{{23, 23}, {15, 15}, {21, 21}, {13, 13}}}}, // RETF
      {0xCC, 0xCC, {{{45, 45}, {24, 24}, {34, 34}, {26, 26}}}}, // INT 3
      {0xCD, 0xCD, {{{47, 47}, {23, 23}, {36, 36}, {30, 30}}}}, // INT
      {0xCE, 0xCE, {{{4, 4}, {3, 3}, {3, 3}, {3, 3}}}},         // INTO, not taken
      {0xCF, 0xCF, {{{28, 28}, {18, 18}, {27, 27}, {15, 15}}}}, // IRET
      {0xD0, 0xD1, {{{2, 15}, {2, 7}, {3, 7}, {3, 4}}}},        // shifts by one
      {0xD2, 0xD3, {{{5, 17}, {5, 8}, {3, 7}, {3, 4}}}},        // shifts by CL
      {0xD4, 0xD4, {{{19, 19}, {16, 16}, {17, 17}, {15, 15}}}}, // AAM
      {0xD5, 0xD5, {{{15, 15}, {14, 14}, {2, 2}, {14, 14}}}},   // AAD, and the multiplier's on the 80386
      {0xD6, 0xD6, {{{3, 3}, {3, 3}, {3, 3}, {2, 2}}}},         // SALC
      {0xD7, 0xD7, {{{11, 11}, {5, 5}, {5, 5}, {4, 4}}}},       // XLAT
      // ESC. The coprocessor's own time comes on top. The 80286 writes the opcode and the two addresses to ports F8h
      // and FCh, whether there is a coprocessor or not.
      {0xD8, 0xDF, {{{6, 6}, {15, 27}, {2, 2}, {1, 1}}}},
      {0xE0, 0xE2, {{{6, 6}, {4, 4}, {12, 12}, {6, 6}}}},       // LOOP, not taken
      {0xE3, 0xE3, {{{6, 6}, {4, 4}, {5, 5}, {5, 5}}}},         // JCXZ
      {0xE4, 0xE5, {{{10, 10}, {5, 5}, {12, 12}, {14, 14}}}},   // IN
      {0xE6, 0xE7, {{{9, 9}, {3, 3}, {10, 10}, {16, 16}}}},     // OUT
      {0xE8, 0xE8, {{{15, 15}, {7, 7}, {8, 8}, {3, 3}}}},       // CALL
      {0xE9, 0xE9, {{{14, 14}, {7, 7}, {7, 7}, {3, 3}}}},       // JMP
      {0xEA, 0xEA, {{{14, 14}, {11, 11}, {19, 19}, {17, 17}}}}, // JMP far
      {0xEB, 0xEB, {{{14, 14}, {7, 7}, {7, 7}, {3, 3}}}},
      {0xEC, 0xED, {{{8, 8}, {5, 5}, {13, 13}, {14, 14}}}},
      {0xEE, 0xEF, {{{7, 7}, {3, 3}, {11, 11}, {16, 16}}}},
      {0xF1, 0xF1, {{{2, 2}, {2, 2}, {33, 33}, {26, 26}}}},
      {0xF4, 0xF4, {{{2, 2}, {2, 2}, {5, 5}, {4, 4}}}},   // HLT
      {0xF5, 0xFD, {{{2, 2}, {2, 2}, {3, 3}, {2, 2}}}},   // flags
      {0xF6, 0xF7, {{{0, 0}, {0, 0}, {0, 0}, {0, 0}}}},   // charge_opcode()
      {0xFA, 0xFB, {{{2, 2}, {3, 3}, {12, 12}, {5, 5}}}}, // CLI, STI
      {0xFE, 0xFF, {{{3, 15}, {2, 7}, {2, 6}, {1, 3}}}},
  };
  for (std::size_t model = 0; model < 4; ++model) {
    auto& table = tables[model];
    constexpr std::array<X86Clocks, 4> kStore = {{{3, 10}, {2, 7}, {2, 7}, {1, 3}}};
    constexpr std::array<X86Clocks, 4> kLoad = {{{3, 10}, {2, 7}, {2, 6}, {1, 2}}};
    constexpr std::array<X86Clocks, 4> kImmediate = {{{4, 4}, {3, 3}, {2, 2}, {1, 1}}};
    for (std::size_t opcode = 0; opcode < 0x40; ++opcode) {
      const std::size_t form = opcode & 7;
      if (form < 6) {
        table[opcode] = form < 2 ? kStore[model] : form < 4 ? kLoad[model] : kImmediate[model];
      }
    }
    for (const Row& row : kRows) {
      for (int opcode = row.first; opcode <= row.last; ++opcode) {
        const auto index = static_cast<std::size_t>(opcode);
        // Rows from 27h to 3Fh are pairs of single opcodes.
        if (row.first >= 0x40 || opcode == row.first || opcode == row.last) {
          table[index] = row.clocks[model];
        }
      }
    }
    for (const std::size_t opcode : {0x0E, 0x16, 0x1E}) {
      table[opcode] = table[0x06];
    }
    for (const std::size_t opcode : {0x17, 0x1F}) {
      table[opcode] = table[0x07];
    }
    constexpr std::array<X86Clocks, 4> kCompare = {{{3, 10}, {2, 7}, {2, 5}, {1, 2}}};
    table[0x38] = table[0x39] = kCompare[model];
    constexpr std::array<X86Clocks, 4> kCompareLoad = {{{3, 10}, {2, 7}, {2, 6}, {1, 2}}};
    table[0x3A] = table[0x3B] = kCompareLoad[model];
  }
  return tables;
}

inline constexpr auto kClockTables = make_clock_tables();

} // namespace x86_detail

// Before every bus cycle of an instruction's own.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::bus_cycles(std::uint32_t address, int bytes, int wait_states, x86::BusCycle kind) {
  if constexpr (k486) {
    static_cast<void>(kind);
    if (bytes > 1 && (address & static_cast<std::uint32_t>(bytes - 1)) != 0) {
      cycles_ += 3;
    }
  } else {
    constexpr int kClocks = k186 ? 4 : 2;
    const auto cycles_for = [address](int first, int count) {
      const auto offset = static_cast<int>((address + static_cast<std::uint32_t>(first)) % kBusBytes);
      return (offset + count + kBusBytes - 1) / kBusBytes;
    };
    if constexpr (k386) {
      const int inside = std::min(bytes, 4 - static_cast<int>(address & 3)); // of the first dword
      const int first = cycles_for(0, inside);
      const int second = inside == bytes ? 0 : cycles_for(inside, bytes - inside);
      const int clocks = kClocks + wait_states;
      const int crossing = second != 0 ? 4 : 0;
      accesses_ = static_cast<std::uint8_t>((accesses_ << 2) | (first == 2 ? 2 : 0) | (second != 0 ? 1 : 0));
      if (second == 0) { // (the wait before two dwords hides it)
        charge(posted_);
      }
      posted_ = 0;
      if (kind == x86::BusCycle::kMemoryWrite) { // (OUT waits for its cycles)
        // The instruction doesn't wait for the last part of a write, but the next access does. Of an operand in two
        // dwords the upper one goes first.
        charge(crossing + second * clocks);
        posted_ = static_cast<std::uint8_t>(first * clocks - kClocks);
      } else {
        charge(crossing + (first + second) * clocks - kClocks);
      }
      data_clocks_ += (first + second) * clocks;
    } else {
      const int transfers = cycles_for(0, bytes);
      cycles_ += static_cast<std::uint64_t>((transfers - 1) * kClocks + transfers * wait_states);
      data_clocks_ += transfers * (kClocks + wait_states);
    }
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::jump_to(std::uint32_t offset) {
  if (length_ == 0) {
    length_ = static_cast<int>((fetch_ip_ - saved_ip_) & 15);
  }
  fetch_ip_ = offset;
}

// The instruction's bytes leave the queue, and its spare clocks fill it again.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_fetch(bool continued) {
  if constexpr (k386) {
    charge_decoding(continued);
  } else if constexpr (!k486) {
    constexpr int kQueueBytes = kModel == X86Model::k80188 ? 4 : 6;
    // In clocks times the width of the bus: a byte costs `per_byte`, and a clock brings kBusBytes.
    const int per_byte = (k186 ? 4 : 2) + code_wait_states_;
    const int spare = std::max(static_cast<int>(cycles_ - instruction_start_) - data_clocks_, 0) * kBusBytes;
    if (!continued) {
      queued_ -= (length_ != 0 ? length_ : static_cast<int>((fetch_ip_ - saved_ip_) & 15)) * per_byte;
      if (queued_ < 0) {
        const int wait = (kBusBytes - 1 - queued_) / kBusBytes;
        cycles_ += static_cast<std::uint64_t>(wait);
        queued_ += wait * kBusBytes;
      }
    }
    queued_ = length_ != 0 ? 0 : std::min(queued_ + spare, kQueueBytes * per_byte);
  }
}

// ---- the 80386's prefetcher and decoder ----
//
// Three things go on side by side. The prefetcher fetches whole dwords whenever the bus is free, up to 16 bytes ahead.
// The decoder takes a clock for each component of an instruction: every prefix, opcode, ModR/M and SIB byte, and all of
// a displacement or an immediate number; that is the "m" in Intel's manual. It keeps up to three decoded instructions.
// The execution unit takes the time that is in the manual. An instruction starts when the one before it has ended and
// it has been decoded itself. SingleStepTests' recordings of a real 80386EX follow this to the clock.

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::begin_decoding() {
  if constexpr (k386) {
    decode_time_ = std::max(decode_time_, start_times_[start_index_]);
  }
}

// After each fetch8(), fetch16() or fetch32().
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::decode_component() {
  if constexpr (k386) {
    const std::uint32_t dword = (segments_[kCs].base + fetch_ip_ - 1) >> 2;
    if (dword != decoded_dword_) {
      wait_for_dword(dword);
    }
    ++decode_time_;
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::wait_for_dword(std::uint32_t dword) {
  decoded_dword_ = dword;
  if (dword - next_dword_ > 8 && next_dword_ - dword > 8) { // somewhere else, by a debugger's hand
    next_dword_ = dword;
  }
  while (static_cast<std::int32_t>(dword - next_dword_) >= 0) {
    fetch_dword();
  }
  decode_time_ = std::max(decode_time_, dword_times_[dword & 7]);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::fetch_dword() {
  bus_time_ += static_cast<std::uint64_t>((kBusBytes == 4 ? 1 : 2) * (2 + code_wait_states_));
  dword_times_[next_dword_ & 7] = bus_time_;
  ++next_dword_;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_decoding(bool continued) {
  std::uint64_t start = instruction_start_;
  if (!continued) {
    if (decode_time_ > start) {
      cycles_ += decode_time_ - start;
      start = decode_time_;
    }
    start_times_[start_index_] = start;
    start_index_ = static_cast<std::uint8_t>((start_index_ + 1) % 3);
  }
  if (!repeating_) {
    posted_ = 0;
  }
  if (length_ != 0) {
    restart_prefetch(fetch_ip_);
    return;
  }
  // What the prefetcher did before the instruction's own bus cycles, which come before its.
  constexpr std::uint32_t kQueueDwords = 4;
  constexpr int kFirstAccess = 4; // clocks after the start
  const auto clocks = static_cast<std::uint64_t>((kBusBytes == 4 ? 1 : 2) * (2 + code_wait_states_));
  const std::uint64_t until = start + (data_clocks_ != 0 ? kFirstAccess : 0);
  while (next_dword_ - decoded_dword_ <= kQueueDwords && bus_time_ + clocks <= until) {
    fetch_dword();
  }
  if (next_dword_ - decoded_dword_ > kQueueDwords || data_clocks_ != 0) {
    bus_time_ = std::max(bus_time_, until) + static_cast<std::uint64_t>(data_clocks_);
  }
}

// A jump empties the queue and the decoder. The fetch of the target begins two clocks before the jump's end.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::restart_prefetch(std::uint32_t target) {
  if constexpr (k386) {
    const int lead = flush_lead_;
    flush_lead_ = 2;
    const std::uint32_t linear = segments_[kCs].base + target;
    next_dword_ = linear >> 2;
    decoded_dword_ = next_dword_ - 1;
    start_times_ = {};
    const bool one_word = kBusBytes == 4 || (linear & 2) != 0;
    const auto word = static_cast<std::uint64_t>(2 + code_wait_states_);
    bus_time_ =
        cycles_ - static_cast<std::uint64_t>(std::min<std::uint64_t>(cycles_, static_cast<std::uint64_t>(lead)));
    decode_time_ = bus_time_;
    if (one_word) {
      bus_time_ += word;
      dword_times_[next_dword_ & 7] = bus_time_;
      ++next_dword_;
    }
    if (lead > 2) {
      bus_time_ = std::max(bus_time_, cycles_); // the pushes come next
    }
  }
}

// What an instruction that faults takes before the exception's entry: from the recordings, as the manual says nothing.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_fault(std::uint8_t opcode) {
  switch (fault_vector_) {
  case kDivideError:
  case kBoundsCheck:
    charge_opcode(opcode, false);
    charge(14);
    return;
  case kInvalidOpcode:
  case kNoExtension:
    charge(17);
    return;
  default:
    charge(43 + (address_parts_ != 0 ? 1 : 0));
    if (opcode == 0x0F &&
        (second_opcode_ == 0xA3 || second_opcode_ == 0xAB || second_opcode_ == 0xB3 || second_opcode_ == 0xBB)) {
      charge(6); // the bit's own address
    } else if (opcode == 0x0F && (second_opcode_ & 0xF0) == 0x90) {
      charge(2); // the condition
    }
    return;
  }
}

// On the 80286 these find their fault before or after the time that the instruction would take. By the recordings.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_early_fault(std::uint8_t opcode) {
  const int group = modrm_reg();
  if (opcode == 0xC9) { // LEAVE
    charge(11);
    return;
  }
  if (fault_vector_ == kInvalidOpcode) { // forms with a register that want memory
    if (opcode == 0xC4 || opcode == 0xC5) {
      charge(-4);
    } else if (opcode == 0x62) {
      charge(-10);
    } else if (opcode == 0xFF && (group == 3 || group == 5)) {
      charge(group == 3 ? -8 : -7);
    }
    return;
  }
  if (fault_vector_ != kProtectionFault && fault_vector_ != kStackFault) {
    return;
  }
  // An operand that runs over its segment's end.
  if ((opcode < 0x40 && (opcode & 7) < 4) || (opcode >= 0x80 && opcode <= 0x85) || opcode == 0xC4 || opcode == 0xC5 ||
      opcode == 0xD1 || (opcode == 0xF7 && group < 4)) {
    charge(9);
  } else if (opcode == 0xF7 && group < 6) { // MUL, IMUL
    charge(-9);
  } else if (opcode == 0x69 || opcode == 0x6B) {
    charge(-6);
  } else if (opcode == 0x07 || opcode == 0x17 || opcode == 0x1F) { // POP of a segment register
    charge(11);
  } else if (opcode == 0xC2 || opcode == 0xC3) { // RET
    charge(3);
  } else if (opcode == 0xFF) { // INC, DEC, CALL, CALL far, JMP, JMP far, PUSH
    constexpr int kClocks[8] = {9, 9, 3, 0, 4, 0, 9, 0};
    charge(kClocks[group]);
  }
}

// The 80386 multiplies a bit at a time and stops when no more are left.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_multiplier(std::uint32_t multiplier) {
  if (k386 && !faulted_) {
    charge(std::max(static_cast<int>(std::bit_width(multiplier)), 3) + 9);
  }
}

// MOVS and CMPS work out their second address during the first access. When that ends with two bus cycles, they hide
// two of the clocks that a second operand in two dwords costs.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_second_operand() {
  if (k386 && (accesses_ & 1) != 0 && (accesses_ & 8) != 0) {
    charge(-2);
  }
  accesses_ = 0;
}

// A turn of a repeated string instruction.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_string(std::uint8_t opcode) {
  switch (opcode & 0xFE) {
  case 0x6C:
    charge_by_model(8, 4, 6, 8);
    return; // INS
  case 0x6E:
    charge_by_model(8, 4, 5, 5);
    return; // OUTS
  case 0xA4:
    charge_second_operand();
    charge_by_model(8, 4, 4, 3);
    return; // MOVS
  case 0xA6:
    charge_second_operand();
    charge_by_model(22, 9, 9, 7);
    return;  // CMPS
  case 0xAA: // STOS
    // The 80286 goes on while its last write is still on the bus, which hides a clock of an odd word's two cycles.
    // Of the write that is still on the bus, the turn's own 5 clocks hide all but what wait states add.
    posted_ = static_cast<std::uint8_t>(std::max(posted_ + 2 - 5, 0));
    charge_by_model(9, (opcode & 1) != 0 && (regs[kDi] & 1) != 0 ? 2 : 3, 5, 4);
    return;
  case 0xAC:
    charge_by_model(11, 4, 6, 4);
    return; // LODS
  default:
    charge_by_model(15, 8, 8, 5);
    return; // SCAS
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_opcode(std::uint8_t opcode, bool continued) {
  constexpr std::size_t kTable = k186 ? 0 : k286 ? 1 : k486 ? 3 : 2;
  const bool memory = modrm_ < 0xC0;
  if (repeat_ != 0 && ((opcode >= 0x6C && opcode <= 0x6F) || (opcode >= 0xA4 && opcode <= 0xA7) ||
                       (opcode >= 0xAA && opcode <= 0xAF))) {
    if (!continued) {
      const bool one_address = opcode >= 0xAA;
      charge_by_model(8, one_address ? 6 : 7, 5, 7);
      if (k386 && (opcode & 0xFE) == 0xA4 && data_clocks_ != 0) {
        charge(3); // the first read has to end before its write can be prepared
      }
    }
    return;
  }
  const x86_detail::X86Clocks& clocks = x86_detail::kClockTables[kTable][opcode];
  charge(memory ? clocks.mem : clocks.reg);
  if constexpr (k286 || kModel == X86Model::k80386Sx || kModel == X86Model::k80386Dx) {
    if (address_parts_ == 3 || (!k286 && address_parts_ == 2)) {
      charge(1); // a base and an index, on the 80286 with a displacement as well
    }
  }
  if constexpr (k286) {
    // Not in the manual, but in every recording: a byte that is extended to a word takes the decoder another clock.
    if ((opcode & 0xF0) == 0x70 || opcode == 0x6A || opcode == 0x6B || opcode == 0x83 || opcode == 0xEB ||
        (opcode & 0xFC) == 0xE0) {
      charge(1);
    }
  }
  const int operation = modrm_reg();
  const bool byte = (opcode & 1) == 0;
  switch (opcode) {
  case 0x80:
  case 0x81:
  case 0x82:
  case 0x83:
    if (operation == 7 && memory) { // CMP writes nothing
      charge_by_model(-6, -1, -2, -1);
    }
    return;
  case 0x0F:
    charge_extended(second_opcode_);
    if constexpr (k386) {
      charge_extended_memory();
    }
    return;
  case 0xA4:
  case 0xA5:
  case 0xA6:
  case 0xA7:
    charge_second_operand();
    return;
  case 0x60: // PUSHA and POPA with 32 bits
    charge_by_model(0, 0, operand32_ ? -6 : 0, 0);
    return;
  case 0x61:
    charge_by_model(0, 0, operand32_ ? -11 : 0, 0);
    return;
  case 0xC0:
  case 0xC1:
  case 0xD2:
  case 0xD3:
    if constexpr (!k32) {
      charge(shift_count_);
    } else if constexpr (k386) {
      if (operation == 2 || operation == 3) { // RCL and RCR turn in steps of the operand's width
        const int bits = byte ? 8 : operand32_ ? 32 : 16;
        charge((memory ? (accesses_ & 1) != 0 ? 9 : 3 : 5) +
               (shift_count_ > bits ? 1 + 6 * ((shift_count_ - 1) / bits) : 0));
      }
    }
    return;
  case 0xF6:
  case 0xF7: {
    // TEST, NOT, NEG, MUL, IMUL, DIV and IDIV, by the size of the operand.
    const int size = byte ? 0 : operand32_ ? 2 : 1;
    constexpr std::array<std::array<int, 3>, 4> kMultiply = {{{26, 35, 0}, {14, 22, 0}, {0, 0, 0}, {13, 18, 30}}};
    constexpr std::array<std::array<int, 3>, 4> kDivide = {{{29, 38, 0}, {14, 22, 0}, {15, 23, 39}, {16, 24, 40}}};
    constexpr std::array<std::array<int, 3>, 4> kDivideSigned = {
        {{48, 57, 0}, {19, 27, 0}, {20, 28, 44}, {19, 27, 43}}};
    const auto pick = [&](const auto& table) { return table[kTable][static_cast<std::size_t>(size)]; };
    switch (operation) {
    case 0:
    case 1:
      charge_by_model(memory ? 10 : 4, memory ? 6 : 3, memory ? 5 : 2, memory ? 2 : 1);
      return;
    case 2:
    case 3:
      charge_by_model(memory ? 13 : 3, memory ? 7 : 2, memory ? 6 : 2, memory ? 3 : 1);
      return;
    case 4:
    case 5:
      charge(pick(kMultiply));
      break;
    case 6:
      charge(pick(kDivide));
      break;
    default:
      charge(pick(kDivideSigned));
      break;
    }
    if (memory) {
      charge_by_model(6, 3, operation < 6 ? 3 : operation == 6 ? 1 : 0, 0);
    }
    return;
  }
  case 0xFF:
    switch (operation) {
    case 2:
      charge_by_model(memory ? 4 : 10, memory ? 5 : 6, memory ? 5 : 6, memory ? 2 : 4);
      return;
    case 3:
      charge_by_model(23, 9, 19, 14);
      return;
    case 4:
      charge_by_model(memory ? 2 : 8, memory ? 4 : 5, memory ? 4 : 5, memory ? 2 : 4);
      return;
    case 5:
      charge_by_model(11, 8, 13, 10);
      return;
    case 6:
      charge_by_model(1, memory ? 0 : 1, -1, 1);
      return;
    default:
      return;
    }
  default:
    return;
  }
}

// What an operand in memory adds to an instruction that starts with 0Fh.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_extended_memory() {
  if (second_opcode_ == 0xBA && modrm_reg() == 4) {
    charge(-3); // BT writes nothing
  }
  if (modrm_ >= 0xC0) {
    return;
  }
  switch (second_opcode_) {
  case 0xA3: // BT, whose bit's address has to be worked out
    charge(9);
    return;
  case 0xAB:
  case 0xB3:
  case 0xBB:
    charge(7);
    return;
  case 0xBA:
    charge(modrm_reg() == 4 ? 3 : 2);
    return;
  case 0xA4:
  case 0xA5:
  case 0xAC:
  case 0xAD:
    charge(4);
    return;
  case 0xAF:
  case 0xBC:
  case 0xBD:
  case 0xB6:
  case 0xB7:
  case 0xBE:
  case 0xBF:
    charge(3);
    return;
  default:
    if (second_opcode_ >= 0x90 && second_opcode_ < 0xA0) {
      charge(1);
    }
    return;
  }
}

// The second byte of an instruction that starts with 0Fh. What protected mode adds is charged
// where it happens.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_extended(std::uint8_t opcode) {
  if (opcode >= 0x80 && opcode < 0x90) {
    charge_by_model(0, 0, 3, 1);
    return;
  }
  if (opcode >= 0x90 && opcode < 0xA0) {
    charge_by_model(0, 0, 4, 4);
    return;
  }
  switch (opcode) {
  case 0x00:
    charge_by_model(0, 2, 2, 2);
    return;
  case 0x01:
    charge_by_model(0, 11, 11, 11);
    return;
  case 0x02:
    charge_by_model(0, 14, 15, 11);
    return;
  case 0x03:
    charge_by_model(0, 14, 20, 10);
    return;
  case 0x05:
    charge_by_model(0, 195, 0, 0);
    return;
  case 0x06:
    charge_by_model(0, 2, 5, 7);
    return;
  case 0x07:
    charge_by_model(0, 0, 122, 0);
    return;
  case 0x20:
    charge_by_model(0, 0, 6, 4);
    return;
  case 0x22:
    charge_by_model(0, 0, 5, 16);
    return;
  case 0x21:
  case 0x23:
    charge_by_model(0, 0, 22, 10);
    return;
  case 0xA0:
  case 0xA8:
    charge_by_model(0, 0, 2, 3);
    return;
  case 0xA1:
  case 0xA9:
    charge_by_model(0, 0, 5, 3);
    return;
  case 0xA3:
    charge_by_model(0, 0, 3, 3);
    return;
  case 0xAB:
  case 0xB3:
  case 0xBB:
    charge_by_model(0, 0, 6, 6);
    return;
  case 0xBA:
    charge_by_model(0, 0, 6, 6);
    return;
  case 0xA4:
  case 0xA5:
  case 0xAC:
  case 0xAD:
    charge_by_model(0, 0, 3, 2);
    return;
  case 0xAF:
    charge_by_model(0, 0, 0, 13);
    return;
  case 0xB2:
  case 0xB4:
  case 0xB5:
    charge_by_model(0, 0, 7, 6);
    return;
  case 0xBC:
  case 0xBD:
    charge_by_model(0, 0, 10, 6);
    return;
  default:
    charge_by_model(0, 0, 3, 3);
    return;
  }
}

} // namespace vitrine::devices
