// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x86/x86_disassembler.h"

#include <array>
#include <cstddef>
#include <format>
#include <string_view>

namespace vitrine::devices {

namespace {

constexpr std::array<const char*, 8> kByteRegisters = {"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"};
constexpr std::array<const char*, 8> kWordRegisters = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
constexpr std::array<const char*, 8> kSegments = {"ES", "CS", "SS", "DS", "FS", "GS", "?6", "?7"};
constexpr std::array<const char*, 8> kAddressing16 = {"BX+SI", "BX+DI", "BP+SI", "BP+DI", "SI", "DI", "BP", "BX"};
constexpr std::array<const char*, 16> kConditions = {"O", "NO", "B", "NB", "Z", "NZ", "BE", "NBE",
                                                     "S", "NS", "P", "NP", "L", "NL", "LE", "NLE"};
constexpr std::array<const char*, 8> kArithmetic = {"ADD", "OR", "ADC", "SBB", "AND", "SUB", "XOR", "CMP"};
constexpr std::array<const char*, 8> kShifts = {"ROL", "ROR", "RCL", "RCR", "SHL", "SHR", "SAL", "SAR"};

// An opcode's mnemonic and operands. An operand is a letter for where it is and one for its size:
//   E r/m, G reg, R reg as r/m only, M memory only, S segment register, C/D/T control, debug, test register,
//   I immediate, J relative, O address, A far address, X the opcode's low three bits' register;
//   b byte, w word, v word or dword by the operand size, d dword, s byte sign-extended to v, z near offset or far
//   pointer (no size shown), q none.
// Anything else is shown as it is, but "eAX" means AX or EAX. '|' in a mnemonic gives the 32-bit form after it.
struct Entry {
  const char* mnemonic;
  const char* operands = "";
};

constexpr const char* kUndefined = nullptr;

constexpr std::array<Entry, 256> make_primary() {
  std::array<Entry, 256> table{};
  constexpr std::array<const char*, 6> kForms = {"Eb,Gb", "Ev,Gv", "Gb,Eb", "Gv,Ev", "AL,Ib", "eAX,Iv"};
  for (std::size_t operation = 0; operation < 8; ++operation) {
    for (std::size_t form = 0; form < kForms.size(); ++form) {
      table[operation * 8 + form] = {kArithmetic[operation], kForms[form]};
    }
  }
  constexpr std::array<const char*, 4> kFirstSegments = {"ES", "CS", "SS", "DS"};
  for (std::size_t i = 0; i < 4; ++i) {
    table[0x06 + i * 8] = {"PUSH", kFirstSegments[i]};
    table[0x07 + i * 8] = {"POP", kFirstSegments[i]};
  }
  table[0x27] = {"DAA"};
  table[0x2F] = {"DAS"};
  table[0x37] = {"AAA"};
  table[0x3F] = {"AAS"};
  for (std::size_t i = 0; i < 8; ++i) {
    table[0x40 + i] = {"INC", "Xv"};
    table[0x48 + i] = {"DEC", "Xv"};
    table[0x50 + i] = {"PUSH", "Xv"};
    table[0x58 + i] = {"POP", "Xv"};
    table[0x90 + i] = {"XCHG", "eAX,Xv"};
    table[0xB0 + i] = {"MOV", "Xb,Ib"};
    table[0xB8 + i] = {"MOV", "Xv,Iv"};
    table[0xD8 + i] = {"ESC"};
  }
  for (std::size_t i = 0; i < 16; ++i) {
    table[0x70 + i] = {"J", "Jb"};
  }
  table[0x60] = {"PUSHA|PUSHAD"};
  table[0x61] = {"POPA|POPAD"};
  table[0x62] = {"BOUND", "Gv,Mq"};
  table[0x63] = {"ARPL", "Ew,Gw"};
  table[0x68] = {"PUSH", "Iv"};
  table[0x69] = {"IMUL", "Gv,Ev,Iv"};
  table[0x6A] = {"PUSH", "Is"};
  table[0x6B] = {"IMUL", "Gv,Ev,Is"};
  table[0x6C] = {"INSB"};
  table[0x6D] = {"INSW|INSD"};
  table[0x6E] = {"OUTSB"};
  table[0x6F] = {"OUTSW|OUTSD"};
  table[0x80] = {"#A", "Eb,Ib"};
  table[0x81] = {"#A", "Ev,Iv"};
  table[0x82] = {"#A", "Eb,Ib"};
  table[0x83] = {"#A", "Ev,Is"};
  table[0x84] = {"TEST", "Eb,Gb"};
  table[0x85] = {"TEST", "Ev,Gv"};
  table[0x86] = {"XCHG", "Eb,Gb"};
  table[0x87] = {"XCHG", "Ev,Gv"};
  table[0x88] = {"MOV", "Eb,Gb"};
  table[0x89] = {"MOV", "Ev,Gv"};
  table[0x8A] = {"MOV", "Gb,Eb"};
  table[0x8B] = {"MOV", "Gv,Ev"};
  table[0x8C] = {"MOV", "Ew,Sw"};
  table[0x8D] = {"LEA", "Gv,Mq"};
  table[0x8E] = {"MOV", "Sw,Ew"};
  table[0x8F] = {"POP", "Ev"};
  table[0x90] = {"NOP"};
  table[0x98] = {"CBW|CWDE"};
  table[0x99] = {"CWD|CDQ"};
  table[0x9A] = {"CALL", "Az"};
  table[0x9B] = {"WAIT"};
  table[0x9C] = {"PUSHF|PUSHFD"};
  table[0x9D] = {"POPF|POPFD"};
  table[0x9E] = {"SAHF"};
  table[0x9F] = {"LAHF"};
  table[0xA0] = {"MOV", "AL,Oq"};
  table[0xA1] = {"MOV", "eAX,Oq"};
  table[0xA2] = {"MOV", "Oq,AL"};
  table[0xA3] = {"MOV", "Oq,eAX"};
  table[0xA4] = {"MOVSB"};
  table[0xA5] = {"MOVSW|MOVSD"};
  table[0xA6] = {"CMPSB"};
  table[0xA7] = {"CMPSW|CMPSD"};
  table[0xA8] = {"TEST", "AL,Ib"};
  table[0xA9] = {"TEST", "eAX,Iv"};
  table[0xAA] = {"STOSB"};
  table[0xAB] = {"STOSW|STOSD"};
  table[0xAC] = {"LODSB"};
  table[0xAD] = {"LODSW|LODSD"};
  table[0xAE] = {"SCASB"};
  table[0xAF] = {"SCASW|SCASD"};
  table[0xC0] = {"#S", "Eb,Ib"};
  table[0xC1] = {"#S", "Ev,Ib"};
  table[0xC2] = {"RET", "Iw"};
  table[0xC3] = {"RET"};
  table[0xC4] = {"LES", "Gv,Mq"};
  table[0xC5] = {"LDS", "Gv,Mq"};
  table[0xC6] = {"MOV", "Eb,Ib"};
  table[0xC7] = {"MOV", "Ev,Iv"};
  table[0xC8] = {"ENTER", "Iw,Ib"};
  table[0xC9] = {"LEAVE"};
  table[0xCA] = {"RETF", "Iw"};
  table[0xCB] = {"RETF"};
  table[0xCC] = {"INT3"};
  table[0xCD] = {"INT", "Ib"};
  table[0xCE] = {"INTO"};
  table[0xCF] = {"IRET|IRETD"};
  table[0xD0] = {"#S", "Eb,1"};
  table[0xD1] = {"#S", "Ev,1"};
  table[0xD2] = {"#S", "Eb,CL"};
  table[0xD3] = {"#S", "Ev,CL"};
  table[0xD4] = {"AAM", "Ib"};
  table[0xD5] = {"AAD", "Ib"};
  table[0xD6] = {"SALC"};
  table[0xD7] = {"XLAT"};
  table[0xE0] = {"LOOPNZ", "Jb"};
  table[0xE1] = {"LOOPZ", "Jb"};
  table[0xE2] = {"LOOP", "Jb"};
  table[0xE3] = {"JCXZ", "Jb"};
  table[0xE4] = {"IN", "AL,Ib"};
  table[0xE5] = {"IN", "eAX,Ib"};
  table[0xE6] = {"OUT", "Ib,AL"};
  table[0xE7] = {"OUT", "Ib,eAX"};
  table[0xE8] = {"CALL", "Jv"};
  table[0xE9] = {"JMP", "Jv"};
  table[0xEA] = {"JMP", "Az"};
  table[0xEB] = {"JMP", "Jb"};
  table[0xEC] = {"IN", "AL,DX"};
  table[0xED] = {"IN", "eAX,DX"};
  table[0xEE] = {"OUT", "DX,AL"};
  table[0xEF] = {"OUT", "DX,eAX"};
  table[0xF1] = {"INT1"};
  table[0xF4] = {"HLT"};
  table[0xF5] = {"CMC"};
  table[0xF6] = {"#M", "Eb"};
  table[0xF7] = {"#M", "Ev"};
  table[0xF8] = {"CLC"};
  table[0xF9] = {"STC"};
  table[0xFA] = {"CLI"};
  table[0xFB] = {"STI"};
  table[0xFC] = {"CLD"};
  table[0xFD] = {"STD"};
  table[0xFE] = {"#I", "Eb"};
  table[0xFF] = {"#I", "Ev"};
  return table;
}

constexpr std::array<Entry, 256> kPrimary = make_primary();

// 0F xx of the 286 and later.
Entry extended(std::uint8_t opcode, X86Model model) {
  if (opcode < 0x07 || opcode == 0x08 || opcode == 0x09) {
    switch (opcode) {
    case 0x00: return {"#6"};
    case 0x01: return {"#7"};
    case 0x02: return {"LAR", "Gv,Ew"};
    case 0x03: return {"LSL", "Gv,Ew"};
    case 0x05: return {model == X86Model::k80286 ? "LOADALL" : kUndefined};
    case 0x06: return {"CLTS"};
    case 0x08: return {model == X86Model::k80486 ? "INVD" : kUndefined};
    case 0x09: return {model == X86Model::k80486 ? "WBINVD" : kUndefined};
    default: return {kUndefined};
    }
  }
  if (model < X86Model::k80386) {
    return {kUndefined};
  }
  if ((opcode & 0xF0) == 0x80) {
    return {"J", "Jv"};
  }
  if ((opcode & 0xF0) == 0x90) {
    return {"SET", "Eb"};
  }
  if (model == X86Model::k80486) {
    if ((opcode & 0xF8) == 0xC8) {
      return {"BSWAP", "Xd"};
    }
    switch (opcode) {
    case 0xB0: return {"CMPXCHG", "Eb,Gb"};
    case 0xB1: return {"CMPXCHG", "Ev,Gv"};
    case 0xC0: return {"XADD", "Eb,Gb"};
    case 0xC1: return {"XADD", "Ev,Gv"};
    default: break;
    }
  }
  switch (opcode) {
  case 0x07: return {"LOADALL"};
  case 0x20: return {"MOV", "Rd,Cd"};
  case 0x21: return {"MOV", "Rd,Dd"};
  case 0x22: return {"MOV", "Cd,Rd"};
  case 0x23: return {"MOV", "Dd,Rd"};
  case 0x24: return {"MOV", "Rd,Td"};
  case 0x26: return {"MOV", "Td,Rd"};
  case 0xA0: return {"PUSH", "FS"};
  case 0xA1: return {"POP", "FS"};
  case 0xA3: return {"BT", "Ev,Gv"};
  case 0xA4: return {"SHLD", "Ev,Gv,Ib"};
  case 0xA5: return {"SHLD", "Ev,Gv,CL"};
  case 0xA8: return {"PUSH", "GS"};
  case 0xA9: return {"POP", "GS"};
  case 0xAB: return {"BTS", "Ev,Gv"};
  case 0xAC: return {"SHRD", "Ev,Gv,Ib"};
  case 0xAD: return {"SHRD", "Ev,Gv,CL"};
  case 0xAF: return {"IMUL", "Gv,Ev"};
  case 0xB2: return {"LSS", "Gv,Mq"};
  case 0xB3: return {"BTR", "Ev,Gv"};
  case 0xB4: return {"LFS", "Gv,Mq"};
  case 0xB5: return {"LGS", "Gv,Mq"};
  case 0xB6: return {"MOVZX", "Gv,Eb"};
  case 0xB7: return {"MOVZX", "Gv,Ew"};
  case 0xBA: return {"#B", "Ev,Ib"};
  case 0xBB: return {"BTC", "Ev,Gv"};
  case 0xBC: return {"BSF", "Gv,Ev"};
  case 0xBD: return {"BSR", "Gv,Ev"};
  case 0xBE: return {"MOVSX", "Gv,Eb"};
  case 0xBF: return {"MOVSX", "Gv,Ew"};
  default: return {kUndefined};
  }
}

// 0F xx of NEC's V20 and V30, with NEC's names.
Entry nec_extended(std::uint8_t opcode) {
  constexpr std::array<const char*, 4> kBitOperations = {"TEST1", "CLR1", "SET1", "NOT1"};
  if ((opcode & 0xE0) == 0x00 && opcode >= 0x10) {
    constexpr std::array<const char*, 4> kForms = {"Eb,CL", "Ev,CL", "Eb,Ib", "Ev,Ib"};
    return {kBitOperations[(opcode >> 1) & 3], kForms[static_cast<std::size_t>((opcode & 1) | ((opcode >> 2) & 2))]};
  }
  switch (opcode) {
  case 0x20: return {"ADD4S"};
  case 0x22: return {"SUB4S"};
  case 0x26: return {"CMP4S"};
  case 0x28: return {"ROL4", "Eb"};
  case 0x2A: return {"ROR4", "Eb"};
  case 0x31: return {"INS", "Eb,Gb"};
  case 0x33: return {"EXT", "Eb,Gb"};
  case 0x39: return {"INS", "Eb,Ib"};
  case 0x3B: return {"EXT", "Eb,Ib"};
  case 0xFF: return {"BRKEM", "Ib"};
  default: return {kUndefined};
  }
}

const char* group_mnemonic(char group, int reg, X86Model model) {
  constexpr std::array<const char*, 8> kGroupM = {"TEST", "TEST", "NOT", "NEG", "MUL", "IMUL", "DIV", "IDIV"};
  constexpr std::array<const char*, 8> kGroupI = {"INC", "DEC", "CALL", "CALL FAR", "JMP", "JMP FAR", "PUSH", "PUSH"};
  constexpr std::array<const char*, 8> kGroup6 = {"SLDT", "STR", "LLDT", "LTR", "VERR", "VERW", nullptr, nullptr};
  constexpr std::array<const char*, 8> kGroup7 = {"SGDT", "SIDT", "LGDT", "LIDT", "SMSW", nullptr, "LMSW", "INVLPG"};
  constexpr std::array<const char*, 8> kGroupB = {nullptr, nullptr, nullptr, nullptr, "BT", "BTS", "BTR", "BTC"};
  const auto index = static_cast<std::size_t>(reg);
  switch (group) {
  case 'A': return kArithmetic[index];
  case 'S': return reg == 6 && model == X86Model::k8086 ? "SETMO" : kShifts[index];
  case 'M': return kGroupM[index];
  case 'I': return reg == 7 && model != X86Model::k8086 && model != X86Model::kV20 ? kUndefined : kGroupI[index];
  case '6': return kGroup6[index];
  case '7': return reg == 7 && model != X86Model::k80486 ? kUndefined : kGroup7[index];
  default: return kGroupB[index];
  }
}

// ESC: the 8087's instruction, or an empty string if it has none there. `memory` is the operand if it is in memory.
std::string floating(std::uint8_t opcode, std::uint8_t modrm, const std::string& memory) {
  const auto reg = static_cast<std::size_t>((modrm >> 3) & 7);
  const int rm = modrm & 7;
  const auto group = static_cast<std::size_t>(opcode & 7);
  constexpr std::array<const char*, 8> kBinary = {"ADD", "MUL", "COM", "COMP", "SUB", "SUBR", "DIV", "DIVR"};
  if (!memory.empty()) {
    if ((group & 1) == 0) {
      constexpr std::array<const char*, 4> kSizes = {"DWORD", "DWORD", "QWORD", "WORD"};
      return std::format("F{}{} {} {}", (group & 2) != 0 ? "I" : "", kBinary[reg], kSizes[group >> 1], memory);
    }
    constexpr std::array<std::array<const char*, 8>, 4> kLoads = {{
        {"FLD DWORD", nullptr, "FST DWORD", "FSTP DWORD", "FLDENV", "FLDCW", "FSTENV", "FSTCW"},
        {"FILD DWORD", nullptr, "FIST DWORD", "FISTP DWORD", nullptr, "FLD TBYTE", nullptr, "FSTP TBYTE"},
        {"FLD QWORD", nullptr, "FST QWORD", "FSTP QWORD", "FRSTOR", nullptr, "FSAVE", "FSTSW"},
        {"FILD WORD", nullptr, "FIST WORD", "FISTP WORD", "FBLD", "FILD QWORD", "FBSTP", "FISTP QWORD"},
    }};
    const char* name = kLoads[group >> 1][reg];
    return name == nullptr ? std::string{} : std::format("{} {}", name, memory);
  }
  switch (group) {
  case 0: return std::format("F{} ST, ST({})", kBinary[reg], rm);
  case 1: {
    if (reg == 0) {
      return std::format("FLD ST({})", rm);
    }
    if (reg == 1) {
      return std::format("FXCH ST({})", rm);
    }
    if (reg == 2) {
      return rm == 0 ? "FNOP" : "";
    }
    if (reg == 3) {
      return std::format("FSTP ST({})", rm);
    }
    constexpr std::array<const char*, 32> kNames = {
        "FCHS",  "FABS",   "",        "",        "FTST",   "FXAM",    "",        "",
        "FLD1",  "FLDL2T", "FLDL2E",  "FLDPI",   "FLDLG2", "FLDLN2",  "FLDZ",    "",
        "F2XM1", "FYL2X",  "FPTAN",   "FPATAN",  "FXTRACT", "FPREM1", "FDECSTP", "FINCSTP",
        "FPREM", "FYL2XP1", "FSQRT",  "FSINCOS", "FRNDINT", "FSCALE", "FSIN",    "FCOS"};
    return kNames[(reg - 4) * 8 + static_cast<std::size_t>(rm)];
  }
  case 2: return modrm == 0xE9 ? "FUCOMPP" : "";
  case 3: {
    constexpr std::array<const char*, 5> kNames = {"FENI", "FDISI", "FCLEX", "FINIT", "FSETPM"};
    return reg == 4 && rm < 5 ? kNames[static_cast<std::size_t>(rm)] : "";
  }
  case 4: {
    // The register forms subtract and divide the other way round from their encodings with ST as the destination.
    constexpr std::array<const char*, 8> kReversed = {"ADD", "MUL", "COM", "COMP", "SUBR", "SUB", "DIVR", "DIV"};
    return std::format("F{} ST({}), ST", kReversed[reg], rm);
  }
  case 5: {
    constexpr std::array<const char*, 8> kNames = {"FFREE", "FXCH", "FST", "FSTP", "FUCOM", "FUCOMP", "", ""};
    return kNames[reg][0] == '\0' ? "" : std::format("{} ST({})", kNames[reg], rm);
  }
  case 6: {
    if (reg == 3) {
      return rm == 1 ? "FCOMPP" : "";
    }
    constexpr std::array<const char*, 8> kReversed = {"ADDP", "MULP", "COMP", "", "SUBRP", "SUBP", "DIVRP", "DIVP"};
    return std::format("F{} ST({}), ST", kReversed[reg], rm);
  }
  default: return modrm == 0xE0 ? "FSTSW AX" : "";
  }
}

class Decoder {
public:
  Decoder(std::uint32_t offset, const std::function<std::uint8_t(std::uint32_t)>& read, X86Model model, bool code32)
      : read_(read), start_(offset), model_(model), code32_(code32), operand32_(code32), address32_(code32) {}

  X86Disassembly run();

private:
  std::uint32_t mask(std::uint32_t offset) const { return model_ >= X86Model::k80386 ? offset : offset & 0xFFFF; }
  std::uint8_t byte() { return read_(mask(start_ + static_cast<std::uint32_t>(length_++))); }
  std::uint32_t word() {
    const std::uint32_t low = byte();
    return low | (static_cast<std::uint32_t>(byte()) << 8);
  }
  std::uint32_t dword() {
    const std::uint32_t low = word();
    return low | (word() << 16);
  }
  void need_modrm() {
    if (!has_modrm_) {
      has_modrm_ = true;
      modrm_ = byte();
      if (modrm_ < 0xC0) {
        memory_ = memory_operand();
      }
    }
  }
  int reg() const { return (modrm_ >> 3) & 7; }
  bool prefix(std::uint8_t opcode);
  std::string memory_operand();
  std::string bracket(const std::string& inside) const {
    return override_.empty() ? "[" + inside + "]" : "[" + override_ + ":" + inside + "]";
  }
  std::string operand(std::string_view code);
  std::string register_name(int index, char size) const;
  static std::string number(std::uint32_t value) {
    std::string text = std::format("{:02X}h", value);
    return text[0] > '9' ? "0" + text : text;
  }
  static std::string signed_number(std::int32_t value) {
    return value < 0 ? "-" + number(0U - static_cast<std::uint32_t>(value))
                     : "+" + number(static_cast<std::uint32_t>(value));
  }

  const std::function<std::uint8_t(std::uint32_t)>& read_;
  std::uint32_t start_;
  X86Model model_;
  bool code32_;
  bool operand32_, address32_;
  int length_ = 0;
  std::uint8_t opcode_ = 0, modrm_ = 0;
  bool has_modrm_ = false;
  std::string memory_;
  std::string override_;
  std::string prefixes_;
};

bool Decoder::prefix(std::uint8_t opcode) {
  switch (opcode) {
  case 0x26: override_ = "ES"; return true;
  case 0x2E: override_ = "CS"; return true;
  case 0x36: override_ = "SS"; return true;
  case 0x3E: override_ = "DS"; return true;
  case 0xF0: prefixes_ += "LOCK "; return true;
  case 0xF1:
    if (model_ == X86Model::k8086) {
      prefixes_ += "LOCK ";
      return true;
    }
    return false;
  case 0xF2: prefixes_ += "REPNZ "; return true;
  case 0xF3: prefixes_ += "REP "; return true;
  default: break;
  }
  if (model_ == X86Model::kV20 && (opcode == 0x64 || opcode == 0x65)) {
    prefixes_ += opcode == 0x64 ? "REPNC " : "REPC ";
    return true;
  }
  if (model_ >= X86Model::k80386) {
    switch (opcode) {
    case 0x64: override_ = "FS"; return true;
    case 0x65: override_ = "GS"; return true;
    case 0x66: operand32_ = !code32_; return true;
    case 0x67: address32_ = !code32_; return true;
    default: break;
    }
  }
  return false;
}

std::string Decoder::register_name(int index, char size) const {
  const auto i = static_cast<std::size_t>(index);
  if (size == 'b') {
    return kByteRegisters[i];
  }
  const bool wide = size == 'd' || (size == 'v' && operand32_);
  return wide ? std::string("E") + kWordRegisters[i] : kWordRegisters[i];
}

std::string Decoder::memory_operand() {
  const int mode = modrm_ >> 6;
  const int rm = modrm_ & 7;
  std::string inside;
  if (!address32_) {
    if (mode == 0 && rm == 6) {
      return bracket(std::format("{:04X}h", word()));
    }
    inside = kAddressing16[static_cast<std::size_t>(rm)];
    if (mode == 1) {
      inside += signed_number(static_cast<std::int8_t>(byte()));
    } else if (mode == 2) {
      inside += signed_number(static_cast<std::int16_t>(word()));
    }
    return bracket(inside);
  }
  int base = rm;
  std::string scaled;
  if (rm == 4) {
    const std::uint8_t sib = byte();
    base = sib & 7;
    const int index = (sib >> 3) & 7;
    if (index != 4) {
      scaled = register_name(index, 'd');
      if ((sib >> 6) != 0) {
        scaled += std::format("*{}", 1 << (sib >> 6));
      }
    }
  }
  const bool no_base = mode == 0 && base == 5;
  if (!no_base) {
    inside = register_name(base, 'd');
  }
  if (!scaled.empty()) {
    inside += (inside.empty() ? "" : "+") + scaled;
  }
  if (no_base) {
    const std::uint32_t displacement = dword();
    inside += inside.empty() ? std::format("{:08X}h", displacement) : signed_number(static_cast<std::int32_t>(displacement));
  } else if (mode == 1) {
    inside += signed_number(static_cast<std::int8_t>(byte()));
  } else if (mode == 2) {
    inside += signed_number(static_cast<std::int32_t>(dword()));
  }
  return bracket(inside);
}

std::string Decoder::operand(std::string_view code) {
  if (code == "eAX") {
    return operand32_ ? "EAX" : "AX";
  }
  if (code.size() != 2 || code[1] < 'a') {
    return std::string(code);
  }
  const char size = code[1];
  const auto near_offset = [this](std::uint32_t target) {
    return operand32_ ? std::format("{:08X}h", target) : std::format("{:04X}h", target & 0xFFFF);
  };
  switch (code[0]) {
  case 'X': return register_name(opcode_ & 7, size);
  case 'G': return register_name(reg(), size);
  case 'S': return kSegments[static_cast<std::size_t>(model_ < X86Model::k80386 ? reg() & 3 : reg())];
  case 'C': return std::format("CR{}", reg());
  case 'D': return std::format("DR{}", reg());
  case 'T': return std::format("TR{}", reg());
  case 'R': return register_name(modrm_ & 7, size);
  case 'M': return memory_.empty() ? register_name(modrm_ & 7, 'v') : memory_;
  case 'E': return memory_.empty() ? register_name(modrm_ & 7, size) : memory_;
  case 'I':
    switch (size) {
    case 'b': return number(byte());
    case 'w': return number(word());
    case 's': {
      const auto value = static_cast<std::int8_t>(byte());
      return value < 0 ? signed_number(value) : number(static_cast<std::uint32_t>(value));
    }
    default: return number(operand32_ ? dword() : word());
    }
  case 'J': {
    const std::uint32_t distance = size == 'b'  ? static_cast<std::uint32_t>(static_cast<std::int8_t>(byte()))
                                   : operand32_ ? dword()
                                                : word();
    return near_offset(start_ + static_cast<std::uint32_t>(length_) + distance);
  }
  case 'O': return bracket(address32_ ? std::format("{:08X}h", dword()) : std::format("{:04X}h", word()));
  default: { // A
    const std::uint32_t target = operand32_ ? dword() : word();
    return std::format("{:04X}:{}", word(), near_offset(target));
  }
  }
}

X86Disassembly Decoder::run() {
  constexpr int kLongest = 15;
  opcode_ = byte();
  while (length_ < kLongest && prefix(opcode_)) {
    opcode_ = byte();
  }
  const auto undefined = [this] {
    return X86Disassembly{std::format("DB {}", number(read_(mask(start_)))), 1};
  };

  const bool original = model_ == X86Model::k8086;
  Entry entry = kPrimary[opcode_];
  if (original && (opcode_ & 0xF0) == 0x60) {
    entry = {"J", "Jb"};
  } else if (original && (opcode_ & 0xF6) == 0xC0) {
    entry = kPrimary[opcode_ | 2]; // C0, C1, C8 and C9 are RET and RETF again
  } else if (model_ == X86Model::kV20 && (opcode_ == 0x63 || opcode_ == 0x66 || opcode_ == 0x67)) {
    entry = {opcode_ == 0x66 || opcode_ == 0x67 ? "FPO2" : "UNDEF", "Ew"}; // 63 takes an operand and does nothing
  } else if (opcode_ == 0x63 && model_ < X86Model::k80286) {
    entry = {kUndefined};
  } else if (opcode_ == 0x0F && !original) {
    opcode_ = byte();
    entry = model_ == X86Model::kV20                                     ? nec_extended(opcode_)
            : model_ == X86Model::k80186                                 ? Entry{kUndefined}
                                                                         : extended(opcode_, model_);
  } else if (opcode_ == 0xD6 && model_ == X86Model::kV20) {
    entry = {"XLAT"};
  } else if (opcode_ == 0xF1 && model_ < X86Model::k80386) {
    entry = {kUndefined};
  }
  if (entry.mnemonic == nullptr) {
    return undefined();
  }

  std::string_view operands = entry.operands;
  std::string mnemonic;
  bool sized = false; // the size of a memory operand has to be said
  if (std::string_view(entry.mnemonic) == "ESC") {
    need_modrm();
    mnemonic = floating(opcode_, modrm_, memory_);
    if (mnemonic.empty()) {
      mnemonic = std::format("ESC {}, {}", number(static_cast<std::uint32_t>(((opcode_ & 7) << 3) | reg())),
                             memory_.empty() ? register_name(modrm_ & 7, 'w') : memory_);
    }
    return {prefixes_ + mnemonic, length_};
  }
  for (std::size_t i = 0; i + 1 < operands.size(); ++i) {
    const std::string_view letters = "EGSCDTRM";
    if (letters.find(operands[i]) != std::string_view::npos && operands[i + 1] >= 'a' && (i == 0 || operands[i - 1] == ',')) {
      need_modrm();
    }
  }
  if (entry.mnemonic[0] == '#') {
    need_modrm();
    const char group = entry.mnemonic[1];
    const char* name = group_mnemonic(group, reg(), model_);
    if (name == nullptr) {
      return undefined();
    }
    mnemonic = name;
    if (group == 'M' && reg() < 2) {
      operands = (opcode_ & 1) != 0 ? "Ev,Iv" : "Eb,Ib";
    } else if (group == '6') {
      operands = "Ew";
    } else if (group == '7') {
      operands = reg() == 4 || reg() == 6 ? "Ew" : "Mq";
    }
    sized = group != '7' || operands[0] == 'E';
  } else {
    mnemonic = entry.mnemonic;
    if (const auto bar = mnemonic.find('|'); bar != std::string::npos) {
      mnemonic = operand32_ ? mnemonic.substr(bar + 1) : mnemonic.substr(0, bar);
    }
    if (mnemonic == "J" || mnemonic == "SET") {
      mnemonic += kConditions[opcode_ & 15];
    } else if (mnemonic == "JCXZ" && address32_) {
      mnemonic = "JECXZ";
    }
    // Without a register beside it, or one of another size, a memory operand needs its size.
    sized = operands.find('G') == std::string_view::npos || mnemonic == "MOVZX" || mnemonic == "MOVSX";
    if (operands.find("Sw") != std::string_view::npos) {
      sized = false;
    }
  }

  if (operands.find('M') != std::string_view::npos && memory_.empty() && model_ >= X86Model::k80186) {
    return undefined(); // LEA, LES, BOUND... of a register; the 8086 and V20 use the last address instead
  }

  std::string text = prefixes_ + mnemonic;
  const bool compares = (opcode_ & 0xF6) == 0xA6;
  if (compares && prefixes_.ends_with("REP ")) {
    text = prefixes_.substr(0, prefixes_.size() - 1) + "Z " + mnemonic;
  }
  if (operands.empty() && !override_.empty()) {
    text = prefixes_ + override_ + ": " + mnemonic; // a string instruction or XLAT, or a prefix with no effect
  }
  const char* separator = " ";
  while (!operands.empty()) {
    const std::size_t comma = operands.find(',');
    const std::string_view code = operands.substr(0, comma);
    text += separator;
    if (sized && code[0] == 'E' && !memory_.empty()) {
      text += code[1] == 'b' ? "BYTE " : code[1] == 'v' && operand32_ ? "DWORD " : "WORD ";
    }
    text += operand(code);
    separator = ", ";
    operands = comma == std::string_view::npos ? std::string_view{} : operands.substr(comma + 1);
  }
  return {text, length_};
}

} // namespace

X86Disassembly disassemble_x86(std::uint32_t offset, const std::function<std::uint8_t(std::uint32_t)>& read,
                               X86Model model, bool code32) {
  return Decoder(offset, read, model, code32).run();
}

} // namespace vitrine::devices
