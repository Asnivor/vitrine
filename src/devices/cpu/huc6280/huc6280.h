// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/HuC6280/HuC6280.cs (the timer reading near a
// borrow), MIT
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::devices {

// Hudson HuC6280 in the PC Engine. The host supplies a concrete bus with advance(master clocks),
// read(physical, instruction stream), write(physical, byte) and store(VDC port, byte).
// Set the two IRQ inputs during advance. Each step ends at an instruction boundary, including
// the complete block transfer unless the bus requests a frame boundary between bytes.
class HuC6280 {
public:
  enum Flag {
    Carry = 1,
    Zero = 2,
    Interrupt = 4,
    Decimal = 8,
    Break = 16,
    Transfer = 32,
    Overflow = 64,
    Negative = 128
  };
  enum Request { Irq2 = 1, Irq1 = 2, Timer = 4 };
  static constexpr int kSlow = 12, kFast = 3;
  static constexpr int kTimerPeriod = 1024 * kFast;
  std::uint16_t pc_ = 0;
  std::uint8_t a_ = 0, x_ = 0, y_ = 0, sp_ = 0xff, status_ = Interrupt | Break;
  std::array<std::uint8_t, 8> mpr_{};
  std::uint8_t latch_ = 0, divider_ = kSlow;
  std::uint8_t requests_ = 0, disabled_ = 0, sampled_ = 0;
  std::uint8_t reload_ = 0, counter_ = 0;
  bool running_ = false;
  int prescaler_ = kTimerPeriod;
  std::uint8_t block_ = 0;
  std::uint16_t source_ = 0, destination_ = 0, length_ = 0;
  int alternating_ = 1;

  std::uint32_t physical(std::uint16_t address) const {
    return (static_cast<std::uint32_t>(mpr_[address >> 13]) << 13) | (address & 0x1fff);
  }
  void timer_control(std::uint8_t data);
  void advance_timer(int clocks);
  // Battle Royale at $E2F3 waits for a nonzero timer with reload zero. The
  // borrow is visible before TIQ. Window from BizHawk HuC6280.ReadTimerValue.
  std::uint8_t timer_value() const {
    return running_ && prescaler_ < 5 * kFast ? static_cast<std::uint8_t>((counter_ - 1) & 127) : counter_;
  }
  template <class Bus>
  void reset(Bus& bus);
  template <class Bus>
  void step(Bus& bus);
  static std::string disassemble(std::uint16_t pc, const std::array<std::uint8_t, 7>& bytes, int& size);

private:
  enum class Operation {
    ADC,
    AND,
    ASL,
    BBR,
    BBS,
    BCC,
    BCS,
    BEQ,
    BIT,
    BMI,
    BNE,
    BPL,
    BRA,
    BRK,
    BSR,
    BVC,
    BVS,
    CLA,
    CLC,
    CLD,
    CLI,
    CLV,
    CLX,
    CLY,
    CMP,
    CPX,
    CPY,
    CSH,
    CSL,
    DEC,
    DEX,
    DEY,
    EOR,
    INC,
    INX,
    INY,
    JMP,
    JSR,
    LDA,
    LDX,
    LDY,
    LSR,
    NOP,
    ORA,
    PHA,
    PHP,
    PHX,
    PHY,
    PLA,
    PLP,
    PLX,
    PLY,
    RMB,
    ROL,
    ROR,
    RTI,
    RTS,
    SAX,
    SAY,
    SBC,
    SEC,
    SED,
    SEI,
    SET,
    SMB,
    ST0,
    ST1,
    ST2,
    STA,
    STX,
    STY,
    STZ,
    SXY,
    TAI,
    TAM,
    TAX,
    TAY,
    TDD,
    TIA,
    TII,
    TIN,
    TMA,
    TRB,
    TSB,
    TST,
    TSX,
    TXA,
    TXS,
    TYA
  };
  enum class Mode {
    Implied,
    Accumulator,
    Immediate,
    Direct,
    DirectX,
    DirectY,
    Absolute,
    AbsoluteX,
    AbsoluteY,
    IndirectX,
    IndirectY,
    Indirect,
    JumpIndirect,
    JumpIndexed,
    Relative,
    BitBranch,
    Block,
    TestDirect,
    TestAbsolute,
    TestDirectX,
    TestAbsoluteX
  };
  struct Instruction {
    Operation operation;
    Mode mode;
  };
  static const Instruction kDecode[256];
  static const char* const kNames[];
  void flag(Flag bit, bool value);
  std::uint8_t result(int value);
  std::uint8_t arithmetic(std::uint8_t left, std::uint8_t right, bool subtract);
  template <class Bus>
  void cycle(Bus& bus);
  template <class Bus>
  std::uint8_t read(Bus& bus, std::uint16_t address, bool stream = false);
  template <class Bus>
  void write(Bus& bus, std::uint16_t address, std::uint8_t data);
};
} // namespace vitrine::devices

#include "devices/cpu/huc6280/huc6280.inl"
