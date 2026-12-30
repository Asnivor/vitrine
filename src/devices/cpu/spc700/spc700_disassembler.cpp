// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A listing of the SPC700's instructions with Sony's names.

#include "devices/cpu/spc700/spc700.h"

#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>

namespace vitrine::devices {

namespace {

// In a line: d a byte of the direct page, i a value, a an address, b an address with a bit, r a branch's target; e is
// the second operand's byte, which comes first in memory. They follow a percent sign.
constexpr std::array<std::string_view, 8> kOperations = {"OR", "AND", "EOR", "CMP", "ADC", "SBC", "MOV", "MOV"};
constexpr std::array<std::string_view, 6> kShifts = {"ASL", "ROL", "LSR", "ROR", "DEC", "INC"};
constexpr std::array<std::string_view, 8> kBranches = {"BPL", "BMI", "BVC", "BVS", "BCC", "BCS", "BNE", "BEQ"};
constexpr std::array<std::string_view, 8> kBits = {"OR1 C,%b",  "OR1 C,/%b", "AND1 C,%b", "AND1 C,/%b",
                                                   "EOR1 C,%b", "MOV1 C,%b", "MOV1 %b,C", "NOT1 %b"};

struct Other {
  std::uint8_t opcode;
  std::string_view text;
};
constexpr std::array kOthers = std::to_array<Other>({
    {0x00, "NOP"},          {0x0D, "PUSH PSW"},   {0x0E, "TSET1 %a"},     {0x0F, "BRK"},          {0x1A, "DECW %d"},
    {0x1D, "DEC X"},        {0x1E, "CMP X,%a"},   {0x1F, "JMP [%a+X]"},   {0x20, "CLRP"},         {0x2D, "PUSH A"},
    {0x2E, "CBNE %d,%r"},   {0x2F, "BRA %r"},     {0x3A, "INCW %d"},      {0x3D, "INC X"},        {0x3E, "CMP X,%d"},
    {0x3F, "CALL %a"},      {0x40, "SETP"},       {0x4D, "PUSH X"},       {0x4E, "TCLR1 %a"},     {0x4F, "PCALL %d"},
    {0x5A, "CMPW YA,%d"},   {0x5D, "MOV X,A"},    {0x5E, "CMP Y,%a"},     {0x5F, "JMP %a"},       {0x60, "CLRC"},
    {0x6D, "PUSH Y"},       {0x6E, "DBNZ %d,%r"}, {0x6F, "RET"},          {0x7A, "ADDW YA,%d"},   {0x7D, "MOV A,X"},
    {0x7E, "CMP Y,%d"},     {0x7F, "RETI"},       {0x80, "SETC"},         {0x8D, "MOV Y,%i"},     {0x8E, "POP PSW"},
    {0x8F, "MOV %d,%e"},    {0x9A, "SUBW YA,%d"}, {0x9D, "MOV X,SP"},     {0x9E, "DIV YA,X"},     {0x9F, "XCN A"},
    {0xA0, "EI"},           {0xAD, "CMP Y,%i"},   {0xAE, "POP A"},        {0xAF, "MOV (X)+,A"},   {0xBA, "MOVW YA,%d"},
    {0xBD, "MOV SP,X"},     {0xBE, "DAS A"},      {0xBF, "MOV A,(X)+"},   {0xC0, "DI"},           {0xC4, "MOV %d,A"},
    {0xC5, "MOV %a,A"},     {0xC6, "MOV (X),A"},  {0xC7, "MOV [%d+X],A"}, {0xC8, "CMP X,%i"},     {0xC9, "MOV %a,X"},
    {0xCB, "MOV %d,Y"},     {0xCC, "MOV %a,Y"},   {0xCD, "MOV X,%i"},     {0xCE, "POP X"},        {0xCF, "MUL YA"},
    {0xD4, "MOV %d+X,A"},   {0xD5, "MOV %a+X,A"}, {0xD6, "MOV %a+Y,A"},   {0xD7, "MOV [%d]+Y,A"}, {0xD8, "MOV %d,X"},
    {0xD9, "MOV %d+Y,X"},   {0xDA, "MOVW %d,YA"}, {0xDB, "MOV %d+X,Y"},   {0xDC, "DEC Y"},        {0xDD, "MOV A,Y"},
    {0xDE, "CBNE %d+X,%r"}, {0xDF, "DAA A"},      {0xE0, "CLRV"},         {0xE9, "MOV X,%a"},     {0xEB, "MOV Y,%d"},
    {0xEC, "MOV Y,%a"},     {0xED, "NOTC"},       {0xEE, "POP Y"},        {0xEF, "SLEEP"},        {0xF8, "MOV X,%d"},
    {0xF9, "MOV X,%d+Y"},   {0xFA, "MOV %d,%s"},  {0xFB, "MOV Y,%d+X"},   {0xFC, "INC Y"},        {0xFD, "MOV Y,A"},
    {0xFE, "DBNZ Y,%r"},    {0xFF, "STOP"},
});

std::string pattern(std::uint8_t opcode) {
  for (const Other& other : kOthers) {
    if (other.opcode == opcode) {
      return std::string(other.text);
    }
  }
  const std::size_t row = opcode >> 5;
  const std::string name(kOperations[row]);
  switch (opcode & 0x1F) {
  case 0x01:
  case 0x11:
    return std::format("TCALL {}", opcode >> 4);
  case 0x02:
    return std::format("SET1 %d.{}", row);
  case 0x12:
    return std::format("CLR1 %d.{}", row);
  case 0x03:
    return std::format("BBS %d.{},%r", row);
  case 0x13:
    return std::format("BBC %d.{},%r", row);
  case 0x04:
    return name + " A,%d";
  case 0x05:
    return name + " A,%a";
  case 0x06:
    return name + " A,(X)";
  case 0x07:
    return name + " A,[%d+X]";
  case 0x08:
    return name + " A,%i";
  case 0x09:
    return name + " %d,%s";
  case 0x0A:
    return std::string(kBits[row]);
  case 0x10:
    return std::string(kBranches[row]) + " %r";
  case 0x14:
    return name + " A,%d+X";
  case 0x15:
    return name + " A,%a+X";
  case 0x16:
    return name + " A,%a+Y";
  case 0x17:
    return name + " A,[%d]+Y";
  case 0x18:
    return name + " %d,%e";
  case 0x19:
    return name + " (X),(Y)";
  default:
    break;
  }
  const std::string shifts(kShifts[row % kShifts.size()]);
  switch (opcode & 0x1F) {
  case 0x0B:
    return shifts + " %d";
  case 0x0C:
    return shifts + " %a";
  case 0x1B:
    return shifts + " %d+X";
  default:
    return shifts + " A";
  }
}

} // namespace

Spc700Line disassemble_spc700(std::uint16_t address, const std::uint8_t (&bytes)[3]) {
  const std::string text = pattern(bytes[0]);
  const auto holds = [&](std::string_view mark) { return text.find(mark) != std::string::npos; };
  // with two operands the source is the first byte
  const bool source_first = holds("%e") || holds("%s");
  const bool two = source_first || (holds("%d") && holds("%r"));
  const bool any = holds("%");
  Spc700Line line;
  line.length = two || holds("%a") || holds("%b") ? 3 : any ? 2 : 1;
  const unsigned word = static_cast<unsigned>(bytes[2]) << 8 | bytes[1];
  const unsigned direct = source_first ? bytes[2] : bytes[1];
  const unsigned distance = two ? bytes[2] : bytes[1];
  for (std::size_t at = 0; at < text.size(); ++at) {
    if (text[at] != '%') {
      line.text += text[at];
      continue;
    }
    switch (text[++at]) {
    case 'a':
      line.text += std::format("${:04X}", word);
      break;
    case 'b':
      line.text += std::format("${:04X}.{}", word & 0x1FFF, word >> 13);
      break;
    case 'd':
      line.text += std::format("${:02X}", direct);
      break;
    case 's':
      line.text += std::format("${:02X}", bytes[1]);
      break;
    case 'r': {
      const unsigned target = address + static_cast<unsigned>(line.length) + ((distance ^ 0x80) - 0x80);
      line.text += std::format("${:04X}", target & 0xFFFF);
      break;
    }
    default:
      line.text += std::format("#${:02X}", bytes[1]);
      break;
    }
  }
  return line;
}

} // namespace vitrine::devices
