// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/tlcs900h/disassembler.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/cpu/tlcs900h/tlcs900h_disassembler.h"

namespace vitrine::devices {
namespace {

constexpr std::array<const char*, 8> kSums = {"add", "adc", "sub", "sbc", "and", "xor", "or", "cp"};
constexpr std::array<const char*, 8> kShifts = {"rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl"};
constexpr std::array<const char*, 5> kCarries = {"andcf", "orcf", "xorcf", "ldcf", "stcf"};
constexpr std::array<const char*, 5> kBits = {"res", "set", "chg", "bit", "tset"};
constexpr std::array<const char*, 4> kProducts = {"mul", "muls", "div", "divs"};
constexpr std::array<const char*, 8> kBlocks = {"ldi", "ldir", "ldd", "lddr", "cpi", "cpir", "cpd", "cpdr"};
constexpr std::array<const char*, 16> kConditions = {"f", "lt", "le", "ule", "ov",  "mi", "z",  "c",
                                                     "",  "ge", "gt", "ugt", "nov", "pl", "nz", "nc"};

std::string hex(std::uint32_t value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string text;
  for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    text += kDigits[value >> shift & 15];
  }
  return text + "h";
}

// A register by its whole code: "a", "wa" and "xwa", "qa" for the upper half, "ra0" for those of a bank by number and
// "a'" for those of the one before.
std::string name_of(int size, unsigned code) {
  static constexpr std::array<const char*, 4> kPairs = {"wa", "bc", "de", "hl"};
  static constexpr std::array<const char*, 4> kPointers = {"ix", "iy", "iz", "sp"};
  constexpr unsigned kNumbered = 0x40, kBefore = 0xD0, kNow = 0xE0, kPointer = 0xF0;
  if (code >= kNumbered && code < kBefore) {
    return "r" + hex(code, 2);
  }
  const std::size_t pair = code >> 2 & 3;
  const bool upper = (code & 2) != 0 && size < 4;
  std::string name = code >= kPointer ? kPointers[pair] : kPairs[pair];
  if (size == 1) {
    const bool high = (code & 1) != 0;
    name = code >= kPointer ? name + (high ? "h" : "l") : std::string(1, name[high ? 0 : 1]);
  }
  name = (size == 4 ? "x" : (upper ? "q" : "")) + name;
  if (code < kNumbered) {
    return (size == 4 || upper ? name : "r" + name) + std::to_string(code >> 4);
  }
  return code < kNow ? name + "'" : name;
}

std::string control_name(unsigned code) {
  static constexpr std::array<const char*, 3> kNames = {"dmas", "dmad", "dmac"};
  constexpr unsigned kNesting = 0x3C;
  if (code == kNesting) {
    return "intnest";
  }
  if (code >> 4 >= kNames.size()) {
    return "cr" + hex(code, 2);
  }
  const std::string number = std::to_string(code >> 2 & 3);
  const std::string mark = (code & 1) == 0 ? "" : "+1";
  if (code >> 4 == 2 && (code & 2) != 0) {
    return "dmam" + number + mark;
  }
  return kNames[code >> 4] + number + ((code & 2) == 0 ? mark : "+" + std::to_string(code & 3));
}

class Reader {
public:
  Reader(std::uint32_t address, const std::array<std::uint8_t, kTlcs900Longest>& code)
      : address_(address), code_(code) {}

  Tlcs900Disassembly read() {
    std::string text = first();
    if (text.empty()) {
      text = "db " + hex(code_[0], 2);
      at_ = 1;
    }
    return {text, at_};
  }

private:
  std::uint32_t next(int size) {
    std::uint32_t value = 0;
    for (int index = 0; index < size; ++index) {
      const auto place = static_cast<std::size_t>(at_);
      value |= static_cast<std::uint32_t>(place < code_.size() ? code_[place] : 0) << (index * 8);
      ++at_;
    }
    return value;
  }
  std::int32_t next_near() { return static_cast<std::int8_t>(next(1)); }
  std::int32_t next_far() { return static_cast<std::int16_t>(next(2)); }
  std::string value(int size) { return hex(next(size), size * 2); }
  std::string to(std::int32_t distance) const {
    return hex((address_ + static_cast<std::uint32_t>(at_ + distance)) & 0xFFFFFF, 6);
  }
  std::string near_target() {
    const std::int32_t distance = next_near();
    return to(distance);
  }
  std::string far_target() {
    const std::int32_t distance = next_far();
    return to(distance);
  }
  static std::string with_offset(const std::string& name, std::int32_t offset) {
    return "(" + name +
           (offset < 0 ? "-" + hex(static_cast<std::uint32_t>(-offset), offset < -0xFF ? 4 : 2)
                       : "+" + hex(static_cast<std::uint32_t>(offset), offset > 0xFF ? 4 : 2)) +
           ")";
  }
  // W, A, B... for the bytes, and WA, BC... to SP for the others.
  static std::string short_name(int size, unsigned number) {
    constexpr std::array<std::uint8_t, 8> kBytes = {0xE1, 0xE0, 0xE5, 0xE4, 0xE9, 0xE8, 0xED, 0xEC};
    return name_of(size, size == 1 ? kBytes[number & 7] : 0xE0 + (number & 7) * 4);
  }
  static std::string conditional(const char* name, unsigned code, const std::string& where) {
    const std::string condition = kConditions[code & 15];
    std::string text = name;
    text += condition.empty() ? "" : " " + condition;
    if (!where.empty()) {
      text += (condition.empty() ? " " : ", ") + where;
    }
    return text;
  }
  static std::string joined(const std::string& name, const std::string& left, const std::string& right) {
    return name + " " + left + ", " + right;
  }
  static std::string one_to_eight(unsigned code) { return std::to_string((code & 7) == 0 ? 8 : code & 7); }

  std::string first() {
    const unsigned code = next(1);
    const unsigned low = code & 7;
    if (code >= 0xF8) {
      return "swi " + std::to_string(low);
    }
    if (code >= 0x80) {
      return prefixed(code);
    }
    switch (code >> 3) {
    case 0x20 >> 3:
      return joined("ld", short_name(1, low), value(1));
    case 0x28 >> 3:
      return "push " + short_name(2, low);
    case 0x30 >> 3:
      return joined("ld", short_name(2, low), value(2));
    case 0x38 >> 3:
      return "push " + short_name(4, low);
    case 0x40 >> 3:
      return joined("ld", short_name(4, low), value(4));
    case 0x48 >> 3:
      return "pop " + short_name(2, low);
    case 0x58 >> 3:
      return "pop " + short_name(4, low);
    case 0x60 >> 3:
    case 0x68 >> 3:
      return conditional("jr", code, near_target());
    case 0x70 >> 3:
    case 0x78 >> 3:
      return conditional("jrl", code, far_target());
    default:
      return code < 0x20 ? plain(code) : "";
    }
  }
  std::string plain(unsigned code) {
    static constexpr std::array<const char*, 32> kPlain = {
        "nop",      nullptr, "push sr", "pop sr", nullptr, "halt",  nullptr, "reti",  nullptr, nullptr,  nullptr,
        nullptr,    "incf",  "decf",    "ret",    nullptr, "rcf",   "scf",   "ccf",   "zcf",   "push a", "pop a",
        "ex f, f'", nullptr, "push f",  "pop f",  nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    if (kPlain[code] != nullptr) {
      return kPlain[code];
    }
    switch (code) {
    case 0x06: {
      const unsigned level = next(1) & 7;
      return level == 7 ? "di" : "ei " + std::to_string(level);
    }
    case 0x08:
    case 0x0A: {
      const std::string place = "(" + value(1) + ")";
      return joined(code == 0x08 ? "ld" : "ldw", place, value(code == 0x08 ? 1 : 2));
    }
    case 0x09:
      return "push " + value(1);
    case 0x0B:
      return "pushw " + value(2);
    case 0x0F:
      return "retd " + std::to_string(next_far());
    case 0x17:
      return "ldf " + std::to_string(next(1) & 3);
    case 0x1A:
    case 0x1B:
      return "jp " + value(code == 0x1A ? 2 : 3);
    case 0x1C:
    case 0x1D:
      return "call " + value(code == 0x1C ? 2 : 3);
    case 0x1E:
      return "calr " + far_target();
    default:
      return "";
    }
  }

  std::string prefixed(unsigned code) {
    constexpr std::array<int, 4> kSizes = {1, 2, 4, 0};
    const int size = kSizes[code >> 4 & 3];
    const unsigned low = code & 7;
    if (code >= 0xC0 && (code & 8) != 0) {
      return with_register(size, short_name(size, low), short_wide(size, low));
    }
    if (low == 7 && code >= 0xC0) {
      if (size == 0) {
        next(1);
        const std::string place = "(" + value(1) + ")";
        next(1);
        const std::string number = value(1);
        next(1);
        return joined("ldx", place, number);
      }
      const unsigned number = next(1);
      return with_register(size, name_of(size, number), name_of(size * 2, number));
    }
    std::string place;
    if (code < 0xC0) {
      const std::string base = short_name(4, low);
      place = (code & 8) != 0 ? with_offset(base, next_near()) : "(" + base + ")";
    } else {
      place = place_of(code, low);
    }
    if (place.empty() || place[0] != '(') {
      return place;
    }
    return size == 0 ? with_target(place) : with_source(size, place, low);
  }
  static std::string short_wide(int size, unsigned low) {
    return size == 1 ? short_name(2, low >> 1) : short_name(4, low);
  }
  // LDAR comes back whole, as it is no operand.
  std::string place_of(unsigned code, unsigned mode) {
    switch (mode) {
    case 0:
    case 1:
    case 2:
      return "(" + value(static_cast<int>(mode) + 1) + ")";
    case 3: {
      const unsigned how = next(1);
      if ((how & 3) == 0) {
        return "(" + name_of(4, how) + ")";
      }
      if ((how & 3) == 1) {
        return with_offset(name_of(4, how & 0xFC), next_far());
      }
      if (how == 0x03 || how == 0x07) {
        const std::string base = name_of(4, next(1));
        return "(" + base + "+" + name_of(how == 0x03 ? 1 : 2, next(1)) + ")";
      }
      if (how == 0x13 && code == 0xF3) {
        const std::string where = far_target();
        const unsigned what = next(1);
        return joined("ldar", short_name((what & 0x10) == 0 ? 2 : 4, what), where);
      }
      return "";
    }
    case 4:
    case 5: {
      const unsigned how = next(1);
      const std::string base = name_of(4, how & 0xFC);
      const std::string by = (how & 3) == 0 ? "" : ":" + std::to_string(1U << (how & 3));
      return mode == 4 ? "(-" + base + by + ")" : "(" + base + "+" + by + ")";
    }
    default:
      return "";
    }
  }

  std::string with_register(int size, const std::string& target, const std::string& wide) {
    const unsigned what = next(1);
    const std::string other = size == 0 ? "" : short_name(size, what);
    if (what >= 0x80) {
      return with_register_later(size, target, other, what);
    }
    switch (what >> 3) {
    case 0x40 >> 3:
    case 0x48 >> 3:
    case 0x50 >> 3:
    case 0x58 >> 3:
      return size == 4 ? "" : joined(kProducts[what >> 3 & 3], short_wide(size, what & 7), target);
    case 0x60 >> 3:
      return joined("inc", one_to_eight(what), target);
    case 0x68 >> 3:
      return joined("dec", one_to_eight(what), target);
    case 0x70 >> 3:
    case 0x78 >> 3:
      return size == 4 ? "" : joined("scc", (what & 15) == 8 ? "t" : kConditions[what & 15], target);
    case 0x08 >> 3:
      if (what < 0x0C) {
        return size == 4 ? "" : joined(kProducts[what & 3], wide, value(size));
      }
      break;
    case 0x20 >> 3:
    case 0x28 >> 3:
      if ((what & 7) < kCarries.size() && size < 4) {
        return joined(kCarries[what & 7], (what & 8) != 0 ? "a" : std::to_string(next(1) & 15), target);
      }
      break;
    case 0x30 >> 3:
      if ((what & 7) < kBits.size() && size < 4) {
        return joined(kBits[what & 7], std::to_string(next(1) & 15), target);
      }
      break;
    default:
      break;
    }
    switch (what) {
    case 0x03:
      return joined("ld", target, value(size));
    case 0x04:
      return "push " + target;
    case 0x05:
      return "pop " + target;
    case 0x2E:
      return joined("ldc", control_name(next(1)), target);
    case 0x2F:
      return joined("ldc", target, control_name(next(1)));
    case 0x0C:
      return size == 4 ? joined("link", target, std::to_string(next_far())) : "";
    case 0x0D:
      return size == 4 ? "unlk " + target : "";
    case 0x06:
      return size < 4 ? "cpl " + target : "";
    case 0x07:
      return size < 4 ? "neg " + target : "";
    case 0x1C:
      return size < 4 ? joined("djnz", target, near_target()) : "";
    case 0x10:
      return size == 1 ? "daa " + target : "";
    case 0x12:
      return size > 1 ? "extz " + target : "";
    case 0x13:
      return size > 1 ? "exts " + target : "";
    case 0x14:
      return size > 1 ? "paa " + target : "";
    default:
      return size == 2 ? with_word(target, wide, what) : "";
    }
  }
  std::string with_word(const std::string& target, const std::string& wide, unsigned what) {
    switch (what) {
    case 0x0E:
      return "bs1f a, " + target;
    case 0x0F:
      return "bs1b a, " + target;
    case 0x16:
      return "mirr " + target;
    case 0x19:
      return "mula " + wide;
    case 0x38:
    case 0x39:
    case 0x3A:
    case 0x3C:
    case 0x3D:
    case 0x3E: {
      const unsigned by = 1U << (what & 3);
      return joined((what < 0x3C ? "minc" : "mdec") + std::to_string(by), std::to_string(next(2) + by), target);
    }
    default:
      return "";
    }
  }
  std::string with_register_later(int size, const std::string& target, const std::string& other, unsigned what) {
    if (what >= 0xE8 && (what & 0x18) != 0x10) {
      const std::string by = what >= 0xF8 ? "a" : std::to_string(((next(1) - 1) & 15) + 1);
      return joined(kShifts[what & 7], by, target);
    }
    if (what >= 0xC8 && what < 0xD0) {
      return joined(kSums[what & 7], target, value(size));
    }
    if ((what & 8) == 0) {
      return joined(kSums[what >> 4 & 7], other, target);
    }
    const std::string number = std::to_string(what & 7);
    switch (what >> 4) {
    case 0x8:
      return joined("ld", other, target);
    case 0x9:
      return joined("ld", target, other);
    case 0xA:
      return joined("ld", target, number);
    case 0xB:
      return size < 4 ? joined("ex", other, target) : "";
    default:
      return size < 4 ? joined("cp", target, number) : "";
    }
  }

  std::string with_source(int size, const std::string& place, unsigned base) {
    const unsigned what = next(1);
    const std::string other = short_name(size, what);
    const std::string mark = size == 2 ? "w" : (size == 4 ? "l" : ""); // where no register shows the size
    if (what >= 0x80) {
      const char* name = kSums[what >> 4 & 7];
      return (what & 8) != 0 ? joined(name, place, other) : joined(name, other, place);
    }
    if (what >> 3 == 0x20 >> 3) {
      return joined("ld", other, place);
    }
    if (size == 4) {
      return "";
    }
    switch (what >> 3) {
    case 0x10 >> 3: {
      const std::string name = kBlocks[what & 7] + mark;
      return (what & 4) == 0 ? name + ((base & 7) == 5 ? " (xix), (xiy)" : " (xde), (xhl)")
                             : name + (size == 1 ? " a, (" : " wa, (") + short_name(4, base) + ")";
    }
    case 0x30 >> 3:
      return joined("ex", place, other);
    case 0x38 >> 3:
      return joined(kSums[what & 7] + mark, place, value(size));
    case 0x40 >> 3:
    case 0x48 >> 3:
    case 0x50 >> 3:
    case 0x58 >> 3:
      return joined(kProducts[what >> 3 & 3], short_wide(size, what & 7), place);
    case 0x60 >> 3:
      return joined("inc" + mark, one_to_eight(what), place);
    case 0x68 >> 3:
      return joined("dec" + mark, one_to_eight(what), place);
    case 0x78 >> 3:
      return kShifts[what & 7] + mark + " " + place;
    default:
      break;
    }
    if (what == 0x04) {
      return "push" + mark + " " + place;
    }
    if (what == 0x19) {
      return joined("ld" + mark, "(" + value(2) + ")", place);
    }
    if (size == 1 && (what == 0x06 || what == 0x07)) {
      return joined(what == 0x06 ? "rld" : "rrd", "a", place);
    }
    return "";
  }

  std::string with_target(const std::string& place) {
    const unsigned what = next(1);
    const std::string number = std::to_string(what & 7);
    if (what >= 0xF0) {
      return conditional("ret", what, "");
    }
    if (what >= 0xD0) {
      return conditional(what < 0xE0 ? "jp" : "call", what, place.substr(1, place.size() - 2));
    }
    if (what >= 0xB0) {
      return joined(kBits[(what - 0xB0) >> 3], number, place);
    }
    if (what >= 0x80) {
      return joined(what >= 0xA8 ? "tset" : kCarries[what >> 3 & 7], number, place);
    }
    switch (what >> 3) {
    case 0x20 >> 3:
      return joined("lda", short_name(2, what), place.substr(1, place.size() - 2));
    case 0x30 >> 3:
      return joined("lda", short_name(4, what), place.substr(1, place.size() - 2));
    case 0x40 >> 3:
      return joined("ld", place, short_name(1, what));
    case 0x50 >> 3:
      return joined("ld", place, short_name(2, what));
    case 0x60 >> 3:
      return joined("ld", place, short_name(4, what));
    default:
      break;
    }
    switch (what) {
    case 0x00:
      return joined("ld", place, value(1));
    case 0x02:
      return joined("ldw", place, value(2));
    case 0x04:
      return "pop " + place;
    case 0x06:
      return "popw " + place;
    case 0x14:
      return joined("ld", place, "(" + value(2) + ")");
    case 0x16:
      return joined("ldw", place, "(" + value(2) + ")");
    default:
      return what >= 0x28 && what < 0x28 + kCarries.size() ? joined(kCarries[what & 7], "a", place) : "";
    }
  }

  std::uint32_t address_;
  const std::array<std::uint8_t, kTlcs900Longest>& code_;
  int at_ = 0;
};

} // namespace

Tlcs900Disassembly tlcs900_disassemble(std::uint32_t address, const std::array<std::uint8_t, kTlcs900Longest>& code) {
  return Reader(address, code).read();
}

} // namespace vitrine::devices
