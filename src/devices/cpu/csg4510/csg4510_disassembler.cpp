// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/csg4510/csg4510_disassembler.h"

#include <array>
#include <cstdio>
#include <string_view>

namespace vitrine::devices {

namespace {

// Each opcode as its name and its operand's form, "*" a byte and "&" a word, "r" a branch's byte, "w" a branch's word
// and "z" the byte and branch of BBR and BBS. The table is the specification's opcode chart (2.3.7).
constexpr std::array<std::string_view, 256> kOpcodes{
    "BRK #*",    "ORA (*,X)", "CLE",       "SEE",        "TSB *",   "ORA *",   "ASL *",   "RMB0 *",
    "PHP",       "ORA #*",    "ASL A",     "TSY",        "TSB &",   "ORA &",   "ASL &",   "BBR0 z",
    "BPL r",     "ORA (*),Y", "ORA (*),Z", "BPL w",      "TRB *",   "ORA *,X", "ASL *,X", "RMB1 *",
    "CLC",       "ORA &,Y",   "INC A",     "INZ",        "TRB &",   "ORA &,X", "ASL &,X", "BBR1 z",
    "JSR &",     "AND (*,X)", "JSR (&)",   "JSR (&,X)",  "BIT *",   "AND *",   "ROL *",   "RMB2 *",
    "PLP",       "AND #*",    "ROL A",     "TYS",        "BIT &",   "AND &",   "ROL &",   "BBR2 z",
    "BMI r",     "AND (*),Y", "AND (*),Z", "BMI w",      "BIT *,X", "AND *,X", "ROL *,X", "RMB3 *",
    "SEC",       "AND &,Y",   "DEC A",     "DEZ",        "BIT &,X", "AND &,X", "ROL &,X", "BBR3 z",
    "RTI",       "EOR (*,X)", "NEG A",     "ASR A",      "ASR *",   "EOR *",   "LSR *",   "RMB4 *",
    "PHA",       "EOR #*",    "LSR A",     "TAZ",        "JMP &",   "EOR &",   "LSR &",   "BBR4 z",
    "BVC r",     "EOR (*),Y", "EOR (*),Z", "BVC w",      "ASR *,X", "EOR *,X", "LSR *,X", "RMB5 *",
    "CLI",       "EOR &,Y",   "PHY",       "TAB",        "MAP",     "EOR &,X", "LSR &,X", "BBR5 z",
    "RTS",       "ADC (*,X)", "RTN #*",    "BSR w",      "STZ *",   "ADC *",   "ROR *",   "RMB6 *",
    "PLA",       "ADC #*",    "ROR A",     "TZA",        "JMP (&)", "ADC &",   "ROR &",   "BBR6 z",
    "BVS r",     "ADC (*),Y", "ADC (*),Z", "BVS w",      "STZ *,X", "ADC *,X", "ROR *,X", "RMB7 *",
    "SEI",       "ADC &,Y",   "PLY",       "TBA",        "JMP (&,X)", "ADC &,X", "ROR &,X", "BBR7 z",
    "BRA r",     "STA (*,X)", "STA (*,SP),Y", "BRA w",   "STY *",   "STA *",   "STX *",   "SMB0 *",
    "DEY",       "BIT #*",    "TXA",       "STY &,X",    "STY &",   "STA &",   "STX &",   "BBS0 z",
    "BCC r",     "STA (*),Y", "STA (*),Z", "BCC w",      "STY *,X", "STA *,X", "STX *,Y", "SMB1 *",
    "TYA",       "STA &,Y",   "TXS",       "STX &,Y",    "STZ &",   "STA &,X", "STZ &,X", "BBS1 z",
    "LDY #*",    "LDA (*,X)", "LDX #*",    "LDZ #*",     "LDY *",   "LDA *",   "LDX *",   "SMB2 *",
    "TAY",       "LDA #*",    "TAX",       "LDZ &",      "LDY &",   "LDA &",   "LDX &",   "BBS2 z",
    "BCS r",     "LDA (*),Y", "LDA (*),Z", "BCS w",      "LDY *,X", "LDA *,X", "LDX *,Y", "SMB3 *",
    "CLV",       "LDA &,Y",   "TSX",       "LDZ &,X",    "LDY &,X", "LDA &,X", "LDX &,Y", "BBS3 z",
    "CPY #*",    "CMP (*,X)", "CPZ #*",    "DEW *",      "CPY *",   "CMP *",   "DEC *",   "SMB4 *",
    "INY",       "CMP #*",    "DEX",       "ASW &",      "CPY &",   "CMP &",   "DEC &",   "BBS4 z",
    "BNE r",     "CMP (*),Y", "CMP (*),Z", "BNE w",      "CPZ *",   "CMP *,X", "DEC *,X", "SMB5 *",
    "CLD",       "CMP &,Y",   "PHX",       "PHZ",        "CPZ &",   "CMP &,X", "DEC &,X", "BBS5 z",
    "CPX #*",    "SBC (*,X)", "LDA (*,SP),Y", "INW *",   "CPX *",   "SBC *",   "INC *",   "SMB6 *",
    "INX",       "SBC #*",    "EOM",       "ROW &",      "CPX &",   "SBC &",   "INC &",   "BBS6 z",
    "BEQ r",     "SBC (*),Y", "SBC (*),Z", "BEQ w",      "PHW #&",  "SBC *,X", "INC *,X", "SMB7 *",
    "SED",       "SBC &,Y",   "PLX",       "PLZ",        "PHW &",   "SBC &,X", "INC &,X", "BBS7 z",
};

std::string hex(unsigned value, int digits) {
  std::array<char, 16> text{};
  std::snprintf(text.data(), text.size(), "$%0*X", digits, value);
  return text.data();
}

} // namespace

Csg4510Disassembly disassemble_csg4510(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  Csg4510Disassembly out;
  const auto byte = [&](int offset) { return static_cast<unsigned>(peek(static_cast<std::uint16_t>(address + offset))); };
  const auto word = [&](int offset) { return byte(offset) | byte(offset + 1) << 8; };
  const auto branch = [&](int offset) {
    const int distance = static_cast<std::int8_t>(byte(offset));
    return hex(static_cast<std::uint16_t>(address + offset + 1 + distance), 4);
  };
  for (const char c : kOpcodes[byte(0)]) {
    switch (c) {
    case '*':
      out.text += hex(byte(1), 2);
      out.length = 2;
      break;
    case '&':
      out.text += hex(word(1), 4);
      out.length = 3;
      break;
    case 'r':
      out.text += branch(1);
      out.length = 2;
      break;
    case 'w':  // counted from the operand's second byte
      out.text += hex(static_cast<std::uint16_t>(address + 2 + word(1)), 4);
      out.length = 3;
      break;
    case 'z':
      out.text += hex(byte(1), 2) + "," + branch(2);
      out.length = 3;
      break;
    default: out.text += c; break;
    }
  }
  return out;
}

} // namespace vitrine::devices
