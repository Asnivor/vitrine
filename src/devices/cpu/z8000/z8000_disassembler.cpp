// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the instruction tables of Zilog's Z8000 CPU Reference Manual (1982).

#include "devices/cpu/z8000/z8000_disassembler.h"

#include <array>
#include <format>
#include <string_view>

namespace vitrine::devices {

namespace {

enum class Size : std::uint8_t { Byte, Word, Long, Quad };

constexpr std::array<std::string_view, 16> kConditions = {"F",  "LT", "LE", "ULE", "OV", "MI", "Z",  "C",
                                                          "",   "GE", "GT", "UGT", "NOV", "PL", "NZ", "NC"};

std::string register_name(unsigned index, Size size) {
  switch (size) {
  case Size::Byte: return std::format("{}{}", index < 8 ? "RH" : "RL", index & 7);
  case Size::Word: return std::format("R{}", index);
  case Size::Long: return std::format("RR{}", index);
  default: return std::format("RQ{}", index);
  }
}

class Reader {
public:
  Reader(std::uint32_t address, bool segmented, const std::function<std::uint16_t(std::uint32_t)>& read_word)
      : start_(address), segmented_(segmented), read_word_(read_word), opcode_(next()) {}

  Z8000Disassembly result() {
    std::string text = instruction();
    if (text.empty()) {
      length_ = 2;
      text = std::format("DW %{:04X}", opcode_);
    }
    return {std::move(text), length_};
  }

private:
  std::uint16_t next() {
    const std::uint32_t address = (start_ & 0x7F'0000) | ((start_ + static_cast<unsigned>(length_)) & 0xFFFE);
    length_ += 2;
    return read_word_(address);
  }

  // ---- operands ----
  [[nodiscard]] unsigned high_field() const { return (opcode_ >> 4) & 15; }
  [[nodiscard]] unsigned low_field() const { return opcode_ & 15; }
  [[nodiscard]] std::string pointer(unsigned index) const {
    return register_name(index, segmented_ ? Size::Long : Size::Word);
  }
  [[nodiscard]] std::string indirect(unsigned index) const { return "@" + pointer(index); }
  std::string immediate(Size size) {
    if (size == Size::Byte) {
      return std::format("#%{:02X}", next() & 0xFF);
    }
    const unsigned high = next();
    return size == Size::Long ? std::format("#%{:04X}{:04X}", high, next()) : std::format("#%{:04X}", high);
  }
  std::string direct(unsigned index) {
    const unsigned first = next();
    std::string text;
    if (!segmented_) {
      text = std::format("%{:04X}", first);
    } else if ((first & 0x8000) != 0) {
      text = std::format("<<{}>>%{:04X}", first >> 8 & 0x7F, next());
    } else {
      text = std::format("|<<{}>>%{:02X}|", first >> 8, first & 0xFF);
    }
    return index == 0 ? text : std::format("{}(R{})", text, index);
  }
  // The memory operand of a mode, or a register; an indirect one through no register is an immediate.
  std::string operand(unsigned mode, unsigned index, Size size) {
    if (mode == 2) {
      return register_name(index, size);
    }
    if (mode == 1) {
      return direct(index);
    }
    return index == 0 ? immediate(size) : indirect(index);
  }
  [[nodiscard]] std::string target(int distance) const {
    return std::format("%{:04X}", (start_ + static_cast<unsigned>(length_ + distance)) & 0xFFFF);
  }

  // ---- instructions ----
  std::string instruction() {
    const unsigned mode = opcode_ >> 14;
    if (mode == 3) {
      return short_form();
    }
    if ((opcode_ & 0x3000) != 0x3000) {
      return common(mode);
    }
    switch (mode) {
    case 0: return based();
    case 1: return control();
    default: return registers_only();
    }
  }

  std::string common(unsigned mode) {
    const unsigned operation = (opcode_ >> 8) & 0x3F;
    const Size size = (operation & 1) == 0 ? Size::Byte : Size::Word;
    const std::string_view suffix = size == Size::Byte ? "B" : "";
    if (operation < 0x0C || operation == 0x20 || operation == 0x21) {
      static constexpr std::array<std::string_view, 6> kNames = {"ADD", "SUB", "OR", "AND", "XOR", "CP"};
      const std::string_view name = operation >= 0x20 ? "LD" : kNames[operation >> 1];
      return std::format("{}{} {},{}", name, suffix, register_name(low_field(), size),
                         operand(mode, high_field(), size));
    }
    switch (operation) {
    case 0x0C:
    case 0x0D: return single(mode, size, suffix);
    case 0x0E:
    case 0x0F: return std::format("EXT%{:02X} #%{:02X}", opcode_ >> 8, opcode_ & 0xFF);
    case 0x10: return long_form("CPL", mode, Size::Long, Size::Long);
    case 0x12: return long_form("SUBL", mode, Size::Long, Size::Long);
    case 0x14: return long_form("LDL", mode, Size::Long, Size::Long);
    case 0x16: return long_form("ADDL", mode, Size::Long, Size::Long);
    case 0x18: return long_form("MULTL", mode, Size::Quad, Size::Long);
    case 0x19: return long_form("MULT", mode, Size::Long, Size::Word);
    case 0x1A: return long_form("DIVL", mode, Size::Quad, Size::Long);
    case 0x1B: return long_form("DIV", mode, Size::Long, Size::Word);
    case 0x11:
    case 0x13: {
      const Size pushed = operation == 0x11 ? Size::Long : Size::Word;
      const std::string from = mode == 0 ? indirect(low_field()) : operand(mode, low_field(), pushed);
      return std::format("PUSH{} {},{}", pushed == Size::Long ? "L" : "", indirect(high_field()), from);
    }
    case 0x15:
    case 0x17: {
      const Size popped = operation == 0x15 ? Size::Long : Size::Word;
      const std::string to = mode == 0 ? indirect(low_field()) : operand(mode, low_field(), popped);
      return std::format("POP{} {},{}", popped == Size::Long ? "L" : "", to, indirect(high_field()));
    }
    case 0x1C: return multiple(mode);
    case 0x1D:
      return mode == 2 ? "" : "LDL " + address(mode) + "," + register_name(low_field(), Size::Long);
    case 0x1E: {
      const auto condition = kConditions[low_field()];
      if (mode == 2) {
        return condition.empty() ? "RET" : std::format("RET {}", condition);
      }
      return std::format("JP {}{}{}", condition, condition.empty() ? "" : ",", address(mode));
    }
    case 0x1F: return mode == 2 ? "" : "CALL " + address(mode);
    case 0x22:
    case 0x23: return bit("RES", mode, size, suffix);
    case 0x24:
    case 0x25: return bit("SET", mode, size, suffix);
    case 0x26:
    case 0x27: return bit("BIT", mode, size, suffix);
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B:
      if (mode == 0 && high_field() == 0) {
        return "";
      }
      return std::format("{}{} {},#{}", operation < 0x2A ? "INC" : "DEC", suffix, operand(mode, high_field(), size),
                         low_field() + 1);
    case 0x2C:
    case 0x2D:
      if (mode == 0 && high_field() == 0) {
        return "";
      }
      return std::format("EX{} {},{}", suffix, register_name(low_field(), size), operand(mode, high_field(), size));
    default: // 2E and 2F
      if (mode == 2) {
        const auto condition = kConditions[low_field()];
        return std::format("TCC{} {}{}{}", suffix, condition, condition.empty() ? "" : ",",
                           register_name(high_field(), size));
      }
      if (mode == 0 && high_field() == 0) {
        return "";
      }
      return std::format("LD{} {},{}", suffix, address(mode), register_name(low_field(), size));
    }
  }

  std::string address(unsigned mode) { return mode == 0 ? indirect(high_field()) : direct(high_field()); }

  std::string long_form(std::string_view name, unsigned mode, Size destination, Size source) {
    return std::format("{} {},{}", name, register_name(low_field(), destination), operand(mode, high_field(), source));
  }

  std::string single(unsigned mode, Size size, std::string_view suffix) {
    const unsigned operation = low_field();
    if (mode == 2 && (operation & 1) != 0) {
      return flags(size);
    }
    if (mode == 0 && high_field() == 0) {
      return "";
    }
    switch (operation) {
    case 0: return std::format("COM{} {}", suffix, operand(mode, high_field(), size));
    case 2: return std::format("NEG{} {}", suffix, operand(mode, high_field(), size));
    case 4: return std::format("TEST{} {}", suffix, operand(mode, high_field(), size));
    case 6: return std::format("TSET{} {}", suffix, operand(mode, high_field(), size));
    case 8: return std::format("CLR{} {}", suffix, operand(mode, high_field(), size));
    case 1:
    case 5: {
      const std::string to = address(mode);
      return std::format("{}{} {},{}", operation == 1 ? "CP" : "LD", suffix, to, immediate(size));
    }
    case 9:
      return mode == 0 && size == Size::Word ? std::format("PUSH {},{}", indirect(high_field()), immediate(size)) : "";
    default: return "";
    }
  }

  std::string flags(Size size) const {
    const unsigned operation = low_field();
    if (size == Size::Byte) {
      const std::string name = register_name(high_field(), Size::Byte);
      return operation == 1 ? "LDCTLB " + name + ",FLAGS" : operation == 9 ? "LDCTLB FLAGS," + name : "";
    }
    if (operation == 7) {
      return "NOP";
    }
    if (operation > 5) {
      return "";
    }
    static constexpr std::array<std::string_view, 4> kFlags = {"C", "Z", "S", "P"};
    std::string list;
    for (unsigned i = 0; i < kFlags.size(); ++i) {
      if ((opcode_ & 0x80U >> i) != 0) {
        list += list.empty() ? " " : ",";
        list += kFlags[i];
      }
    }
    return (operation == 1 ? "SETFLG" : operation == 3 ? "RESFLG" : "COMFLG") + list;
  }

  std::string multiple(unsigned mode) {
    const unsigned operation = low_field();
    if (mode == 2 || operation == 8) {
      return (operation & 7) != 0 ? "" : "TESTL " + operand(mode, high_field(), Size::Long);
    }
    if (operation != 1 && operation != 9) {
      return "";
    }
    const unsigned fields = next();
    const std::string memory = address(mode);
    const std::string first = register_name(fields >> 8 & 15, Size::Word);
    const unsigned count = (fields & 15) + 1;
    return operation == 1 ? std::format("LDM {},{},#{}", first, memory, count)
                          : std::format("LDM {},{},#{}", memory, first, count);
  }

  std::string bit(std::string_view name, unsigned mode, Size size, std::string_view suffix) {
    if (mode == 0 && high_field() == 0) {
      const unsigned fields = next();
      return std::format("{}{} {},R{}", name, suffix, register_name(fields >> 8 & 15, size), low_field());
    }
    return std::format("{}{} {},#{}", name, suffix, operand(mode, high_field(), size), low_field());
  }

  // 30 to 3F.
  std::string based() {
    const unsigned operation = (opcode_ >> 8) & 15;
    if (operation == 9) {
      return "LDPS " + indirect(high_field());
    }
    if (operation == 10 || operation == 11) {
      return port(operation == 10 ? Size::Byte : Size::Word);
    }
    if (operation >= 12) {
      const Size size = (operation & 1) == 0 ? Size::Byte : Size::Word;
      const std::string_view suffix = size == Size::Byte ? "B" : "";
      const std::string value = register_name(low_field(), size);
      return operation < 14 ? std::format("IN{} {},@R{}", suffix, value, high_field())
                            : std::format("OUT{} @R{},{}", suffix, high_field(), value);
    }
    if (operation == 6 || operation == 8) {
      return opcode_ == 0x3600 ? "BPT" : "";
    }
    const unsigned base = high_field();
    const std::uint16_t extension = next();
    const std::string memory = base == 0 ? target(static_cast<std::int16_t>(extension))
                                         : std::format("{}(#%{:04X})", pointer(base), extension);
    return load(operation, memory, base == 0);
  }

  std::string load(unsigned operation, const std::string& memory, bool relative) {
    const std::string_view kind = relative ? "R" : "";
    if (operation == 4) {
      return std::format("LDA{} {},{}", kind, pointer(low_field()), memory);
    }
    const bool store = operation == 2 || operation == 3 || operation == 7;
    const Size size = operation >= 5 ? Size::Long : (operation & 1) == 0 ? Size::Byte : Size::Word;
    const std::string_view suffix = size == Size::Long ? "L" : size == Size::Byte ? "B" : "";
    const std::string value = register_name(low_field(), size);
    return store ? std::format("LD{}{} {},{}", kind, suffix, memory, value)
                 : std::format("LD{}{} {},{}", kind, suffix, value, memory);
  }

  std::string port(Size size) {
    const unsigned operation = low_field();
    const std::string_view special = (operation & 1) != 0 ? "S" : "";
    const bool out = (operation & 2) != 0;
    const std::string_view suffix = size == Size::Byte ? "B" : "";
    const unsigned extension = next();
    if ((operation & 0x0C) == 4) {
      const std::string value = register_name(high_field(), size);
      return out ? std::format("{}OUT{} %{:04X},{}", special, suffix, extension, value)
                 : std::format("{}IN{} {},%{:04X}", special, suffix, value, extension);
    }
    if ((operation & 4) != 0) {
      return "";
    }
    const bool repeats = (extension & 8) == 0;
    const std::string_view way = (operation & 8) != 0 ? "D" : "I";
    const std::string name =
        std::format("{}{}{}{}{}", special, out ? (repeats ? "OT" : "OUT") : "IN", way, repeats ? "R" : "", suffix);
    const unsigned to = extension >> 4 & 15;
    const unsigned count = extension >> 8 & 15;
    return out ? std::format("{} @R{},{},R{}", name, to, indirect(high_field()), count)
               : std::format("{} {},@R{},R{}", name, indirect(to), high_field(), count);
  }

  // 70 to 7F.
  std::string control() {
    const unsigned operation = (opcode_ >> 8) & 15;
    if (operation < 8 && operation != 6) {
      const unsigned index = next() >> 8 & 15;
      return high_field() == 0 ? "" : load(operation, std::format("{}(R{})", pointer(high_field()), index), false);
    }
    switch (operation) {
    case 6: return std::format("LDA {},{}", pointer(low_field()), direct(high_field()));
    case 9: return "LDPS " + direct(high_field());
    case 10: return (opcode_ & 0xFF) == 0 ? "HALT" : "";
    case 11:
      switch (opcode_ & 0xFF) {
      case 0x00: return "IRET";
      case 0x08: return "MSET";
      case 0x09: return "MRES";
      case 0x0A: return "MBIT";
      default: return low_field() == 13 ? std::format("MREQ R{}", high_field()) : "";
      }
    case 12: {
      if ((opcode_ & 0xF8) != 0) {
        return "";
      }
      static constexpr std::array<std::string_view, 4> kInterrupts = {" VI,NVI", " VI", " NVI", ""};
      return std::format("{}{}", (opcode_ & 4) != 0 ? "EI" : "DI", kInterrupts[opcode_ & 3]);
    }
    case 13: {
      static constexpr std::array<std::string_view, 8> kNames = {"",         "",        "FCW",    "REFRESH",
                                                                 "PSAPSEG", "PSAPOFF", "NSPSEG", "NSPOFF"};
      const auto name = kNames[opcode_ & 7];
      if (name.empty()) {
        return "";
      }
      return (opcode_ & 8) == 0 ? std::format("LDCTL R{},{}", high_field(), name)
                                : std::format("LDCTL {},R{}", name, high_field());
    }
    case 15: return std::format("SC #%{:02X}", opcode_ & 0xFF);
    default: return "";
    }
  }

  // B0 to BF.
  std::string registers_only() {
    const unsigned operation = (opcode_ >> 8) & 15;
    const Size size = (operation & 1) == 0 ? Size::Byte : Size::Word;
    const std::string_view suffix = size == Size::Byte ? "B" : "";
    const std::string low = register_name(low_field(), size);
    const std::string high = register_name(high_field(), size);
    switch (operation) {
    case 0: return low_field() == 0 ? "DAB " + high : "";
    case 1:
      switch (low_field()) {
      case 0: return "EXTSB " + register_name(high_field(), Size::Word);
      case 7: return "EXTSL " + register_name(high_field(), Size::Quad);
      case 10: return "EXTS " + register_name(high_field(), Size::Long);
      default: return "";
      }
    case 2:
    case 3: return shift(size, suffix);
    case 4:
    case 5: return std::format("ADC{} {},{}", suffix, low, high);
    case 6:
    case 7: return std::format("SBC{} {},{}", suffix, low, high);
    case 8: return translate();
    case 10:
    case 11: return block(size, suffix);
    case 12: return std::format("RRDB {},{}", low, high);
    case 13: return std::format("LDK {},#{}", high, low_field());
    case 14: return std::format("RLDB {},{}", low, high);
    default: return "";
    }
  }

  std::string shift(Size size, std::string_view suffix) {
    const unsigned operation = low_field();
    if ((operation & 1) == 0) {
      static constexpr std::array<std::string_view, 4> kNames = {"RL", "RR", "RLC", "RRC"};
      return std::format("{}{} {},#{}", kNames[operation >> 2], suffix, register_name(high_field(), size),
                         (operation & 2) != 0 ? 2 : 1);
    }
    const bool is_long = (operation & 4) != 0;
    if (is_long && size == Size::Byte) {
      return "";
    }
    const char kind = (operation & 8) != 0 ? 'A' : 'L';
    const std::string_view length = is_long ? "L" : suffix;
    const std::string value = register_name(high_field(), is_long ? Size::Long : size);
    const unsigned extension = next();
    if ((operation & 2) != 0) {
      return std::format("SD{}{} {},R{}", kind, length, value, extension >> 8 & 15);
    }
    const int count = static_cast<std::int8_t>(extension & 0xFF);
    return std::format("S{}{}{} {},#{}", count < 0 ? 'R' : 'L', kind, length, value, count < 0 ? -count : count);
  }

  std::string translate() {
    const unsigned operation = low_field();
    if ((operation & 1) != 0) {
      return "";
    }
    const unsigned extension = next();
    return std::format("TR{}{}{}B {},{},R{}", (operation & 2) != 0 ? "T" : "", (operation & 8) != 0 ? "D" : "I",
                       (operation & 4) != 0 ? "R" : "", indirect(high_field()), indirect(extension >> 4 & 15),
                       extension >> 8 & 15);
  }

  std::string block(Size size, std::string_view suffix) {
    const unsigned operation = low_field();
    const std::string_view way = (operation & 8) != 0 ? "D" : "I";
    if ((operation & 7) == 1) {
      const unsigned extension = next();
      return std::format("LD{}{}{} {},{},R{}", way, (extension & 8) == 0 ? "R" : "", suffix,
                         indirect(extension >> 4 & 15), indirect(high_field()), extension >> 8 & 15);
    }
    if ((operation & 1) != 0) {
      return "";
    }
    const unsigned extension = next();
    const bool strings = (operation & 2) != 0;
    const auto condition = kConditions[extension & 15];
    return std::format("CP{}{}{}{} {},{},R{}{}{}", strings ? "S" : "", way, (operation & 4) != 0 ? "R" : "", suffix,
                       strings ? indirect(extension >> 4 & 15) : register_name(extension >> 4 & 15, size),
                       indirect(high_field()), extension >> 8 & 15, condition.empty() ? "" : ",", condition);
  }

  // C0 to FF.
  std::string short_form() {
    const unsigned field = (opcode_ >> 8) & 15;
    const int low = opcode_ & 0xFF;
    switch ((opcode_ >> 12) & 3) {
    case 0: return std::format("LDB {},#%{:02X}", register_name(field, Size::Byte), low);
    case 1: {
      const int words = opcode_ & 0x0FFF;
      return "CALR " + target(-2 * (words >= 0x0800 ? words - 0x1000 : words));
    }
    case 2: {
      const auto condition = kConditions[field];
      return std::format("JR {}{}{}", condition, condition.empty() ? "" : ",",
                         target(2 * static_cast<std::int8_t>(low)));
    }
    default: {
      const bool word = (low & 0x80) != 0;
      return std::format("{} {},{}", word ? "DJNZ" : "DBJNZ", register_name(field, word ? Size::Word : Size::Byte),
                         target(-2 * (low & 0x7F)));
    }
    }
  }

  std::uint32_t start_;
  bool segmented_;
  const std::function<std::uint16_t(std::uint32_t)>& read_word_;
  int length_ = 0;
  std::uint16_t opcode_; // last: reading it moves length_ on
};

} // namespace

Z8000Disassembly disassemble_z8000(std::uint32_t address, bool segmented,
                                   const std::function<std::uint16_t(std::uint32_t)>& read_word) {
  return Reader(address, segmented, read_word).result();
}

} // namespace vitrine::devices
