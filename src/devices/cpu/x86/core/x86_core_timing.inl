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
      {0x07, 0x07, {{{8, 8}, {5, 5}, {7, 7}, {3, 3}}}},         // POP ES
      {0x0F, 0x0F, {{{0, 0}, {0, 0}, {0, 0}, {0, 0}}}},         // charge_extended()
      {0x27, 0x2F, {{{4, 4}, {3, 3}, {4, 4}, {2, 2}}}},         // DAA, DAS
      {0x37, 0x3F, {{{8, 8}, {3, 3}, {4, 4}, {3, 3}}}},         // AAA, AAS
      {0x40, 0x4F, {{{3, 3}, {2, 2}, {2, 2}, {1, 1}}}},         // INC, DEC
      {0x50, 0x57, {{{10, 10}, {3, 3}, {2, 2}, {1, 1}}}},       // PUSH
      {0x58, 0x5F, {{{10, 10}, {5, 5}, {4, 4}, {1, 1}}}},       // POP
      {0x60, 0x60, {{{36, 36}, {17, 17}, {18, 18}, {11, 11}}}}, // PUSHA
      {0x61, 0x61, {{{51, 51}, {19, 19}, {24, 24}, {9, 9}}}},   // POPA
      {0x62, 0x62, {{{34, 34}, {13, 13}, {10, 10}, {7, 7}}}},   // BOUND
      {0x63, 0x63, {{{2, 2}, {10, 11}, {20, 21}, {9, 9}}}},     // ARPL
      {0x68, 0x68, {{{10, 10}, {3, 3}, {2, 2}, {1, 1}}}},       // PUSH imm
      {0x69, 0x69, {{{23, 30}, {21, 24}, {0, 3}, {13, 13}}}},   // IMUL
      {0x6A, 0x6A, {{{10, 10}, {3, 3}, {2, 2}, {1, 1}}}},
      {0x6B, 0x6B, {{{23, 30}, {21, 24}, {0, 3}, {13, 13}}}},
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
      {0x9A, 0x9A, {{{23, 23}, {13, 13}, {17, 17}, {18, 18}}}}, // CALL far
      {0x9B, 0x9B, {{{6, 6}, {3, 3}, {6, 6}, {1, 1}}}},         // WAIT
      {0x9C, 0x9C, {{{9, 9}, {3, 3}, {4, 4}, {4, 4}}}},         // PUSHF
      {0x9D, 0x9D, {{{8, 8}, {6, 6}, {5, 5}, {9, 9}}}},         // POPF
      {0x9E, 0x9E, {{{3, 3}, {2, 2}, {3, 3}, {2, 2}}}},         // SAHF
      {0x9F, 0x9F, {{{2, 2}, {2, 2}, {2, 2}, {3, 3}}}},         // LAHF
      {0xA0, 0xA1, {{{8, 8}, {5, 5}, {4, 4}, {1, 1}}}},         // MOV with the accumulator
      {0xA2, 0xA3, {{{9, 9}, {3, 3}, {2, 2}, {1, 1}}}},
      {0xA4, 0xA5, {{{14, 14}, {7, 7}, {7, 7}, {7, 7}}}},     // MOVS
      {0xA6, 0xA7, {{{22, 22}, {8, 8}, {10, 10}, {8, 8}}}},   // CMPS
      {0xA8, 0xA9, {{{4, 4}, {3, 3}, {2, 2}, {1, 1}}}},       // TEST with the accumulator
      {0xAA, 0xAB, {{{10, 10}, {3, 3}, {4, 4}, {5, 5}}}},     // STOS
      {0xAC, 0xAD, {{{12, 12}, {5, 5}, {5, 5}, {5, 5}}}},     // LODS
      {0xAE, 0xAF, {{{15, 15}, {7, 7}, {7, 7}, {6, 6}}}},     // SCAS
      {0xB0, 0xBF, {{{3, 3}, {2, 2}, {2, 2}, {1, 1}}}},       // MOV imm
      {0xC0, 0xC1, {{{5, 17}, {5, 8}, {3, 7}, {2, 4}}}},      // shifts by a number
      {0xC2, 0xC3, {{{17, 17}, {12, 12}, {10, 10}, {5, 5}}}}, // RET
      {0xC4, 0xC5, {{{18, 18}, {7, 7}, {7, 7}, {6, 6}}}},     // LES, LDS
      {0xC6, 0xC7, {{{3, 12}, {2, 3}, {2, 2}, {1, 1}}}},
      {0xC8, 0xC8, {{{15, 15}, {11, 11}, {10, 10}, {14, 14}}}}, // ENTER
      {0xC9, 0xC9, {{{8, 8}, {5, 5}, {4, 4}, {5, 5}}}},         // LEAVE
      {0xCA, 0xCB, {{{23, 23}, {15, 15}, {18, 18}, {13, 13}}}}, // RETF
      {0xCC, 0xCC, {{{45, 45}, {24, 24}, {33, 33}, {26, 26}}}}, // INT 3
      {0xCD, 0xCD, {{{47, 47}, {23, 23}, {37, 37}, {30, 30}}}}, // INT
      {0xCE, 0xCE, {{{4, 4}, {3, 3}, {3, 3}, {3, 3}}}},         // INTO, not taken
      {0xCF, 0xCF, {{{28, 28}, {18, 18}, {22, 22}, {15, 15}}}}, // IRET
      {0xD0, 0xD1, {{{2, 15}, {2, 7}, {3, 7}, {3, 4}}}},        // shifts by one
      {0xD2, 0xD3, {{{5, 17}, {5, 8}, {3, 7}, {3, 4}}}},        // shifts by CL
      {0xD4, 0xD4, {{{19, 19}, {16, 16}, {17, 17}, {15, 15}}}}, // AAM
      {0xD5, 0xD5, {{{15, 15}, {14, 14}, {19, 19}, {14, 14}}}}, // AAD
      {0xD6, 0xD6, {{{3, 3}, {3, 3}, {3, 3}, {2, 2}}}},         // SALC
      {0xD7, 0xD7, {{{11, 11}, {5, 5}, {5, 5}, {4, 4}}}},       // XLAT
      {0xD8, 0xDF, {{{6, 6}, {5, 5}, {2, 2}, {1, 1}}}},         // the coprocessor's own time comes on top
      {0xE0, 0xE2, {{{6, 6}, {4, 4}, {11, 11}, {6, 6}}}},       // LOOP
      {0xE3, 0xE3, {{{6, 6}, {4, 4}, {5, 5}, {5, 5}}}},         // JCXZ
      {0xE4, 0xE5, {{{10, 10}, {5, 5}, {12, 12}, {14, 14}}}},   // IN
      {0xE6, 0xE7, {{{9, 9}, {3, 3}, {10, 10}, {16, 16}}}},     // OUT
      {0xE8, 0xE8, {{{15, 15}, {7, 7}, {7, 7}, {3, 3}}}},       // CALL
      {0xE9, 0xE9, {{{14, 14}, {7, 7}, {7, 7}, {3, 3}}}},       // JMP
      {0xEA, 0xEA, {{{14, 14}, {11, 11}, {12, 12}, {17, 17}}}}, // JMP far
      {0xEB, 0xEB, {{{14, 14}, {7, 7}, {7, 7}, {3, 3}}}},
      {0xEC, 0xED, {{{8, 8}, {5, 5}, {13, 13}, {14, 14}}}},
      {0xEE, 0xEF, {{{7, 7}, {3, 3}, {11, 11}, {16, 16}}}},
      {0xF1, 0xF1, {{{2, 2}, {2, 2}, {33, 33}, {26, 26}}}},
      {0xF4, 0xF4, {{{2, 2}, {2, 2}, {5, 5}, {4, 4}}}}, // HLT
      {0xF5, 0xFD, {{{2, 2}, {2, 2}, {2, 2}, {2, 2}}}}, // flags
      {0xF6, 0xF7, {{{0, 0}, {0, 0}, {0, 0}, {0, 0}}}}, // charge_opcode()
      {0xFA, 0xFB, {{{2, 2}, {3, 3}, {3, 3}, {5, 5}}}}, // CLI, STI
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
void X86Core<Link, kModel>::bus_cycles(std::uint32_t address, int bytes, int wait_states, x86::BusCycle) {
  if constexpr (k486) {
    if (bytes > 1 && (address & static_cast<std::uint32_t>(bytes - 1)) != 0) {
      cycles_ += 3;
    }
  } else {
    constexpr int kClocks = k186 ? 4 : 2;
    int transfers = 1;
    if (bytes > 1) {
      const int offset = static_cast<int>(address & static_cast<std::uint32_t>(kBusBytes - 1));
      transfers = (offset + bytes + kBusBytes - 1) / kBusBytes;
    }
    cycles_ += static_cast<std::uint64_t>((transfers - 1) * kClocks + transfers * wait_states);
    if constexpr (k32) { // the 80386 also takes two clocks to split an operand that isn't aligned
      if ((address & static_cast<std::uint32_t>(bytes - 1)) != 0) {
        cycles_ += 2;
      }
    }
    data_clocks_ += transfers * (kClocks + wait_states);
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
  if constexpr (!k486) {
    constexpr int kQueueBytes = kModel == X86Model::k80188 ? 4 : k32 ? 16 : 6;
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

// The 80386 multiplies a bit at a time and stops when no more are left.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::charge_multiplier(std::uint32_t multiplier) {
  if constexpr (k32 && !k486) {
    charge(std::max(static_cast<int>(std::bit_width(multiplier)), 3) + 6);
  }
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
    charge_by_model(8, 4, 4, 3);
    return; // MOVS
  case 0xA6:
    charge_by_model(22, 9, 9, 7);
    return;  // CMPS
  case 0xAA: // STOS
    // The 80286 goes on while its last write is still on the bus, which hides a clock of an odd word's two cycles.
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
      charge_by_model(8, one_address ? 6 : 7, 6, 7);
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
  case 0xC0:
  case 0xC1:
    if constexpr (!k32) {
      charge(shift_count_);
    }
    return;
  case 0xD2:
  case 0xD3:
    if constexpr (!k32) {
      charge(shift_count_);
    }
    return;
  case 0xF6:
  case 0xF7: {
    // TEST, NOT, NEG, MUL, IMUL, DIV and IDIV, by the size of the operand.
    const int size = byte ? 0 : operand32_ ? 2 : 1;
    constexpr std::array<std::array<int, 3>, 4> kMultiply = {{{26, 35, 0}, {14, 22, 0}, {0, 0, 0}, {13, 18, 30}}};
    constexpr std::array<std::array<int, 3>, 4> kDivide = {{{29, 38, 0}, {14, 22, 0}, {14, 22, 38}, {16, 24, 40}}};
    constexpr std::array<std::array<int, 3>, 4> kDivideSigned = {
        {{48, 57, 0}, {19, 27, 0}, {19, 27, 43}, {19, 27, 43}}};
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
      charge_by_model(6, 3, 3, 0);
    }
    return;
  }
  case 0xFF:
    switch (operation) {
    case 2:
      charge_by_model(memory ? 4 : 10, memory ? 5 : 6, memory ? 4 : 5, memory ? 2 : 4);
      return;
    case 3:
      charge_by_model(23, 9, 16, 14);
      return;
    case 4:
      charge_by_model(memory ? 2 : 8, memory ? 4 : 5, memory ? 4 : 5, memory ? 2 : 4);
      return;
    case 5:
      charge_by_model(11, 8, 11, 10);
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

// The second byte of an instruction that starts with 0Fh, before it is executed. What protected mode adds is charged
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
    charge_by_model(0, 0, 7, 3);
    return;
  case 0xA3:
    charge_by_model(0, 0, 3, 3);
    return;
  case 0xAB:
  case 0xB3:
  case 0xBB:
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
