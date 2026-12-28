// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/cpu/huc6280/huc6280.h"

#include <format>

namespace vitrine::devices {

const char* const HuC6280::kNames[] = {
    "ADC", "AND", "ASL", "BBR", "BBS", "BCC", "BCS", "BEQ", "BIT", "BMI", "BNE", "BPL", "BRA", "BRK", "BSR",
    "BVC", "BVS", "CLA", "CLC", "CLD", "CLI", "CLV", "CLX", "CLY", "CMP", "CPX", "CPY", "CSH", "CSL", "DEC",
    "DEX", "DEY", "EOR", "INC", "INX", "INY", "JMP", "JSR", "LDA", "LDX", "LDY", "LSR", "NOP", "ORA", "PHA",
    "PHP", "PHX", "PHY", "PLA", "PLP", "PLX", "PLY", "RMB", "ROL", "ROR", "RTI", "RTS", "SAX", "SAY", "SBC",
    "SEC", "SED", "SEI", "SET", "SMB", "ST0", "ST1", "ST2", "STA", "STX", "STY", "STZ", "SXY", "TAI", "TAM",
    "TAX", "TAY", "TDD", "TIA", "TII", "TIN", "TMA", "TRB", "TSB", "TST", "TSX", "TXA", "TXS", "TYA"};

// Opcode map from the Hudson software manual. Unassigned encodings consume one byte.
const HuC6280::Instruction HuC6280::kDecode[256] = {
    // $00
    {Operation::BRK, Mode::Implied},
    {Operation::ORA, Mode::IndirectX},
    {Operation::SXY, Mode::Implied},
    {Operation::ST0, Mode::Immediate},
    {Operation::TSB, Mode::Direct},
    {Operation::ORA, Mode::Direct},
    {Operation::ASL, Mode::Direct},
    {Operation::RMB, Mode::Direct},
    {Operation::PHP, Mode::Implied},
    {Operation::ORA, Mode::Immediate},
    {Operation::ASL, Mode::Accumulator},
    {Operation::NOP, Mode::Implied},
    {Operation::TSB, Mode::Absolute},
    {Operation::ORA, Mode::Absolute},
    {Operation::ASL, Mode::Absolute},
    {Operation::BBR, Mode::BitBranch},
    // $10
    {Operation::BPL, Mode::Relative},
    {Operation::ORA, Mode::IndirectY},
    {Operation::ORA, Mode::Indirect},
    {Operation::ST1, Mode::Immediate},
    {Operation::TRB, Mode::Direct},
    {Operation::ORA, Mode::DirectX},
    {Operation::ASL, Mode::DirectX},
    {Operation::RMB, Mode::Direct},
    {Operation::CLC, Mode::Implied},
    {Operation::ORA, Mode::AbsoluteY},
    {Operation::INC, Mode::Accumulator},
    {Operation::NOP, Mode::Implied},
    {Operation::TRB, Mode::Absolute},
    {Operation::ORA, Mode::AbsoluteX},
    {Operation::ASL, Mode::AbsoluteX},
    {Operation::BBR, Mode::BitBranch},
    // $20
    {Operation::JSR, Mode::Absolute},
    {Operation::AND, Mode::IndirectX},
    {Operation::SAX, Mode::Implied},
    {Operation::ST2, Mode::Immediate},
    {Operation::BIT, Mode::Direct},
    {Operation::AND, Mode::Direct},
    {Operation::ROL, Mode::Direct},
    {Operation::RMB, Mode::Direct},
    {Operation::PLP, Mode::Implied},
    {Operation::AND, Mode::Immediate},
    {Operation::ROL, Mode::Accumulator},
    {Operation::NOP, Mode::Implied},
    {Operation::BIT, Mode::Absolute},
    {Operation::AND, Mode::Absolute},
    {Operation::ROL, Mode::Absolute},
    {Operation::BBR, Mode::BitBranch},
    // $30
    {Operation::BMI, Mode::Relative},
    {Operation::AND, Mode::IndirectY},
    {Operation::AND, Mode::Indirect},
    {Operation::NOP, Mode::Implied},
    {Operation::BIT, Mode::DirectX},
    {Operation::AND, Mode::DirectX},
    {Operation::ROL, Mode::DirectX},
    {Operation::RMB, Mode::Direct},
    {Operation::SEC, Mode::Implied},
    {Operation::AND, Mode::AbsoluteY},
    {Operation::DEC, Mode::Accumulator},
    {Operation::NOP, Mode::Implied},
    {Operation::BIT, Mode::AbsoluteX},
    {Operation::AND, Mode::AbsoluteX},
    {Operation::ROL, Mode::AbsoluteX},
    {Operation::BBR, Mode::BitBranch},
    // $40
    {Operation::RTI, Mode::Implied},
    {Operation::EOR, Mode::IndirectX},
    {Operation::SAY, Mode::Implied},
    {Operation::TMA, Mode::Immediate},
    {Operation::BSR, Mode::Relative},
    {Operation::EOR, Mode::Direct},
    {Operation::LSR, Mode::Direct},
    {Operation::RMB, Mode::Direct},
    {Operation::PHA, Mode::Implied},
    {Operation::EOR, Mode::Immediate},
    {Operation::LSR, Mode::Accumulator},
    {Operation::NOP, Mode::Implied},
    {Operation::JMP, Mode::Absolute},
    {Operation::EOR, Mode::Absolute},
    {Operation::LSR, Mode::Absolute},
    {Operation::BBR, Mode::BitBranch},
    // $50
    {Operation::BVC, Mode::Relative},
    {Operation::EOR, Mode::IndirectY},
    {Operation::EOR, Mode::Indirect},
    {Operation::TAM, Mode::Immediate},
    {Operation::CSL, Mode::Implied},
    {Operation::EOR, Mode::DirectX},
    {Operation::LSR, Mode::DirectX},
    {Operation::RMB, Mode::Direct},
    {Operation::CLI, Mode::Implied},
    {Operation::EOR, Mode::AbsoluteY},
    {Operation::PHY, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::EOR, Mode::AbsoluteX},
    {Operation::LSR, Mode::AbsoluteX},
    {Operation::BBR, Mode::BitBranch},
    // $60
    {Operation::RTS, Mode::Implied},
    {Operation::ADC, Mode::IndirectX},
    {Operation::CLA, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::STZ, Mode::Direct},
    {Operation::ADC, Mode::Direct},
    {Operation::ROR, Mode::Direct},
    {Operation::RMB, Mode::Direct},
    {Operation::PLA, Mode::Implied},
    {Operation::ADC, Mode::Immediate},
    {Operation::ROR, Mode::Accumulator},
    {Operation::NOP, Mode::Implied},
    {Operation::JMP, Mode::JumpIndirect},
    {Operation::ADC, Mode::Absolute},
    {Operation::ROR, Mode::Absolute},
    {Operation::BBR, Mode::BitBranch},
    // $70
    {Operation::BVS, Mode::Relative},
    {Operation::ADC, Mode::IndirectY},
    {Operation::ADC, Mode::Indirect},
    {Operation::TII, Mode::Block},
    {Operation::STZ, Mode::DirectX},
    {Operation::ADC, Mode::DirectX},
    {Operation::ROR, Mode::DirectX},
    {Operation::RMB, Mode::Direct},
    {Operation::SEI, Mode::Implied},
    {Operation::ADC, Mode::AbsoluteY},
    {Operation::PLY, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::JMP, Mode::JumpIndexed},
    {Operation::ADC, Mode::AbsoluteX},
    {Operation::ROR, Mode::AbsoluteX},
    {Operation::BBR, Mode::BitBranch},
    // $80
    {Operation::BRA, Mode::Relative},
    {Operation::STA, Mode::IndirectX},
    {Operation::CLX, Mode::Implied},
    {Operation::TST, Mode::TestDirect},
    {Operation::STY, Mode::Direct},
    {Operation::STA, Mode::Direct},
    {Operation::STX, Mode::Direct},
    {Operation::SMB, Mode::Direct},
    {Operation::DEY, Mode::Implied},
    {Operation::BIT, Mode::Immediate},
    {Operation::TXA, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::STY, Mode::Absolute},
    {Operation::STA, Mode::Absolute},
    {Operation::STX, Mode::Absolute},
    {Operation::BBS, Mode::BitBranch},
    // $90
    {Operation::BCC, Mode::Relative},
    {Operation::STA, Mode::IndirectY},
    {Operation::STA, Mode::Indirect},
    {Operation::TST, Mode::TestAbsolute},
    {Operation::STY, Mode::DirectX},
    {Operation::STA, Mode::DirectX},
    {Operation::STX, Mode::DirectY},
    {Operation::SMB, Mode::Direct},
    {Operation::TYA, Mode::Implied},
    {Operation::STA, Mode::AbsoluteY},
    {Operation::TXS, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::STZ, Mode::Absolute},
    {Operation::STA, Mode::AbsoluteX},
    {Operation::STZ, Mode::AbsoluteX},
    {Operation::BBS, Mode::BitBranch},
    // $a0
    {Operation::LDY, Mode::Immediate},
    {Operation::LDA, Mode::IndirectX},
    {Operation::LDX, Mode::Immediate},
    {Operation::TST, Mode::TestDirectX},
    {Operation::LDY, Mode::Direct},
    {Operation::LDA, Mode::Direct},
    {Operation::LDX, Mode::Direct},
    {Operation::SMB, Mode::Direct},
    {Operation::TAY, Mode::Implied},
    {Operation::LDA, Mode::Immediate},
    {Operation::TAX, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::LDY, Mode::Absolute},
    {Operation::LDA, Mode::Absolute},
    {Operation::LDX, Mode::Absolute},
    {Operation::BBS, Mode::BitBranch},
    // $b0
    {Operation::BCS, Mode::Relative},
    {Operation::LDA, Mode::IndirectY},
    {Operation::LDA, Mode::Indirect},
    {Operation::TST, Mode::TestAbsoluteX},
    {Operation::LDY, Mode::DirectX},
    {Operation::LDA, Mode::DirectX},
    {Operation::LDX, Mode::DirectY},
    {Operation::SMB, Mode::Direct},
    {Operation::CLV, Mode::Implied},
    {Operation::LDA, Mode::AbsoluteY},
    {Operation::TSX, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::LDY, Mode::AbsoluteX},
    {Operation::LDA, Mode::AbsoluteX},
    {Operation::LDX, Mode::AbsoluteY},
    {Operation::BBS, Mode::BitBranch},
    // $c0
    {Operation::CPY, Mode::Immediate},
    {Operation::CMP, Mode::IndirectX},
    {Operation::CLY, Mode::Implied},
    {Operation::TDD, Mode::Block},
    {Operation::CPY, Mode::Direct},
    {Operation::CMP, Mode::Direct},
    {Operation::DEC, Mode::Direct},
    {Operation::SMB, Mode::Direct},
    {Operation::INY, Mode::Implied},
    {Operation::CMP, Mode::Immediate},
    {Operation::DEX, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::CPY, Mode::Absolute},
    {Operation::CMP, Mode::Absolute},
    {Operation::DEC, Mode::Absolute},
    {Operation::BBS, Mode::BitBranch},
    // $d0
    {Operation::BNE, Mode::Relative},
    {Operation::CMP, Mode::IndirectY},
    {Operation::CMP, Mode::Indirect},
    {Operation::TIN, Mode::Block},
    {Operation::CSH, Mode::Implied},
    {Operation::CMP, Mode::DirectX},
    {Operation::DEC, Mode::DirectX},
    {Operation::SMB, Mode::Direct},
    {Operation::CLD, Mode::Implied},
    {Operation::CMP, Mode::AbsoluteY},
    {Operation::PHX, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::CMP, Mode::AbsoluteX},
    {Operation::DEC, Mode::AbsoluteX},
    {Operation::BBS, Mode::BitBranch},
    // $e0
    {Operation::CPX, Mode::Immediate},
    {Operation::SBC, Mode::IndirectX},
    {Operation::NOP, Mode::Implied},
    {Operation::TIA, Mode::Block},
    {Operation::CPX, Mode::Direct},
    {Operation::SBC, Mode::Direct},
    {Operation::INC, Mode::Direct},
    {Operation::SMB, Mode::Direct},
    {Operation::INX, Mode::Implied},
    {Operation::SBC, Mode::Immediate},
    {Operation::NOP, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::CPX, Mode::Absolute},
    {Operation::SBC, Mode::Absolute},
    {Operation::INC, Mode::Absolute},
    {Operation::BBS, Mode::BitBranch},
    // $f0
    {Operation::BEQ, Mode::Relative},
    {Operation::SBC, Mode::IndirectY},
    {Operation::SBC, Mode::Indirect},
    {Operation::TAI, Mode::Block},
    {Operation::SET, Mode::Implied},
    {Operation::SBC, Mode::DirectX},
    {Operation::INC, Mode::DirectX},
    {Operation::SMB, Mode::Direct},
    {Operation::SED, Mode::Implied},
    {Operation::SBC, Mode::AbsoluteY},
    {Operation::PLX, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::NOP, Mode::Implied},
    {Operation::SBC, Mode::AbsoluteX},
    {Operation::INC, Mode::AbsoluteX},
    {Operation::BBS, Mode::BitBranch},
};

void HuC6280::timer_control(std::uint8_t data) {
  // HB-20. Only the start edge loads the counter. Stopping resets the prescaler.
  bool enable = (data & 1) != 0;
  if (enable && !running_) {
    counter_ = reload_;
  }
  if (!enable) {
    prescaler_ = kTimerPeriod;
  }
  running_ = enable;
}

void HuC6280::advance_timer(int clocks) {
  if (!running_) {
    return;
  }
  prescaler_ -= clocks;
  while (prescaler_ <= 0) {
    prescaler_ += kTimerPeriod;
    if (counter_ == 0) {
      counter_ = reload_;
      requests_ |= Timer; // TIQ stays high until the interrupt request register is written.
    } else {
      --counter_;
    }
  }
}

void HuC6280::flag(Flag bit, bool value) {
  status_ = static_cast<std::uint8_t>(value ? status_ | bit : status_ & ~bit);
}

std::uint8_t HuC6280::result(int value) {
  auto byte = static_cast<std::uint8_t>(value);
  flag(Zero, byte == 0);
  flag(Negative, (byte & 0x80) != 0);
  return byte;
}

// ADC and SBC share the binary adder. In decimal mode the two nibble corrections
// leave V alone (Hudson software manual, ADC and SBC status register tables).
std::uint8_t HuC6280::arithmetic(std::uint8_t left, std::uint8_t right, bool subtract) {
  const int operand = subtract ? 255 - right : right;
  const int carry = status_ & Carry;
  int sum = left + operand + carry;
  if ((status_ & Decimal) == 0) {
    flag(Overflow, ((left ^ sum) & (operand ^ sum) & 0x80) != 0);
  } else {
    int units = (left & 15) + (operand & 15) + carry;
    if (subtract) {
      flag(Carry, sum >= 256);
      return result(sum - (units < 16 ? 6 : 0) - (sum < 256 ? 96 : 0));
    }
    if (units > 9) {
      sum += 6;
    }
    if (sum >= 160) {
      sum += 96;
    }
  }
  flag(Carry, sum >= 256);
  return result(sum);
}

std::string HuC6280::disassemble(std::uint16_t pc, const std::array<std::uint8_t, 7>& bytes, int& size) {
  auto [operation, mode] = kDecode[bytes[0]];
  std::string text = kNames[static_cast<int>(operation)];
  if (operation == Operation::RMB || operation == Operation::SMB || mode == Mode::BitBranch) {
    text += static_cast<char>('0' + ((bytes[0] >> 4) & 7));
  }
  size = 1;
  auto byte = [&]() { return std::format("${:02X}", bytes[size++]); };
  auto word = [&]() {
    int value = bytes[size] | (bytes[size + 1] << 8);
    size += 2;
    return std::format("${:04X}", value);
  };
  auto relative = [&]() {
    auto offset = static_cast<std::int8_t>(bytes[size++]);
    return std::format("${:04X}", static_cast<std::uint16_t>(pc + size + offset));
  };
  using enum Mode;
  if (operation == Operation::TST) {
    text += " #" + byte() + ",";
  } else if (mode != Implied) {
    text += " ";
  }
  switch (mode) {
  case Implied:
    if (operation == Operation::BRK) {
      size = 2;
    }
    break;
  case Accumulator:
    text += "A";
    break;
  case Immediate:
    text += "#" + byte();
    break;
  case TestDirect:
  case Direct:
    text += byte();
    break;
  case TestDirectX:
  case DirectX:
    text += byte() + ",X";
    break;
  case DirectY:
    text += byte() + ",Y";
    break;
  case TestAbsolute:
  case Absolute:
    text += word();
    break;
  case TestAbsoluteX:
  case AbsoluteX:
    text += word() + ",X";
    break;
  case AbsoluteY:
    text += word() + ",Y";
    break;
  case Indirect:
    text += "(" + byte() + ")";
    break;
  case IndirectX:
    text += "(" + byte() + ",X)";
    break;
  case IndirectY:
    text += "(" + byte() + "),Y";
    break;
  case JumpIndirect:
    text += "(" + word() + ")";
    break;
  case JumpIndexed:
    text += "(" + word() + ",X)";
    break;
  case BitBranch:
    text += byte() + ",";
    [[fallthrough]];
  case Relative:
    text += relative();
    break;
  case Block:
    text += word();
    text += "," + word();
    text += "," + word();
    break;
  }
  return text;
}
} // namespace vitrine::devices
