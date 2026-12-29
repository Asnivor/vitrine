// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2018 Nicolas Allemand
// Derived from: github.com/superzazu/8080 @ 274ffd700b (i8080.c, i8080.h)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A C++ class template over the machine's bus (no function pointers or virtual calls), opcode fetches
//   kept apart from data reads for the debugger, HOLD/HLDA and INTE lines, the interrupt instruction
//   supplied on the bus, savestates in Vitrine's archive, and the disassembler in its own files.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

namespace i8080_detail {

// T-states per opcode, as superzazu's table: conditional RET and CALL add 6 when the condition is met.
inline constexpr std::array<std::uint8_t, 256> kOpcodeCycles = {
    //  0   1   2   3   4   5   6   7   8   9   A   B   C   D   E   F
    4,  10, 7,  5,  5,  5,  7,  4,  4,  10, 7,  5,  5,  5,  7,  4,  // 0
    4,  10, 7,  5,  5,  5,  7,  4,  4,  10, 7,  5,  5,  5,  7,  4,  // 1
    4,  10, 16, 5,  5,  5,  7,  4,  4,  10, 16, 5,  5,  5,  7,  4,  // 2
    4,  10, 13, 5,  10, 10, 10, 4,  4,  10, 13, 5,  5,  5,  7,  4,  // 3
    5,  5,  5,  5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  7,  5,  // 4
    5,  5,  5,  5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  7,  5,  // 5
    5,  5,  5,  5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  7,  5,  // 6
    7,  7,  7,  7,  7,  7,  7,  7,  5,  5,  5,  5,  5,  5,  7,  5,  // 7
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 8
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 9
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // A
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // B
    5,  10, 10, 10, 11, 11, 7,  11, 5,  10, 10, 10, 11, 17, 7,  11, // C
    5,  10, 10, 10, 11, 11, 7,  11, 5,  10, 10, 10, 11, 17, 7,  11, // D
    5,  10, 10, 18, 11, 11, 7,  11, 5,  5,  10, 4,  11, 17, 7,  11, // E
    5,  10, 10, 4,  11, 11, 7,  11, 5,  5,  10, 4,  11, 17, 7,  11  // F
};

constexpr std::array<std::uint8_t, 256> make_even_parity_table() {
  std::array<std::uint8_t, 256> table{};
  for (int value = 0; value < 256; ++value) {
    int bits = 0;
    for (int bit = 0; bit < 8; ++bit) {
      bits += (value >> bit) & 1;
    }
    table[static_cast<std::size_t>(value)] = (bits & 1) == 0 ? 1 : 0;
  }
  return table;
}

inline constexpr std::array<std::uint8_t, 256> kEvenParity = make_even_parity_table();

} // namespace i8080_detail

// The Intel 8080A, instruction-stepped with the T-state counts of the original part. Link is the
// machine's bus, called directly (no virtual dispatch):
//
//   std::uint8_t fetch(std::uint16_t address);           // opcode fetch (the program counter)
//   std::uint8_t read(std::uint16_t address);            // any other memory read (operands, data, stack)
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t input(std::uint8_t port);               // IN
//   void output(std::uint8_t port, std::uint8_t value);  // OUT
//   void instruction_start(std::uint16_t pc, bool interrupt);  // before each instruction's fetch
//   std::uint8_t interrupt_acknowledge();                // optional: one INTA pulse of an interrupt controller
//   std::uint8_t read_stack(std::uint16_t address);              // optional: PUSH, POP, CALL, RET, RST and XTHL,
//   void write_stack(std::uint16_t address, std::uint8_t value); // which the status byte's STACK bit tells apart
//
// step() runs one instruction (or the interrupt instruction, or one idle step of a halted CPU) and
// returns the T-states it took (0 while HOLD is asserted). The interrupt input has the instruction the
// external controller puts on the bus during acknowledge (usually RST 7, 0xFF); it is taken after an
// instruction when IFF is set and EI's one-instruction delay has passed. With an 8259 the Link has
// interrupt_acknowledge(): the first pulse gives the instruction, and a CALL has two more for its address.
// HOLD freezes the CPU and
// asserts HLDA (the 8257's bus request); INTE reports IFF.
//
// The undocumented opcodes behave as superzazu's part does (the register-move NOPs 08/10/18/20/28/30/38,
// CB as JMP, D9 as RET, and DD/ED/FD as CALL).
template <class Link>
class I8080 {
public:
  explicit I8080(Link& link) : link_(link) { reset(); }

  // The architectural registers. The flags are the 8080's S Z 0 AC 0 P 1 CY, kept as the bits
  // themselves (the 0 and 1 are made when PSW is pushed).
  std::uint8_t A = 0, B = 0, C = 0, D = 0, E = 0, H = 0, L = 0;
  std::uint16_t SP = 0, PC = 0;
  bool SF = false, ZF = false, HF = false, PF = false, CF = false;
  bool IFF = false;      // the interrupt enable flip-flop (the INTE output)
  bool Halted = false;
  std::uint64_t cycles = 0;

  // Power-on and reset: everything cleared, as superzazu's i8080_init.
  void reset() {
    A = B = C = D = E = H = L = 0;
    SP = PC = 0;
    SF = ZF = HF = PF = CF = false;
    IFF = false;
    Halted = false;
    cycles = 0;
    interrupt_pending_ = false;
    interrupt_vector_ = 0;
    interrupt_delay_ = 0;
    next_interrupt_ = false;
    hold_ = false;
    hlda_ = false;
  }

  // One instruction (or interrupt entry, or an idle step while halted). Returns the T-states used.
  std::uint32_t step() {
    if (hold_) {
      hlda_ = true;
      return 0;
    }
    hlda_ = false;
    if (interrupt_pending_ && IFF && interrupt_delay_ == 0) {
      interrupt_pending_ = false;
      IFF = false;
      Halted = false;
      const std::uint32_t taken = acknowledge_interrupt();
      next_interrupt_ = true;
      return taken;
    }
    if (Halted) {
      // Waiting for an interrupt: an idle step, long enough that a caller can use step()'s count.
      cycles += 4;
      return 4;
    }
    link_.instruction_start(PC, next_interrupt_);
    next_interrupt_ = false;
    const std::uint8_t opcode = link_.fetch(PC++);
    return execute(opcode);
  }

  // The INTR line and the instruction the external controller supplies on the bus (RST 7 = &FF).
  void set_interrupt(bool active, std::uint8_t opcode = 0xFF) {
    interrupt_pending_ = active;
    if (active) {
      interrupt_vector_ = opcode;
    }
  }
  [[nodiscard]] bool interrupt_pending() const { return interrupt_pending_; }

  // The HOLD input (the 8257's HRQ) and its HLDA output. While HOLD is asserted the CPU is frozen
  // and HLDA is high; step() returns 0.
  void set_hold(bool on) {
    hold_ = on;
    hlda_ = on;
  }
  [[nodiscard]] bool hlda() const { return hlda_; }
  // The INTE output: high while interrupts are enabled.
  [[nodiscard]] bool inte() const { return IFF; }

  // ---- paired registers, for the machine and the debugger ----
  [[nodiscard]] std::uint16_t bc() const { return static_cast<std::uint16_t>((B << 8) | C); }
  [[nodiscard]] std::uint16_t de() const { return static_cast<std::uint16_t>((D << 8) | E); }
  [[nodiscard]] std::uint16_t hl() const { return static_cast<std::uint16_t>((H << 8) | L); }
  void set_bc(std::uint16_t value) {
    B = static_cast<std::uint8_t>(value >> 8);
    C = static_cast<std::uint8_t>(value & 0xFF);
  }
  void set_de(std::uint16_t value) {
    D = static_cast<std::uint8_t>(value >> 8);
    E = static_cast<std::uint8_t>(value & 0xFF);
  }
  void set_hl(std::uint16_t value) {
    H = static_cast<std::uint8_t>(value >> 8);
    L = static_cast<std::uint8_t>(value & 0xFF);
  }
  // PSW's byte as PUSH PSW makes it (bit 1 set, bits 3 and 5 clear).
  [[nodiscard]] std::uint8_t psw() const {
    return static_cast<std::uint8_t>((SF ? 0x80 : 0) | (ZF ? 0x40 : 0) | (HF ? 0x10 : 0) | (PF ? 0x04 : 0) | 0x02 |
                                     (CF ? 0x01 : 0));
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("I8080", 1, [&] {
      ar.sync("a", A);
      ar.sync("b", B);
      ar.sync("c", C);
      ar.sync("d", D);
      ar.sync("e", E);
      ar.sync("h", H);
      ar.sync("l", L);
      ar.sync("sp", SP);
      ar.sync("pc", PC);
      ar.sync("sf", SF);
      ar.sync("zf", ZF);
      ar.sync("hf", HF);
      ar.sync("pf", PF);
      ar.sync("cf", CF);
      ar.sync("iff", IFF);
      ar.sync("halted", Halted);
      ar.sync("cycles", cycles);
      ar.sync("interrupt_pending", interrupt_pending_);
      ar.sync("interrupt_vector", interrupt_vector_);
      ar.sync("interrupt_delay", interrupt_delay_);
      ar.sync("next_interrupt", next_interrupt_);
      ar.sync("hold", hold_);
      ar.sync("hlda", hlda_);
    });
  }

private:
  std::uint32_t acknowledge_interrupt() {
    if constexpr (requires(Link& link) { link.interrupt_acknowledge(); }) {
      constexpr std::uint8_t kCall = 0xCD;
      const std::uint8_t opcode = link_.interrupt_acknowledge();
      if (opcode != kCall) {
        return execute(opcode);
      }
      const std::uint8_t low = link_.interrupt_acknowledge();
      const std::uint8_t high = link_.interrupt_acknowledge();
      push_stack(PC);
      PC = static_cast<std::uint16_t>((static_cast<unsigned>(high) << 8) | low);
      constexpr std::uint32_t kStates = i8080_detail::kOpcodeCycles[kCall];
      cycles += kStates;
      return kStates;
    } else {
      return execute(interrupt_vector_);
    }
  }

  static bool even_parity(std::uint8_t value) {
    return i8080_detail::kEvenParity[static_cast<std::size_t>(value)] != 0;
  }
  void set_zsp(std::uint8_t value) {
    ZF = value == 0;
    SF = (value >> 7) != 0;
    PF = even_parity(value);
  }
  // The carry out of bit `bit` when adding a + b + carry_in.
  static bool carry_out(int bit, std::uint8_t a, std::uint8_t b, bool carry_in) {
    const int result = static_cast<int>(a) + static_cast<int>(b) + (carry_in ? 1 : 0);
    const int carries = result ^ static_cast<int>(a) ^ static_cast<int>(b);
    return (carries & (1 << bit)) != 0;
  }

  void add_value(std::uint8_t value, bool carry_in) {
    const std::uint8_t before = A;
    const std::uint8_t result = static_cast<std::uint8_t>(static_cast<int>(before) + static_cast<int>(value) +
                                                           (carry_in ? 1 : 0));
    CF = carry_out(8, before, value, carry_in);
    HF = carry_out(4, before, value, carry_in);
    set_zsp(result);
    A = result;
  }
  void sub_value(std::uint8_t value, bool borrow) {
    add_value(static_cast<std::uint8_t>(~value), !borrow);
    CF = !CF;
  }
  void compare_value(std::uint8_t value) {
    const int difference = static_cast<int>(A) - static_cast<int>(value);
    const std::uint8_t result = static_cast<std::uint8_t>(difference);
    CF = difference < 0;
    HF = ((~((A ^ result ^ value))) & 0x10) != 0;
    set_zsp(result);
  }
  std::uint8_t increment(std::uint8_t value) {
    const std::uint8_t result = static_cast<std::uint8_t>(value + 1);
    HF = (result & 0x0F) == 0;
    set_zsp(result);
    return result;
  }
  std::uint8_t decrement(std::uint8_t value) {
    const std::uint8_t result = static_cast<std::uint8_t>(value - 1);
    HF = (result & 0x0F) != 0x0F;
    set_zsp(result);
    return result;
  }
  void and_value(std::uint8_t value) {
    const std::uint8_t result = static_cast<std::uint8_t>(A & value);
    CF = false;
    HF = ((A | value) & 0x08) != 0;
    set_zsp(result);
    A = result;
  }
  void xor_value(std::uint8_t value) {
    A = static_cast<std::uint8_t>(A ^ value);
    CF = false;
    HF = false;
    set_zsp(A);
  }
  void or_value(std::uint8_t value) {
    A = static_cast<std::uint8_t>(A | value);
    CF = false;
    HF = false;
    set_zsp(A);
  }
  void daa() {
    bool carry = CF;
    std::uint8_t correction = 0;
    const std::uint8_t low = A & 0x0F;
    const std::uint8_t high = A >> 4;
    if (HF || low > 9) {
      correction = static_cast<std::uint8_t>(correction + 0x06);
    }
    if (CF || high > 9 || (high >= 9 && low > 9)) {
      correction = static_cast<std::uint8_t>(correction + 0x60);
      carry = true;
    }
    add_value(correction, false);
    CF = carry;
  }
  void dad(std::uint16_t value) {
    const std::uint32_t sum = static_cast<std::uint32_t>(hl()) + value;
    CF = ((sum >> 16) & 1) != 0;
    set_hl(static_cast<std::uint16_t>(sum));
  }
  void rotate_left() {
    CF = (A >> 7) != 0;
    A = static_cast<std::uint8_t>((A << 1) | (CF ? 1 : 0));
  }
  void rotate_right() {
    CF = (A & 1) != 0;
    A = static_cast<std::uint8_t>((A >> 1) | (CF ? 0x80 : 0));
  }
  void rotate_left_carry() {
    const bool carry = CF;
    CF = (A >> 7) != 0;
    A = static_cast<std::uint8_t>((A << 1) | (carry ? 1 : 0));
  }
  void rotate_right_carry() {
    const bool carry = CF;
    CF = (A & 1) != 0;
    A = static_cast<std::uint8_t>((A >> 1) | (carry ? 0x80 : 0));
  }
  void exchange_de_hl() {
    const std::uint16_t de_value = de();
    set_de(hl());
    set_hl(de_value);
  }
  void exchange_hl_stack() {
    const std::uint16_t value = read_stack_word(SP);
    write_stack_word(SP, hl());
    set_hl(value);
  }

  // ---- memory and I/O through the bus ----
  std::uint16_t read_word(std::uint16_t address) {
    const std::uint8_t low = link_.read(address);
    const std::uint8_t high = link_.read(static_cast<std::uint16_t>(address + 1));
    return static_cast<std::uint16_t>((static_cast<unsigned>(high) << 8) | low);
  }
  void write_word(std::uint16_t address, std::uint16_t value) {
    link_.write(address, static_cast<std::uint8_t>(value & 0xFF));
    link_.write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
  }
  std::uint16_t read_stack_word(std::uint16_t address) {
    if constexpr (requires(Link& link) { link.read_stack(address); }) {
      const std::uint8_t low = link_.read_stack(address);
      const std::uint8_t high = link_.read_stack(static_cast<std::uint16_t>(address + 1));
      return static_cast<std::uint16_t>((static_cast<unsigned>(high) << 8) | low);
    } else {
      return read_word(address);
    }
  }
  void write_stack_word(std::uint16_t address, std::uint16_t value) {
    if constexpr (requires(Link& link) { link.write_stack(address, std::uint8_t{}); }) {
      // in the real part's order, which a machine drawing with PUSH can show
      link_.write_stack(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
      link_.write_stack(address, static_cast<std::uint8_t>(value & 0xFF));
    } else {
      write_word(address, value);
    }
  }
  std::uint8_t next_byte() { return link_.read(PC++); }
  std::uint16_t next_word() {
    const std::uint16_t value = read_word(PC);
    PC = static_cast<std::uint16_t>(PC + 2);
    return value;
  }
  void push_stack(std::uint16_t value) {
    SP = static_cast<std::uint16_t>(SP - 2);
    write_stack_word(SP, value);
  }
  std::uint16_t pop_stack() {
    const std::uint16_t value = read_stack_word(SP);
    SP = static_cast<std::uint16_t>(SP + 2);
    return value;
  }
  void push_psw() { push_stack(static_cast<std::uint16_t>((static_cast<unsigned>(A) << 8) | psw())); }
  void pop_psw() {
    const std::uint16_t af = pop_stack();
    A = static_cast<std::uint8_t>(af >> 8);
    const std::uint8_t flags = static_cast<std::uint8_t>(af & 0xFF);
    SF = (flags & 0x80) != 0;
    ZF = (flags & 0x40) != 0;
    HF = (flags & 0x10) != 0;
    PF = (flags & 0x04) != 0;
    CF = (flags & 0x01) != 0;
  }

  [[nodiscard]] bool condition(int code) const {
    switch (code) {
    case 0: return !ZF;
    case 1: return ZF;
    case 2: return !CF;
    case 3: return CF;
    case 4: return !PF;
    case 5: return PF;
    case 6: return !SF;
    default: return SF;
    }
  }

  std::uint8_t read_register(int index) {
    switch (index & 7) {
    case 0: return B;
    case 1: return C;
    case 2: return D;
    case 3: return E;
    case 4: return H;
    case 5: return L;
    case 6: return link_.read(hl());
    default: return A;
    }
  }
  void write_register(int index, std::uint8_t value) {
    switch (index & 7) {
    case 0: B = value; break;
    case 1: C = value; break;
    case 2: D = value; break;
    case 3: E = value; break;
    case 4: H = value; break;
    case 5: L = value; break;
    case 6: link_.write(hl(), value); break;
    default: A = value; break;
    }
  }
  [[nodiscard]] std::uint16_t register_pair(int index) const {
    switch (index & 3) {
    case 0: return bc();
    case 1: return de();
    case 2: return hl();
    default: return SP;
    }
  }
  void set_register_pair(int index, std::uint16_t value) {
    switch (index & 3) {
    case 0: set_bc(value); break;
    case 1: set_de(value); break;
    case 2: set_hl(value); break;
    default: SP = value; break;
    }
  }

  // Executes one opcode, adding its T-states (and the 6 of a taken conditional CALL/RET) to cycles.
  std::uint32_t execute(std::uint8_t opcode) {
    std::uint32_t spent = i8080_detail::kOpcodeCycles[static_cast<std::size_t>(opcode)];
    if (interrupt_delay_ > 0) {
      --interrupt_delay_;
    }

    if ((opcode & 0xC0) == 0x40) {
      // MOV r,r and HLT (0x76)
      if (opcode == 0x76) {
        Halted = true;
      } else {
        write_register((opcode >> 3) & 7, read_register(opcode & 7));
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC0) == 0x80) {
      // ALU operations on A: ADD, ADC, SUB, SBB, ANA, XRA, ORA, CMP
      const std::uint8_t value = read_register(opcode & 7);
      switch ((opcode >> 3) & 7) {
      case 0: add_value(value, false); break;
      case 1: add_value(value, CF); break;
      case 2: sub_value(value, false); break;
      case 3: sub_value(value, CF); break;
      case 4: and_value(value); break;
      case 5: xor_value(value); break;
      case 6: or_value(value); break;
      default: compare_value(value); break;
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0x04) {
      const int reg = (opcode >> 3) & 7;
      write_register(reg, increment(read_register(reg)));
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0x05) {
      const int reg = (opcode >> 3) & 7;
      write_register(reg, decrement(read_register(reg)));
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0x06) {
      const std::uint8_t value = next_byte();
      write_register((opcode >> 3) & 7, value);
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0xC0) {
      // RNZ, RZ, RNC, RC, RPO, RPE, RP, RM
      if (condition((opcode >> 3) & 7)) {
        PC = pop_stack();
        spent += 6;
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0xC2) {
      // JNZ, JZ, JNC, JC, JPO, JPE, JP, JM
      const std::uint16_t address = next_word();
      if (condition((opcode >> 3) & 7)) {
        PC = address;
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0xC4) {
      // CNZ, CZ, CNC, CC, CPO, CPE, CP, CM
      const std::uint16_t address = next_word();
      if (condition((opcode >> 3) & 7)) {
        push_stack(PC);
        PC = address;
        spent += 6;
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0xC6) {
      // ADI, ACI, SUI, SBI, ANI, XRI, ORI, CPI
      const std::uint8_t value = next_byte();
      switch ((opcode >> 3) & 7) {
      case 0: add_value(value, false); break;
      case 1: add_value(value, CF); break;
      case 2: sub_value(value, false); break;
      case 3: sub_value(value, CF); break;
      case 4: and_value(value); break;
      case 5: xor_value(value); break;
      case 6: or_value(value); break;
      default: compare_value(value); break;
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xC7) == 0xC7) {
      // RST n
      push_stack(PC);
      PC = static_cast<std::uint16_t>(opcode & 0x38);
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0xC1) {
      // POP B/D/H/PSW
      const int index = (opcode >> 4) & 3;
      if (index == 3) {
        pop_psw();
      } else {
        set_register_pair(index, pop_stack());
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0xC5) {
      // PUSH B/D/H/PSW
      const int index = (opcode >> 4) & 3;
      if (index == 3) {
        push_psw();
      } else {
        push_stack(register_pair(index));
      }
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0xCD) {
      // CALL and the undocumented CALL aliases DD, ED, FD
      const std::uint16_t address = next_word();
      push_stack(PC);
      PC = address;
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0x01) {
      // LXI B/D/H/SP
      set_register_pair((opcode >> 4) & 3, next_word());
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0x03) {
      // INX
      set_register_pair((opcode >> 4) & 3, static_cast<std::uint16_t>(register_pair((opcode >> 4) & 3) + 1));
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0x0B) {
      // DCX
      set_register_pair((opcode >> 4) & 3, static_cast<std::uint16_t>(register_pair((opcode >> 4) & 3) - 1));
      cycles += spent;
      return spent;
    }
    if ((opcode & 0xCF) == 0x09) {
      // DAD
      dad(register_pair((opcode >> 4) & 3));
      cycles += spent;
      return spent;
    }

    switch (opcode) {
    case 0x00:
    case 0x08:
    case 0x10:
    case 0x18:
    case 0x20:
    case 0x28:
    case 0x30:
    case 0x38: break;                                  // NOP (the undocumented register NOPs too)
    case 0x02: link_.write(bc(), A); break;             // STAX B
    case 0x12: link_.write(de(), A); break;             // STAX D
    case 0x22: write_word(next_word(), hl()); break;    // SHLD
    case 0x32: link_.write(next_word(), A); break;      // STA
    case 0x0A: A = link_.read(bc()); break;             // LDAX B
    case 0x1A: A = link_.read(de()); break;             // LDAX D
    case 0x2A: set_hl(read_word(next_word())); break;   // LHLD
    case 0x3A: A = link_.read(next_word()); break;      // LDA
    case 0x07: rotate_left(); break;                    // RLC
    case 0x0F: rotate_right(); break;                   // RRC
    case 0x17: rotate_left_carry(); break;              // RAL
    case 0x1F: rotate_right_carry(); break;             // RAR
    case 0x27: daa(); break;                            // DAA
    case 0x2F: A = static_cast<std::uint8_t>(~A); break; // CMA
    case 0x37: CF = true; break;                        // STC
    case 0x3F: CF = !CF; break;                         // CMC
    case 0xC3:
    case 0xCB: PC = next_word(); break;                 // JMP (and its undocumented alias CB)
    case 0xC9:
    case 0xD9: PC = pop_stack(); break;                 // RET (and its undocumented alias D9)
    case 0xD3: link_.output(next_byte(), A); break;     // OUT
    case 0xDB: A = link_.input(next_byte()); break;     // IN
    case 0xE3: exchange_hl_stack(); break;              // XTHL
    case 0xE9: PC = hl(); break;                        // PCHL
    case 0xEB: exchange_de_hl(); break;                 // XCHG
    case 0xF3: IFF = false; break;                      // DI
    case 0xFB:                                          // EI
      IFF = true;
      interrupt_delay_ = 1;
      break;
    case 0xF9: SP = hl(); break;                        // SPHL
    default: break;
    }
    cycles += spent;
    return spent;
  }

  Link& link_;
  bool interrupt_pending_ = false;
  std::uint8_t interrupt_vector_ = 0;
  std::uint8_t interrupt_delay_ = 0;
  bool next_interrupt_ = false;
  bool hold_ = false;
  bool hlda_ = false;
};

} // namespace vitrine::devices
