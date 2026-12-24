// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The RCA CDP1802 (COSMAC), one machine cycle at a time. A machine cycle is eight clocks and is one of four states,
// which the part shows on its SC lines: S0 fetches an opcode, S1 executes it (twice for the long branches and skips),
// S2 is a DMA transfer through R(0) and S3 takes an interrupt. DMA and interrupts come between instructions only, so a
// video chip that counts these cycles (the CDP1861) sees exactly the ones the program causes.
//
// Link is the machine's bus, called directly (no virtual dispatch):
//
//   void machine_cycle(Cdp1802State state);               // the start of each machine cycle (TPA)
//   void instruction_start(std::uint16_t pc, bool interrupt);  // before each opcode's fetch
//   std::uint8_t fetch(std::uint16_t address);            // S0
//   std::uint8_t read(std::uint16_t address);             // S1: data, immediates and branch addresses
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t input(int port);                         // INP 1 to 7: what is on the bus
//   void output(int port, std::uint8_t value);            // OUT 1 to 7
//   std::uint8_t dma_in();                                // S2: the byte to store at R(0)
//   void dma_out(std::uint8_t value);                     // S2: the byte from R(0)
//   bool dma_in_request(); bool dma_out_request(); bool interrupt_request();   // sampled at a cycle's end
//   bool flag(int line);                                  // EF1 to EF4 (0 to 3), true when pulled low
//   void q_changed(bool level);
//
// Source: RCA's MPM-201 (User Manual for the CDP1802) and the CDP1802 datasheet; the order of DMA, interrupt and
// fetch, and what follows a reset, as MAME's cosmac.cpp has them. See the README.
enum class Cdp1802State : std::uint8_t { Fetch, Execute, Dma, Interrupt };

// The two control lines, CLEAR and WAIT.
enum class Cdp1802Mode : std::uint8_t { Load, Reset, Pause, Run };

template <class Link>
class Cdp1802 {
public:
  static constexpr int kClocksPerCycle = 8;

  explicit Cdp1802(Link& link) : link_(link) {}

  std::array<std::uint16_t, 16> R{};
  std::uint8_t D = 0;
  std::uint8_t P = 0; // the register that is the program counter
  std::uint8_t X = 0; // and the one that points at data
  std::uint8_t T = 0; // X and P before an interrupt
  bool DF = false;    // the carry
  bool IE = false;
  bool Q = false;

  [[nodiscard]] std::uint16_t pc() const { return R[P]; }
  [[nodiscard]] Cdp1802Mode mode() const { return mode_; }
  // An instruction has been fetched and is not finished.
  [[nodiscard]] bool executing() const { return next_ == Step::Execute; }
  [[nodiscard]] std::uint8_t opcode() const { return opcode_; }
  // Where the instruction being executed was fetched from.
  [[nodiscard]] std::uint16_t instruction_address() const { return instruction_address_; }

  // Power on. The registers other than I, N, Q, X, P and R(0) keep what they had after a reset, so a machine that
  // starts cold clears them here.
  void power_on() {
    R.fill(0);
    D = 0;
    P = 0;
    X = 0;
    T = 0;
    DF = false;
    set_mode(Cdp1802Mode::Reset);
  }

  void set_mode(Cdp1802Mode mode) {
    if (mode == mode_ && mode != Cdp1802Mode::Reset) {
      return;
    }
    // RUN can't be entered from LOAD: a reset comes between, as the switches of an ELF do it.
    mode_ = mode;
    if (mode == Cdp1802Mode::Reset) {
      next_ = Step::Initialise;
      opcode_ = 0;
      execute_cycle_ = 0;
      IE = true;
      set_q(false);
    }
  }

  // One machine cycle.
  void cycle() {
    if (mode_ == Cdp1802Mode::Reset || mode_ == Cdp1802Mode::Pause) {
      // The CPU's timing stands still in S1 (reset) or where it was.
      link_.machine_cycle(Cdp1802State::Execute);
      return;
    }
    switch (next_) {
    case Step::Initialise:
      link_.machine_cycle(Cdp1802State::Execute);
      T = static_cast<std::uint8_t>((X << 4) | P);
      X = 0;
      P = 0;
      R[0] = 0;
      after_cycle(false);
      break;
    case Step::Fetch:
      link_.instruction_start(R[P], interrupted_);
      interrupted_ = false;
      link_.machine_cycle(Cdp1802State::Fetch);
      instruction_address_ = R[P];
      opcode_ = link_.fetch(R[P]++);
      execute_cycle_ = 0;
      next_ = Step::Execute;
      break;
    case Step::Execute:
      link_.machine_cycle(Cdp1802State::Execute);
      execute();
      break;
    case Step::DmaIn:
      link_.machine_cycle(Cdp1802State::Dma);
      link_.write(R[0], link_.dma_in());
      ++R[0];
      after_cycle(true);
      break;
    case Step::DmaOut:
      link_.machine_cycle(Cdp1802State::Dma);
      link_.dma_out(link_.read(R[0]));
      ++R[0];
      after_cycle(true);
      break;
    case Step::Interrupt:
      link_.machine_cycle(Cdp1802State::Interrupt);
      T = static_cast<std::uint8_t>((X << 4) | P);
      X = 2;
      P = 1;
      IE = false;
      interrupted_ = true;
      after_cycle(false);
      break;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1802", 1, [&] {
      archive.sync_array("r", std::span(R));
      archive.sync("d", D);
      archive.sync("p", P);
      archive.sync("x", X);
      archive.sync("t", T);
      archive.sync("df", DF);
      archive.sync("ie", IE);
      archive.sync("q", Q);
      archive.sync("mode", mode_);
      archive.sync("next", next_);
      archive.sync("opcode", opcode_);
      archive.sync("execute_cycle", execute_cycle_);
      archive.sync("branch_high", branch_high_);
      archive.sync("long_taken", long_taken_);
      archive.sync("interrupted", interrupted_);
      archive.sync("instruction_address", instruction_address_);
    });
  }

private:
  enum class Step : std::uint8_t { Initialise, Fetch, Execute, DmaIn, DmaOut, Interrupt };

  static constexpr std::uint8_t kIdle = 0x00;

  void set_q(bool level) {
    if (Q != level) {
      Q = level;
      link_.q_changed(level);
    }
  }

  // What the next cycle is, by the requests at this one's end: DMA in, DMA out, an interrupt, then the program.
  void after_cycle(bool interrupts) {
    if (link_.dma_in_request()) {
      next_ = Step::DmaIn;
    } else if (link_.dma_out_request()) {
      next_ = Step::DmaOut;
    } else if (interrupts && IE && link_.interrupt_request()) {
      next_ = Step::Interrupt;
    } else if (mode_ == Cdp1802Mode::Load) {
      opcode_ = kIdle; // LOAD idles until the next byte is put in
      next_ = Step::Execute;
    } else {
      next_ = Step::Fetch;
    }
  }

  std::uint8_t immediate() { return link_.read(R[P]++); }
  void set_low(std::size_t reg, std::uint8_t value) { R[reg] = static_cast<std::uint16_t>((R[reg] & 0xFF00) | value); }
  void set_high(std::size_t reg, std::uint8_t value) {
    R[reg] = static_cast<std::uint16_t>((R[reg] & 0x00FF) | (value << 8));
  }

  // left + right + carry, the carry out in DF. A subtraction adds the complement, so DF set means no borrow.
  void add(int left, int right, int carry) {
    const int sum = left + right + carry;
    D = static_cast<std::uint8_t>(sum);
    DF = sum > 0xFF;
  }

  void short_branch(bool taken) {
    const std::uint8_t target = link_.read(R[P]);
    if (taken) {
      set_low(P, target); // within the page the address byte is in
    } else {
      ++R[P];
    }
  }

  [[nodiscard]] bool condition(int number) const {
    switch (number & 3) {
    case 0:
      return true;
    case 1:
      return Q;
    case 2:
      return D == 0;
    default:
      return DF;
    }
  }

  // C0 to CF: a branch reads its high byte in the first cycle and its low one in the second; a skip steps over a byte
  // in each. Bit 3 turns the condition round.
  [[nodiscard]] bool long_taken() const {
    const bool upper = (opcode_ & 8) != 0;
    if ((opcode_ & 4) == 0) {
      return condition(opcode_) != upper;
    }
    if (opcode_ == 0xCC) {
      return IE;
    }
    return condition(opcode_) == upper; // NOP (C4) is the skip that is never taken
  }
  void execute_long(bool second) {
    const bool branch = (opcode_ & 4) == 0;
    if (!second) {
      long_taken_ = long_taken();
    }
    if (!branch) {
      R[P] = static_cast<std::uint16_t>(R[P] + (long_taken_ ? 1 : 0));
      return;
    }
    const std::uint8_t value = link_.read(R[P]);
    if (!second) {
      branch_high_ = value;
      ++R[P];
    } else if (long_taken_) {
      R[P] = static_cast<std::uint16_t>((branch_high_ << 8) | value);
    } else {
      ++R[P];
    }
  }

  void execute() {
    if ((opcode_ >> 4) == 0xC) {
      const bool second = execute_cycle_ != 0;
      execute_long(second);
      if (!second) {
        execute_cycle_ = 1; // requests wait for the second cycle
        return;
      }
    } else {
      execute_short();
    }
    after_cycle(true);
    if (opcode_ == kIdle && next_ == Step::Fetch) {
      next_ = Step::Execute; // IDL repeats until a DMA or an interrupt
    }
  }

  void execute_short() {
    const std::size_t n = opcode_ & 0xF;
    switch (opcode_ >> 4) {
    case 0x0: // LDN, and IDL, which leaves M(R(0)) on the bus
      if (n != 0) {
        D = link_.read(R[n]);
      }
      break;
    case 0x1: // INC
      ++R[n];
      break;
    case 0x2: // DEC
      --R[n];
      break;
    case 0x3:
      short_branch(short_taken());
      break;
    case 0x4: // LDA
      D = link_.read(R[n]);
      ++R[n];
      break;
    case 0x5: // STR
      link_.write(R[n], D);
      break;
    case 0x6:
      input_output(static_cast<int>(n));
      break;
    case 0x7:
      execute_control(static_cast<int>(n));
      break;
    case 0x8: // GLO
      D = static_cast<std::uint8_t>(R[n] & 0xFF);
      break;
    case 0x9: // GHI
      D = static_cast<std::uint8_t>(R[n] >> 8);
      break;
    case 0xA: // PLO
      set_low(n, D);
      break;
    case 0xB: // PHI
      set_high(n, D);
      break;
    case 0xD: // SEP
      P = static_cast<std::uint8_t>(n);
      break;
    case 0xE: // SEX
      X = static_cast<std::uint8_t>(n);
      break;
    default:
      execute_logic(static_cast<int>(n));
      break;
    }
  }

  // 30 to 3F: BR, BQ, BZ, BDF and B1 to B4, and with bit 3 set their opposites (38 is SKP).
  [[nodiscard]] bool short_taken() {
    const bool upper = (opcode_ & 8) != 0;
    const bool met = (opcode_ & 4) != 0 ? link_.flag(opcode_ & 3) : condition(opcode_);
    return met != upper;
  }

  void input_output(int n) {
    constexpr int kInput = 8;
    if (n == 0) { // IRX
      ++R[X];
    } else if (n < kInput) {
      const std::uint8_t value = link_.read(R[X]);
      link_.output(n, value); // with R(X) still on the address bus, where the CDP1869 reads it
      ++R[X];
    } else {
      // INP: the bus goes to memory as well as D. (68 is not an instruction of the 1802; the bus floats.)
      D = link_.input(n - kInput);
      link_.write(R[X], D);
    }
  }

  void execute_control(int n) {
    switch (n) {
    case 0x0: // RET
    case 0x1: // DIS
    {
      const std::uint8_t value = link_.read(R[X]);
      ++R[X];
      X = static_cast<std::uint8_t>(value >> 4);
      P = static_cast<std::uint8_t>(value & 0xF);
      IE = n == 0x0;
      break;
    }
    case 0x2: // LDXA
      D = link_.read(R[X]);
      ++R[X];
      break;
    case 0x3: // STXD
      link_.write(R[X], D);
      --R[X];
      break;
    case 0x4: // ADC
      add(link_.read(R[X]), D, DF ? 1 : 0);
      break;
    case 0x5: // SDB
      add(link_.read(R[X]), D ^ 0xFF, DF ? 1 : 0);
      break;
    case 0x6: // SHRC
    {
      const bool out = (D & 0x01) != 0;
      D = static_cast<std::uint8_t>((D >> 1) | (DF ? 0x80 : 0));
      DF = out;
      break;
    }
    case 0x7: // SMB
      add(D, link_.read(R[X]) ^ 0xFF, DF ? 1 : 0);
      break;
    case 0x8: // SAV
      link_.write(R[X], T);
      break;
    case 0x9: // MARK
      T = static_cast<std::uint8_t>((X << 4) | P);
      link_.write(R[2], T);
      X = P;
      --R[2];
      break;
    case 0xA: // REQ
    case 0xB: // SEQ
      set_q(n == 0xB);
      break;
    case 0xC: // ADCI
      add(immediate(), D, DF ? 1 : 0);
      break;
    case 0xD: // SDBI
      add(immediate(), D ^ 0xFF, DF ? 1 : 0);
      break;
    case 0xE: // SHLC
    {
      const bool out = (D & 0x80) != 0;
      D = static_cast<std::uint8_t>((D << 1) | (DF ? 1 : 0));
      DF = out;
      break;
    }
    default: // SMBI
      add(D, immediate() ^ 0xFF, DF ? 1 : 0);
      break;
    }
  }

  // F0 to FF: with bit 3 set the operand is the next byte, else M(R(X)).
  void execute_logic(int n) {
    if (n == 0x6) { // SHR
      DF = (D & 0x01) != 0;
      D = static_cast<std::uint8_t>(D >> 1);
      return;
    }
    if (n == 0xE) { // SHL
      DF = (D & 0x80) != 0;
      D = static_cast<std::uint8_t>(D << 1);
      return;
    }
    const std::uint8_t operand = (n & 8) != 0 ? immediate() : link_.read(R[X]);
    switch (n & 7) {
    case 0: // LDX, LDI
      D = operand;
      break;
    case 1: // OR, ORI
      D = static_cast<std::uint8_t>(D | operand);
      break;
    case 2: // AND, ANI
      D = static_cast<std::uint8_t>(D & operand);
      break;
    case 3: // XOR, XRI
      D = static_cast<std::uint8_t>(D ^ operand);
      break;
    case 4: // ADD, ADI
      add(operand, D, 0);
      break;
    case 5: // SD, SDI
      add(operand, D ^ 0xFF, 1);
      break;
    default: // SM, SMI
      add(D, operand ^ 0xFF, 1);
      break;
    }
  }

  Link& link_;
  Cdp1802Mode mode_ = Cdp1802Mode::Reset;
  Step next_ = Step::Initialise;
  std::uint8_t opcode_ = 0;
  std::uint8_t execute_cycle_ = 0;
  std::uint8_t branch_high_ = 0;
  bool long_taken_ = false;
  bool interrupted_ = false; // the next fetch is an interrupt routine's first
  std::uint16_t instruction_address_ = 0;
};

} // namespace vitrine::devices
