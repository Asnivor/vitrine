// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ez80/ez80_disassembler.h"

#include <array>
#include <format>

namespace vitrine::devices {

namespace {

constexpr std::array<const char*, 8> kBytes = {"B", "C", "D", "E", "H", "L", "(HL)", "A"};
constexpr std::array<const char*, 8> kAlu = {"ADD A, ", "ADC A, ", "SUB A, ", "SBC A, ",
                                             "AND A, ", "XOR A, ", "OR A, ",  "CP A, "};
constexpr std::array<const char*, 8> kConditions = {"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};
constexpr std::array<const char*, 8> kRotates = {"RLC", "RRC", "RL", "RR", "SLA", "SRA", nullptr, "SRL"};
constexpr std::array<const char*, 8> kAccumulator = {"RLCA", "RRCA", "RLA", "RRA", "DAA", "CPL", "SCF", "CCF"};

class Reader final {
public:
  Reader(std::uint32_t address, bool adl, const std::function<std::uint8_t(std::uint32_t)>& peek)
      : start_(address), adl_(adl), peek_(peek) {}

  Ez80Disassembly run() {
    std::uint8_t op = next();
    std::string suffix;
    if (op == 0x40 || op == 0x49 || op == 0x52 || op == 0x5B) {
      suffix = op == 0x40 ? ".SIS" : op == 0x49 ? ".LIS" : op == 0x52 ? ".SIL" : ".LIL";
      long_immediate_ = op == 0x52 || op == 0x5B;
      op = next();
    } else {
      long_immediate_ = adl_;
    }
    std::string text = decode(op);
    if (text.empty()) {
      text = "TRAP";
    }
    if (!suffix.empty()) {
      const std::size_t space = text.find(' ');
      text.insert(space == std::string::npos ? text.size() : space, suffix);
    }
    return {text, length_};
  }

private:
  std::uint8_t next() {
    const std::uint32_t sum = start_ + static_cast<std::uint32_t>(length_++);
    return peek_(adl_ ? sum & 0xFFFFFF : (start_ & 0xFF0000) | (sum & 0xFFFF));
  }
  std::string byte() { return std::format("{:02X}h", next()); }
  std::string word() {
    std::uint32_t value = next();
    value |= static_cast<std::uint32_t>(next()) << 8;
    if (long_immediate_) {
      value |= static_cast<std::uint32_t>(next()) << 16;
      return std::format("{:06X}h", value);
    }
    return std::format("{:04X}h", value);
  }
  std::string displaced(const std::string& index) {
    const int by = static_cast<std::int8_t>(next());
    return std::format("{}{}{:02X}h", index, by < 0 ? '-' : '+', by < 0 ? -by : by);
  }
  std::string relative() {
    const int by = static_cast<std::int8_t>(next());
    const std::uint32_t sum = start_ + static_cast<std::uint32_t>(length_ + by);
    return adl_ ? std::format("{:06X}h", sum & 0xFFFFFF) : std::format("{:04X}h", sum & 0xFFFF);
  }

  std::string decode(std::uint8_t op) {
    switch (op) {
    case 0xCB:
      return bits(next(), "");
    case 0xDD:
    case 0xFD: {
      const std::string index = op == 0xDD ? "IX" : "IY";
      const std::uint8_t second = next();
      if (second == 0xCB) {
        const std::string operand = "(" + displaced(index) + ")";
        return bits(next(), operand);
      }
      return indexed(second, index);
    }
    case 0xED:
      return extended(next());
    default:
      return plain(op, "HL");
    }
  }

  static std::string bits(std::uint8_t op, const std::string& memory) {
    const int y = op >> 3 & 7, z = op & 7;
    if ((op & 0xF8) == 0x30 || (!memory.empty() && z != 6)) {
      return {};
    }
    const std::string operand = memory.empty() ? kBytes[static_cast<std::size_t>(z)] : memory;
    if (op < 0x40) {
      return std::format("{} {}", kRotates[static_cast<std::size_t>(y)], operand);
    }
    return std::format("{} {}, {}", op < 0x80 ? "BIT" : op < 0xC0 ? "RES" : "SET", y, operand);
  }

  // After DD and FD: only what touches HL, H, L or (HL), and the loads of whole pairs.
  std::string indexed(std::uint8_t op, const std::string& index) {
    const std::string other = index == "IX" ? "IY" : "IX";
    const char* pair = op < 0x10 ? "BC" : op < 0x20 ? "DE" : "HL";
    switch (op) {
    case 0x07:
    case 0x17:
    case 0x27:
      return std::format("LD {}, ({})", pair, displaced(index));
    case 0x0F:
    case 0x1F:
    case 0x2F:
      return std::format("LD ({}), {}", displaced(index), pair);
    case 0x31:
      return std::format("LD {}, ({})", other, displaced(index));
    case 0x37:
      return std::format("LD {}, ({})", index, displaced(index));
    case 0x3E:
      return std::format("LD ({}), {}", displaced(index), other);
    case 0x3F:
      return std::format("LD ({}), {}", displaced(index), index);
    default:
      break;
    }
    const int x = op >> 6, y = op >> 3 & 7, z = op & 7;
    const bool half = y == 4 || y == 5 || z == 4 || z == 5, memory = y == 6 || z == 6;
    const bool exists = x == 0 ? (z == 1 && ((op & 8) != 0 || op == 0x21)) || op == 0x22 || op == 0x2A || op == 0x23 ||
                                     op == 0x2B || (z >= 4 && z <= 6 && y >= 4 && y <= 6)
                        : x == 1 ? op != 0x76 && (half || memory)
                        : x == 2 ? z >= 4 && z <= 6
                                 : op == 0xE1 || op == 0xE3 || op == 0xE5 || op == 0xE9 || op == 0xF9;
    return exists ? plain(op, index) : std::string();
  }

  // An instruction without a prefix, or one after DD or FD with `hl` as IX or IY.
  std::string plain(std::uint8_t op, const std::string& hl) {
    const int x = op >> 6, y = op >> 3 & 7, z = op & 7, p = op >> 4 & 3;
    const bool index = hl != "HL";
    const auto name = [&](int which, bool beside_memory) -> std::string {
      if (which == 6) {
        return index ? "(" + displaced(hl) + ")" : "(HL)";
      }
      const std::string plain_name = kBytes[static_cast<std::size_t>(which)];
      return index && !beside_memory && (which == 4 || which == 5) ? hl + plain_name : plain_name;
    };
    const std::string pair = p == 0 ? "BC" : p == 1 ? "DE" : p == 2 ? hl : "SP";
    const std::string condition = kConditions[static_cast<std::size_t>(y)];
    if (x == 1) {
      if (op == 0x76) {
        return "HALT";
      }
      const bool memory = y == 6 || z == 6;
      const std::string to = name(y, memory);
      return std::format("LD {}, {}", to, name(z, memory));
    }
    if (x == 2) {
      return kAlu[static_cast<std::size_t>(y)] + name(z, false);
    }
    if (x == 0) {
      switch (z) {
      case 0:
        return y == 0   ? "NOP"
               : y == 1 ? "EX AF, AF'"
               : y == 2 ? "DJNZ " + relative()
               : y == 3 ? "JR " + relative()
                        : std::format("JR {}, {}", kConditions[static_cast<std::size_t>(y - 4)], relative());
      case 1:
        return (op & 8) != 0 ? std::format("ADD {}, {}", hl, pair) : std::format("LD {}, {}", pair, word());
      case 2:
        switch (y) {
        case 0:
        case 2:
          return std::format("LD ({}), A", pair);
        case 1:
        case 3:
          return std::format("LD A, ({})", pair);
        case 4:
          return std::format("LD ({}), {}", word(), hl);
        case 5:
          return std::format("LD {}, ({})", hl, word());
        case 6:
          return std::format("LD ({}), A", word());
        default:
          return std::format("LD A, ({})", word());
        }
      case 3:
        return ((op & 8) != 0 ? "DEC " : "INC ") + pair;
      case 4:
        return "INC " + name(y, false);
      case 5:
        return "DEC " + name(y, false);
      case 6: {
        const std::string to = name(y, false);
        return std::format("LD {}, {}", to, byte());
      }
      default:
        return kAccumulator[static_cast<std::size_t>(y)];
      }
    }
    const std::string stacked = p == 3 ? "AF" : pair;
    switch (z) {
    case 0:
      return "RET " + condition;
    case 1:
      return (op & 8) == 0 ? "POP " + stacked
             : p == 0      ? "RET"
             : p == 1      ? "EXX"
             : p == 2      ? "JP (" + hl + ")"
                           : "LD SP, " + hl;
    case 2:
      return std::format("JP {}, {}", condition, word());
    case 3:
      switch (y) {
      case 0:
        return "JP " + word();
      case 2:
        return std::format("OUT ({}), A", byte());
      case 3:
        return std::format("IN A, ({})", byte());
      case 4:
        return "EX (SP), " + hl;
      case 5:
        return "EX DE, HL";
      case 6:
        return "DI";
      default:
        return "EI";
      }
    case 4:
      return std::format("CALL {}, {}", condition, word());
    case 5:
      return (op & 8) == 0 ? "PUSH " + stacked : "CALL " + word();
    case 6:
      return kAlu[static_cast<std::size_t>(y)] + byte();
    default:
      return std::format("RST {:02X}h", y * 8);
    }
  }

  std::string extended(std::uint8_t op) {
    const int y = op >> 3 & 7, z = op & 7, p = op >> 4 & 3;
    const std::string pair = p == 0 ? "BC" : p == 1 ? "DE" : p == 2 ? "HL" : "SP";
    const std::string reg = kBytes[static_cast<std::size_t>(y)];
    if (op < 0x40) {
      switch (z) {
      case 0:
        return y == 6 ? "" : std::format("IN0 {}, ({})", reg, byte());
      case 1:
        return y == 6 ? "LD IY, (HL)" : std::format("OUT0 ({}), {}", byte(), reg);
      case 2:
      case 3: {
        if ((op & 8) != 0) {
          return {};
        }
        const std::string from = z == 2 ? "IX" : "IY";
        return std::format("LEA {}, {}", p == 3 ? from : pair, displaced(from));
      }
      case 4:
        return "TST A, " + reg;
      case 6:
        return op == 0x3E ? "LD (HL), IY" : "";
      case 7: {
        const std::string which = p == 3 ? "IX" : pair;
        return (op & 8) != 0 ? std::format("LD (HL), {}", which) : std::format("LD {}, (HL)", which);
      }
      default:
        return {};
      }
    }
    if (op >= 0x80) {
      return block(op);
    }
    switch (z) {
    case 0:
      return y == 6 ? "" : std::format("IN {}, (BC)", reg);
    case 1:
      return y == 6 ? "" : std::format("OUT (BC), {}", reg);
    case 2:
      return ((op & 8) != 0 ? "ADC HL, " : "SBC HL, ") + pair;
    case 3:
      return (op & 8) != 0 ? std::format("LD {}, ({})", pair, word()) : std::format("LD ({}), {}", word(), pair);
    default:
      break;
    }
    switch (op) {
    case 0x44:
      return "NEG";
    case 0x4C:
    case 0x5C:
    case 0x6C:
    case 0x7C:
      return "MLT " + pair;
    case 0x54:
      return "LEA IX, " + displaced("IY");
    case 0x55:
      return "LEA IY, " + displaced("IX");
    case 0x64:
      return "TST A, " + byte();
    case 0x74:
      return "TSTIO " + byte();
    case 0x45:
      return "RETN";
    case 0x4D:
      return "RETI";
    case 0x65:
      return "PEA " + displaced("IX");
    case 0x66:
      return "PEA " + displaced("IY");
    case 0x6D:
      return "LD MB, A";
    case 0x6E:
      return "LD A, MB";
    case 0x7D:
      return "STMIX";
    case 0x7E:
      return "RSMIX";
    case 0x46:
      return "IM 0";
    case 0x56:
      return "IM 1";
    case 0x5E:
      return "IM 2";
    case 0x76:
      return "SLP";
    case 0x47:
      return "LD I, A";
    case 0x4F:
      return "LD R, A";
    case 0x57:
      return "LD A, I";
    case 0x5F:
      return "LD A, R";
    case 0x67:
      return "RRD";
    case 0x6F:
      return "RLD";
    default:
      return {};
    }
  }

  static std::string block(std::uint8_t op) {
    switch (op) {
    case 0xC2:
      return "INIRX";
    case 0xCA:
      return "INDRX";
    case 0xC3:
      return "OTIRX";
    case 0xCB:
      return "OTDRX";
    default:
      break;
    }
    if (op >= 0xC0) {
      return {};
    }
    const char way = (op & 8) != 0 ? 'D' : 'I';
    const bool repeat = (op & 0x10) != 0;
    const int z = op & 7;
    if (op < 0xA0) {
      if (z == 2 || z == 3) {
        return std::format("{}{}M{}", z == 2 ? "IN" : "OT", way, repeat ? "R" : "");
      }
      return z == 4 ? std::format("IN{}2{}", way, repeat ? "R" : "") : std::string();
    }
    const char* tail = repeat ? "R" : "";
    switch (z) {
    case 0:
      return std::format("LD{}{}", way, tail);
    case 1:
      return std::format("CP{}{}", way, tail);
    case 2:
      return std::format("IN{}{}", way, tail);
    case 3:
      return std::format("{}{}{}", repeat ? "OT" : "OUT", way, tail);
    case 4:
      return std::format("{}{}2{}", repeat ? "OT" : "OUT", way, tail);
    default:
      return {};
    }
  }

  std::uint32_t start_;
  bool adl_;
  const std::function<std::uint8_t(std::uint32_t)>& peek_;
  bool long_immediate_ = false;
  int length_ = 0;
};

} // namespace

Ez80Disassembly disassemble_ez80(std::uint32_t address, bool adl,
                                 const std::function<std::uint8_t(std::uint32_t)>& peek) {
  return Reader(address, adl, peek).run();
}

} // namespace vitrine::devices
