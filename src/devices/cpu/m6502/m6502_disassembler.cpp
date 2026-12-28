// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/m6502/m6502_disassembler.h"

#include <array>
#include <cstdio>

namespace vitrine::devices {

namespace {

enum Mode : std::uint8_t { Imp, Acc, Imm, Zp, Zpx, Zpy, Abs, Abx, Aby, Ind, Izx, Izy, Rel, Izp, Iax, Zpr };

struct Op {
  const char* name;
  Mode mode;
};

// The NMOS 6502, undocumented opcodes included (their common names)
constexpr std::array<Op, 256> kNmos = {{
    {"BRK", Imp}, {"ORA", Izx}, {"JAM", Imp}, {"SLO", Izx}, {"NOP", Zp},  {"ORA", Zp},  {"ASL", Zp},  {"SLO", Zp},
    {"PHP", Imp}, {"ORA", Imm}, {"ASL", Acc}, {"ANC", Imm}, {"NOP", Abs}, {"ORA", Abs}, {"ASL", Abs}, {"SLO", Abs},
    {"BPL", Rel}, {"ORA", Izy}, {"JAM", Imp}, {"SLO", Izy}, {"NOP", Zpx}, {"ORA", Zpx}, {"ASL", Zpx}, {"SLO", Zpx},
    {"CLC", Imp}, {"ORA", Aby}, {"NOP", Imp}, {"SLO", Aby}, {"NOP", Abx}, {"ORA", Abx}, {"ASL", Abx}, {"SLO", Abx},
    {"JSR", Abs}, {"AND", Izx}, {"JAM", Imp}, {"RLA", Izx}, {"BIT", Zp},  {"AND", Zp},  {"ROL", Zp},  {"RLA", Zp},
    {"PLP", Imp}, {"AND", Imm}, {"ROL", Acc}, {"ANC", Imm}, {"BIT", Abs}, {"AND", Abs}, {"ROL", Abs}, {"RLA", Abs},
    {"BMI", Rel}, {"AND", Izy}, {"JAM", Imp}, {"RLA", Izy}, {"NOP", Zpx}, {"AND", Zpx}, {"ROL", Zpx}, {"RLA", Zpx},
    {"SEC", Imp}, {"AND", Aby}, {"NOP", Imp}, {"RLA", Aby}, {"NOP", Abx}, {"AND", Abx}, {"ROL", Abx}, {"RLA", Abx},
    {"RTI", Imp}, {"EOR", Izx}, {"JAM", Imp}, {"SRE", Izx}, {"NOP", Zp},  {"EOR", Zp},  {"LSR", Zp},  {"SRE", Zp},
    {"PHA", Imp}, {"EOR", Imm}, {"LSR", Acc}, {"ALR", Imm}, {"JMP", Abs}, {"EOR", Abs}, {"LSR", Abs}, {"SRE", Abs},
    {"BVC", Rel}, {"EOR", Izy}, {"JAM", Imp}, {"SRE", Izy}, {"NOP", Zpx}, {"EOR", Zpx}, {"LSR", Zpx}, {"SRE", Zpx},
    {"CLI", Imp}, {"EOR", Aby}, {"NOP", Imp}, {"SRE", Aby}, {"NOP", Abx}, {"EOR", Abx}, {"LSR", Abx}, {"SRE", Abx},
    {"RTS", Imp}, {"ADC", Izx}, {"JAM", Imp}, {"RRA", Izx}, {"NOP", Zp},  {"ADC", Zp},  {"ROR", Zp},  {"RRA", Zp},
    {"PLA", Imp}, {"ADC", Imm}, {"ROR", Acc}, {"ARR", Imm}, {"JMP", Ind}, {"ADC", Abs}, {"ROR", Abs}, {"RRA", Abs},
    {"BVS", Rel}, {"ADC", Izy}, {"JAM", Imp}, {"RRA", Izy}, {"NOP", Zpx}, {"ADC", Zpx}, {"ROR", Zpx}, {"RRA", Zpx},
    {"SEI", Imp}, {"ADC", Aby}, {"NOP", Imp}, {"RRA", Aby}, {"NOP", Abx}, {"ADC", Abx}, {"ROR", Abx}, {"RRA", Abx},
    {"NOP", Imm}, {"STA", Izx}, {"NOP", Imm}, {"SAX", Izx}, {"STY", Zp},  {"STA", Zp},  {"STX", Zp},  {"SAX", Zp},
    {"DEY", Imp}, {"NOP", Imm}, {"TXA", Imp}, {"ANE", Imm}, {"STY", Abs}, {"STA", Abs}, {"STX", Abs}, {"SAX", Abs},
    {"BCC", Rel}, {"STA", Izy}, {"JAM", Imp}, {"SHA", Izy}, {"STY", Zpx}, {"STA", Zpx}, {"STX", Zpy}, {"SAX", Zpy},
    {"TYA", Imp}, {"STA", Aby}, {"TXS", Imp}, {"TAS", Aby}, {"SHY", Abx}, {"STA", Abx}, {"SHX", Aby}, {"SHA", Aby},
    {"LDY", Imm}, {"LDA", Izx}, {"LDX", Imm}, {"LAX", Izx}, {"LDY", Zp},  {"LDA", Zp},  {"LDX", Zp},  {"LAX", Zp},
    {"TAY", Imp}, {"LDA", Imm}, {"TAX", Imp}, {"LXA", Imm}, {"LDY", Abs}, {"LDA", Abs}, {"LDX", Abs}, {"LAX", Abs},
    {"BCS", Rel}, {"LDA", Izy}, {"JAM", Imp}, {"LAX", Izy}, {"LDY", Zpx}, {"LDA", Zpx}, {"LDX", Zpy}, {"LAX", Zpy},
    {"CLV", Imp}, {"LDA", Aby}, {"TSX", Imp}, {"LAS", Aby}, {"LDY", Abx}, {"LDA", Abx}, {"LDX", Aby}, {"LAX", Aby},
    {"CPY", Imm}, {"CMP", Izx}, {"NOP", Imm}, {"DCP", Izx}, {"CPY", Zp},  {"CMP", Zp},  {"DEC", Zp},  {"DCP", Zp},
    {"INY", Imp}, {"CMP", Imm}, {"DEX", Imp}, {"SBX", Imm}, {"CPY", Abs}, {"CMP", Abs}, {"DEC", Abs}, {"DCP", Abs},
    {"BNE", Rel}, {"CMP", Izy}, {"JAM", Imp}, {"DCP", Izy}, {"NOP", Zpx}, {"CMP", Zpx}, {"DEC", Zpx}, {"DCP", Zpx},
    {"CLD", Imp}, {"CMP", Aby}, {"NOP", Imp}, {"DCP", Aby}, {"NOP", Abx}, {"CMP", Abx}, {"DEC", Abx}, {"DCP", Abx},
    {"CPX", Imm}, {"SBC", Izx}, {"NOP", Imm}, {"ISB", Izx}, {"CPX", Zp},  {"SBC", Zp},  {"INC", Zp},  {"ISB", Zp},
    {"INX", Imp}, {"SBC", Imm}, {"NOP", Imp}, {"SBC", Imm}, {"CPX", Abs}, {"SBC", Abs}, {"INC", Abs}, {"ISB", Abs},
    {"BEQ", Rel}, {"SBC", Izy}, {"JAM", Imp}, {"ISB", Izy}, {"NOP", Zpx}, {"SBC", Zpx}, {"INC", Zpx}, {"ISB", Zpx},
    {"SED", Imp}, {"SBC", Aby}, {"NOP", Imp}, {"ISB", Aby}, {"NOP", Abx}, {"SBC", Abx}, {"INC", Abx}, {"ISB", Abx},
}};

// The 65C12's own instructions and undefined opcodes over the NMOS table
Op cmos(std::uint8_t op) {
  switch (op) {
  case 0x04:
    return {"TSB", Zp};
  case 0x0C:
    return {"TSB", Abs};
  case 0x12:
    return {"ORA", Izp};
  case 0x14:
    return {"TRB", Zp};
  case 0x1A:
    return {"INC", Acc};
  case 0x1C:
    return {"TRB", Abs};
  case 0x32:
    return {"AND", Izp};
  case 0x34:
    return {"BIT", Zpx};
  case 0x3A:
    return {"DEC", Acc};
  case 0x3C:
    return {"BIT", Abx};
  case 0x52:
    return {"EOR", Izp};
  case 0x5A:
    return {"PHY", Imp};
  case 0x64:
    return {"STZ", Zp};
  case 0x72:
    return {"ADC", Izp};
  case 0x74:
    return {"STZ", Zpx};
  case 0x7A:
    return {"PLY", Imp};
  case 0x7C:
    return {"JMP", Iax};
  case 0x80:
    return {"BRA", Rel};
  case 0x89:
    return {"BIT", Imm};
  case 0x92:
    return {"STA", Izp};
  case 0x9C:
    return {"STZ", Abs};
  case 0x9E:
    return {"STZ", Abx};
  case 0xB2:
    return {"LDA", Izp};
  case 0xD2:
    return {"CMP", Izp};
  case 0xDA:
    return {"PHX", Imp};
  case 0xF2:
    return {"SBC", Izp};
  case 0xFA:
    return {"PLX", Imp};
  default:
    break;
  }
  const int lo = op & 0x0F;
  if (lo == 0x3 || lo == 0x7 || lo == 0xB || lo == 0xF) {
    return {"NOP", Imp};
  }
  if (lo == 0x2 && op != 0xA2) {
    return {"NOP", Imm};
  }
  if (op == 0x44) {
    return {"NOP", Zp};
  }
  if (op == 0x54 || op == 0xD4 || op == 0xF4) {
    return {"NOP", Zpx};
  }
  if (op == 0x5C || op == 0xDC || op == 0xFC) {
    return {"NOP", Abs};
  }
  return kNmos[op];
}

// What WDC's 65C02 adds to it. The bit's number is part of the name.
Op wdc(std::uint8_t op) {
  static constexpr std::array<const char*, 32> kNames = {
      "RMB0", "RMB1", "RMB2", "RMB3", "RMB4", "RMB5", "RMB6", "RMB7", "SMB0", "SMB1", "SMB2",
      "SMB3", "SMB4", "SMB5", "SMB6", "SMB7", "BBR0", "BBR1", "BBR2", "BBR3", "BBR4", "BBR5",
      "BBR6", "BBR7", "BBS0", "BBS1", "BBS2", "BBS3", "BBS4", "BBS5", "BBS6", "BBS7"};
  if (op == 0xCB) {
    return {"WAI", Imp};
  }
  if (op == 0xDB) {
    return {"STP", Imp};
  }
  if ((op & 7) != 7) {
    return cmos(op);
  }
  const bool branch = (op & 8) != 0;
  return {kNames[static_cast<std::size_t>((op >> 4) + (branch ? 16 : 0))], branch ? Zpr : Zp};
}

} // namespace

M6502Disassembly disassemble_m6502(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek,
                                   M6502Variant variant) {
  const std::uint8_t op = peek(address);
  const bool bits_only = variant == M6502Variant::Rockwell65C02;
  const Op o = variant == M6502Variant::Cmos65C12 || (bits_only && (op & 7) != 7) ? cmos(op)
               : variant == M6502Variant::Wdc65C02 || bits_only                   ? wdc(op)
                                                                                  : kNmos[op];
  const std::uint8_t b1 = peek(static_cast<std::uint16_t>(address + 1));
  const std::uint8_t b2 = peek(static_cast<std::uint16_t>(address + 2));
  const int word = b1 | (b2 << 8);
  char buf[32];
  int length = 1;
  switch (o.mode) {
  case Imp:
    std::snprintf(buf, sizeof buf, "%s", o.name);
    break;
  case Acc:
    std::snprintf(buf, sizeof buf, "%s A", o.name);
    break;
  case Imm:
    std::snprintf(buf, sizeof buf, "%s #&%02X", o.name, b1);
    length = 2;
    break;
  case Zp:
    std::snprintf(buf, sizeof buf, "%s &%02X", o.name, b1);
    length = 2;
    break;
  case Zpx:
    std::snprintf(buf, sizeof buf, "%s &%02X,X", o.name, b1);
    length = 2;
    break;
  case Zpy:
    std::snprintf(buf, sizeof buf, "%s &%02X,Y", o.name, b1);
    length = 2;
    break;
  case Abs:
    std::snprintf(buf, sizeof buf, "%s &%04X", o.name, word);
    length = 3;
    break;
  case Abx:
    std::snprintf(buf, sizeof buf, "%s &%04X,X", o.name, word);
    length = 3;
    break;
  case Aby:
    std::snprintf(buf, sizeof buf, "%s &%04X,Y", o.name, word);
    length = 3;
    break;
  case Ind:
    std::snprintf(buf, sizeof buf, "%s (&%04X)", o.name, word);
    length = 3;
    break;
  case Iax:
    std::snprintf(buf, sizeof buf, "%s (&%04X,X)", o.name, word);
    length = 3;
    break;
  case Izx:
    std::snprintf(buf, sizeof buf, "%s (&%02X,X)", o.name, b1);
    length = 2;
    break;
  case Izy:
    std::snprintf(buf, sizeof buf, "%s (&%02X),Y", o.name, b1);
    length = 2;
    break;
  case Izp:
    std::snprintf(buf, sizeof buf, "%s (&%02X)", o.name, b1);
    length = 2;
    break;
  case Rel:
    std::snprintf(buf, sizeof buf, "%s &%04X", o.name,
                  static_cast<unsigned>((address + 2 + static_cast<std::int8_t>(b1)) & 0xFFFF));
    length = 2;
    break;
  case Zpr:
    std::snprintf(buf, sizeof buf, "%s &%02X,&%04X", o.name, b1,
                  static_cast<unsigned>((address + 3 + static_cast<std::int8_t>(b2)) & 0xFFFF));
    length = 3;
    break;
  }
  return {buf, length};
}

} // namespace vitrine::devices
