// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from Motorola's DSP56000/DSP56001 user's manual, appendix A.

#include "devices/cpu/dsp56001/dsp56001.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace vitrine::devices {

namespace {

constexpr std::array<const char*, 64> kRegisters = {
    "?",  "?",  "?",  "?",  "x0", "x1", "y0", "y1", "a0", "b0", "a2",  "b2", "a1",  "b1",  "a",  "b",
    "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "n0", "n1", "n2",  "n3", "n4",  "n5",  "n6", "n7",
    "m0", "m1", "m2", "m3", "m4", "m5", "m6", "m7", "?",  "?",  "?",   "?",  "?",   "?",   "?",  "?",
    "?",  "?",  "?",  "?",  "?",  "?",  "?",  "?",  "?",  "sr", "omr", "sp", "ssh", "ssl", "la", "lc"};
constexpr std::array<const char*, 16> kConditions = {"cc", "ge", "ne", "pl", "nn", "ec", "lc", "gt",
                                                     "cs", "lt", "eq", "mi", "nr", "es", "ls", "le"};
constexpr std::array<const char*, 4> kInputs = {"x0", "y0", "x1", "y1"};
constexpr std::array<const char*, 3> kModeRegisters = {"mr", "ccr", "omr"};

std::string hex(std::uint32_t value, int digits) {
  std::array<char, 16> text{};
  std::snprintf(text.data(), text.size(), "$%0*x", digits, static_cast<unsigned>(value));
  return text.data();
}

std::string name(std::uint32_t number) { return kRegisters[number & 0x3f]; }

struct Decoder {
  std::uint32_t instruction = 0;
  std::uint32_t following = 0;
  int words = 1;

  std::string address(std::uint32_t mode) {
    const std::string n = std::to_string(mode & 7);
    switch ((mode >> 3) & 7) {
    case 0:
      return "(r" + n + ")-n" + n;
    case 1:
      return "(r" + n + ")+n" + n;
    case 2:
      return "(r" + n + ")-";
    case 3:
      return "(r" + n + ")+";
    case 4:
      return "(r" + n + ")";
    case 5:
      return "(r" + n + "+n" + n + ")";
    case 6:
      words = 2;
      return ((mode & 7) != 0 ? "#" : "") + hex(following, (mode & 7) != 0 ? 6 : 4);
    default:
      return "-(r" + n + ")";
    }
  }

  std::string memory(const char* space, std::uint32_t mode) {
    const std::string text = address(mode);
    return text[0] == '#' ? text : std::string(space) + ":" + text;
  }

  [[nodiscard]] std::string arithmetic() const {
    const std::uint32_t op = instruction & 0xff;
    const std::string target = (op & 8) != 0 ? "b" : "a";
    const std::string other = (op & 8) != 0 ? "a" : "b";
    if ((op & 0x80) != 0) {
      static constexpr std::array<const char*, 4> kNames = {"mpy", "mpyr", "mac", "macr"};
      static constexpr std::array<const char*, 8> kPairs = {"x0,x0", "y0,y0", "x1,x0", "y1,y0",
                                                            "x0,y1", "y0,x0", "x1,y0", "y1,x1"};
      return std::string(kNames[op & 3]) + ((op & 4) != 0 ? " -" : " ") + kPairs[(op >> 4) & 7] + "," + target;
    }
    if ((op & 0x40) != 0) {
      static constexpr std::array<const char*, 8> kNames = {"add", "tfr", "or", "eor", "sub", "cmp", "and", "cmpm"};
      return std::string(kNames[op & 7]) + " " + kInputs[(op >> 4) & 3] + "," + target;
    }
    static constexpr std::array<const char*, 32> kNames = {"move", "tfr", "addr", "tst", "?",   "cmp", "subr", "cmpm",
                                                           "add",  "rnd", "addl", "clr", "sub", "?",   "subl", "not",
                                                           "add",  "adc", "asr",  "lsr", "sub", "sbc", "abs",  "ror",
                                                           "add",  "adc", "asl",  "lsl", "sub", "sbc", "neg",  "rol"};
    const std::uint32_t index = ((op >> 1) & 0x18) | (op & 7);
    const std::string operation = kNames[index];
    if (index == 0) {
      return operation;
    }
    if (index >= 16 && (op & 3) < 2) { // ADD, ADC, SUB and SBC
      return operation + (index >= 24 ? " y," : " x,") + target;
    }
    // TFR, ADDR, CMP, SUBR, CMPM, ADD, ADDL, SUB and SUBL take the other accumulator.
    const bool two =
        index == 1 || index == 2 || (index >= 5 && index <= 8) || index == 10 || index == 12 || index == 14;
    return operation + " " + (two ? other + "," : "") + target;
  }

  std::string transfer(bool load, const std::string& place, const std::string& reg) {
    return load ? place + "," + reg : reg + "," + place;
  }

  std::string parallel() {
    const std::uint32_t i = instruction;
    const std::uint32_t mode = (i >> 8) & 0x3f;
    const bool load = (i & 0x8000) != 0;
    const auto accumulator = [](std::uint32_t b) { return std::string(b != 0 ? "b" : "a"); };
    const auto pick = [&](const char* first, std::uint32_t bits) {
      return bits >= 2 ? accumulator(bits & 1) : std::string(first) + std::to_string(bits);
    };
    switch (i >> 20) {
    case 0x1:
      if ((i & 0x4000) != 0) {
        return accumulator((i >> 19) & 1) + ",x" + std::to_string((i >> 18) & 1) + " " +
               transfer(load, memory("y", mode), pick("y", (i >> 16) & 3));
      } else {
        const std::string first = transfer(load, memory("x", mode), pick("x", (i >> 18) & 3));
        return first + " " + accumulator((i >> 17) & 1) + ",y" + std::to_string((i >> 16) & 1);
      }
    case 0x2:
      if ((i & 0xffff00) == 0x200000) {
        return {};
      }
      if ((i & 0xffe000) == 0x204000) {
        return address(mode & 0x1f);
      }
      if ((i & 0xfc0000) == 0x200000) {
        return name((i >> 13) & 0x1f) + "," + name((i >> 8) & 0x1f);
      }
      [[fallthrough]];
    case 0x3:
      return "#" + hex((i >> 8) & 0xff, 2) + "," + name((i >> 16) & 0x1f);
    case 0x4:
      if ((i & 0xf40000) == 0x400000) {
        static constexpr std::array<const char*, 8> kLong = {"a10", "b10", "x", "y", "a", "b", "ab", "ba"};
        const std::string place = (i & 0x4000) != 0 ? memory("l", mode) : "l:" + hex(mode, 2);
        return transfer(load, place, kLong[((i >> 16) & 3) | ((i >> 17) & 4)]);
      }
      [[fallthrough]];
    case 0x5:
    case 0x6:
    case 0x7: {
      const char* space = (i & 0x080000) != 0 ? "y" : "x";
      const std::string place = (i & 0x4000) != 0 ? memory(space, mode) : std::string(space) + ":" + hex(mode, 2);
      return transfer(load, place, name(((i >> 16) & 7) | ((i >> 17) & 0x18)));
    }
    default: {
      std::uint32_t x_mode = (i >> 8) & 0x1f;
      std::uint32_t y_mode = ((i >> 13) & 3) | ((i >> 17) & 0x18) | ((x_mode & 4) == 0 ? 4U : 0U);
      x_mode |= (x_mode >> 3) == 0 ? 0x20U : 0U;
      y_mode |= (y_mode >> 3) == 0 ? 0x20U : 0U;
      return transfer(load, memory("x", x_mode), pick("x", (i >> 18) & 3)) + " " +
             transfer((i & 0x400000) != 0, memory("y", y_mode), pick("y", (i >> 16) & 3));
    }
    }
  }

  std::string bit_or_jump() {
    const std::uint32_t i = instruction;
    const bool second = (i & 0x010000) != 0;
    const bool set = (i & 0x20) != 0;
    const std::uint32_t mode = (i >> 8) & 0x3f;
    const std::uint32_t place = (i >> 14) & 3;
    if (place == 3 && (i & 0x80) != 0) {
      const std::string target = address(mode);
      if (!set) {
        return (second ? "jsr " : "jmp ") + target;
      }
      return std::string(second ? "js" : "j") + kConditions[i & 0x0f] + " " + target;
    }
    const bool is_jump = place == 3 ? (i & 0x40) == 0 : (i & 0x80) != 0;
    const char* space = (i & 0x40) != 0 ? "y" : "x";
    std::string operand;
    switch (place) {
    case 0:
      operand = std::string(space) + ":" + hex(mode, 2);
      break;
    case 1:
      operand = memory(space, mode);
      break;
    case 2:
      operand = std::string(space) + ":<<" + hex(0xffc0 + mode, 4);
      break;
    default:
      operand = name(mode);
      break;
    }
    const std::string bit = "#" + std::to_string(i & 0x1f) + ",";
    if (is_jump) {
      words = 2;
      return std::string(second ? "js" : "j") + (set ? "set " : "clr ") + bit + operand + "," + hex(following, 4);
    }
    return std::string(second ? (set ? "btst " : "bchg ") : (set ? "bset " : "bclr ")) + bit + operand;
  }

  std::string control() {
    const std::uint32_t i = instruction;
    const std::uint32_t column = (i >> 5) & 7;
    const std::uint32_t mode = (i >> 8) & 0x3f;
    const std::uint32_t reg = i & 0x3f;
    const bool uses_address = (i & 0x4000) != 0;
    const bool load = (i & 0x8000) != 0;
    const char* space = (i & 0x40) != 0 ? "y" : "x";
    const std::string unknown = "dc " + hex(i, 6);
    switch (i >> 16) {
    case 0x00:
      if ((column == 5 || column == 7) && (i & 3) != 3) {
        return std::string(column == 7 ? "ori #" : "andi #") + hex((i >> 8) & 0xff, 2) + "," + kModeRegisters[i & 3];
      }
      switch (i) {
      case 0x00:
        return "nop";
      case 0x04:
        return "rti";
      case 0x05:
        return "illegal";
      case 0x06:
        return "swi";
      case 0x0c:
        return "rts";
      case 0x84:
        return "reset";
      case 0x86:
        return "wait";
      case 0x87:
        return "stop";
      case 0x8c:
        return "enddo";
      default:
        return unknown;
      }
    case 0x01:
      if ((i & 0xffc0) == 0x8040) {
        return std::string("div ") + kInputs[(i >> 4) & 3] + ((i & 8) != 0 ? ",b" : ",a");
      }
      if ((i & 0xc0e0) == 0xc000) {
        return "norm r" + std::to_string(mode & 7) + ((i & 8) != 0 ? ",b" : ",a");
      }
      return unknown;
    case 0x02:
    case 0x03: {
      if (column >= 4) {
        return unknown;
      }
      const std::uint32_t source = (i >> 4) & 7;
      const bool to_b = (i & 8) != 0;
      std::string text = std::string("t") + kConditions[(i >> 12) & 0x0f] + " " +
                         (source >= 4 ? kInputs[source - 4] : (to_b ? "a" : "b")) + (to_b ? ",b" : ",a");
      if ((i & 0x010000) != 0) {
        text += " r" + std::to_string(mode & 7) + ",r" + std::to_string(reg & 7);
      }
      return text;
    }
    case 0x04:
      if (column == 0 && (i & 0xc000) == 0x4000) {
        return "lua " + address(mode & 0x1f) + "," + name(0x10 + (i & 0x0f));
      }
      if (column == 5 && uses_address) {
        return "movec " + (load ? name(mode) + "," + name(reg) : name(reg) + "," + name(mode));
      }
      return unknown;
    case 0x05:
      if (column == 5) {
        return "movec #" + hex((i >> 8) & 0xff, 2) + "," + name(reg);
      }
      if (column == 1 || column == 3) {
        const std::string place = uses_address ? memory(space, mode) : std::string(space) + ":" + hex(mode, 2);
        return "movec " + transfer(load, place, name(reg));
      }
      return unknown;
    case 0x06: {
      const bool is_repeat = (column & 1) != 0;
      if (column > 5 || (column < 4 && load && !uses_address)) {
        return unknown;
      }
      std::string count;
      if (column >= 4) {
        count = "#" + std::to_string(((i >> 8) & 0xff) | ((i & 0x0f) << 8));
      } else if (load) {
        count = name(mode);
      } else {
        count = uses_address ? memory(space, mode) : std::string(space) + ":" + hex(mode, 2);
      }
      if (is_repeat) {
        return "rep " + count;
      }
      words = 2;
      return "do " + count + "," + hex((following + 1) & 0xffff, 4);
    }
    case 0x07:
      if (uses_address ? (column != 4 && column != 5) : column > 1) {
        return unknown;
      }
      return "movem " + transfer(load, uses_address ? memory("p", mode) : "p:" + hex(mode, 2), name(reg));
    case 0x08:
    case 0x09: {
      if (!uses_address) {
        const std::string accumulator = (i & 0x010000) != 0 ? "b" : "a";
        const std::string text = arithmetic() + " " + accumulator + ",";
        return text + memory(load ? "y" : "x", mode) + (load ? " y0," : " x0,") + accumulator;
      }
      const std::string peripheral = ((i & 0x010000) != 0 ? "y:<<" : "x:<<") + hex(0xffc0 + reg, 4);
      if (column <= 1) {
        return "movep " + transfer(!load, peripheral, name(mode));
      }
      const std::string place = column <= 3 ? memory("p", mode) : memory(space, mode);
      return "movep " + transfer(load, place, peripheral);
    }
    case 0x0a:
    case 0x0b:
      return bit_or_jump();
    case 0x0c:
      return "jmp " + hex(i & 0x0fff, 4);
    case 0x0d:
      return "jsr " + hex(i & 0x0fff, 4);
    default:
      return std::string((i & 0x010000) != 0 ? "js" : "j") + kConditions[(i >> 12) & 0x0f] + " " + hex(i & 0x0fff, 4);
    }
  }
};

} // namespace

std::string disassemble_dsp56001(std::uint16_t address, std::uint32_t instruction, std::uint32_t following,
                                 int& words) {
  static_cast<void>(address); // nothing in this instruction set is relative
  Decoder decoder{instruction & 0xffffff, following & 0xffffff, 1};
  std::string text;
  if (decoder.instruction < 0x100000) {
    text = decoder.control();
  } else {
    text = decoder.arithmetic();
    const std::string moves = decoder.parallel();
    if (!moves.empty()) {
      text += " " + moves;
    }
  }
  words = decoder.words;
  return text;
}

} // namespace vitrine::devices
