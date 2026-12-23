// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/k1801vm1/pdp11_disassembler.h"

#include <array>
#include <string_view>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr int kProgramCounter = 7;
constexpr std::array<std::string_view, 8> kRegisters = {"R0", "R1", "R2", "R3", "R4", "R5", "SP", "PC"};
constexpr std::array<std::string_view, 16> kBranches = {"",    "BR",  "BNE", "BEQ",  "BGE", "BLT", "BGT", "BLE",
                                                        "BPL", "BMI", "BHI", "BLOS", "BVC", "BVS", "BCC", "BCS"};
constexpr std::array<std::string_view, 7> kTwoOperands = {"", "MOV", "CMP", "BIT", "BIC", "BIS", "ADD"};
constexpr std::array<std::string_view, 12> kOneOperand = {"CLR", "COM", "INC", "DEC", "NEG", "ADC",
                                                          "SBC", "TST", "ROR", "ROL", "ASR", "ASL"};
constexpr std::array<std::string_view, 4> kExtended = {"MUL", "DIV", "ASH", "ASHC"};
constexpr std::array<std::string_view, 4> kFloating = {"FADD", "FSUB", "FMUL", "FDIV"};
constexpr std::array<std::string_view, 7> kPlain = {"HALT", "WAIT", "RTI", "BPT", "IOT", "RESET", "RTT"};

std::string octal(unsigned value) {
  std::string text;
  do {
    text.insert(text.begin(), static_cast<char>('0' + (value & 7)));
    value >>= 3;
  } while (value != 0);
  return text;
}

class Decoder {
public:
  Decoder(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read, Pdp11Codes codes)
      : start_(address), next_(address), read_(read), codes_(codes) {}

  Pdp11Disassembly run() {
    const std::uint16_t code = next_word();
    std::string text = decode(code);
    if (text.empty()) {
      next_ = static_cast<std::uint16_t>(start_ + 2);
      text = ".WORD " + octal(code);
    }
    return {std::move(text), static_cast<int>(static_cast<std::uint16_t>(next_ - start_))};
  }

private:
  std::uint16_t next_word() {
    const std::uint8_t low = read_(next_);
    const std::uint8_t high = read_(static_cast<std::uint16_t>(next_ + 1));
    next_ = static_cast<std::uint16_t>(next_ + 2);
    return static_cast<std::uint16_t>(low | (high << 8));
  }

  std::string operand(int field) {
    const int mode = (field >> 3) & 7;
    const int number = field & 7;
    const std::string name(kRegisters[static_cast<std::size_t>(number)]);
    if (number == kProgramCounter) {
      switch (mode) {
      case 2:
        return "#" + octal(next_word());
      case 3:
        return "@#" + octal(next_word());
      case 6:
      case 7: {
        const std::uint16_t offset = next_word();
        return (mode == 7 ? "@" : "") + octal(static_cast<std::uint16_t>(next_ + offset));
      }
      default:
        break;
      }
    }
    switch (mode) {
    case 0:
      return name;
    case 1:
      return "(" + name + ")";
    case 2:
      return "(" + name + ")+";
    case 3:
      return "@(" + name + ")+";
    case 4:
      return "-(" + name + ")";
    case 5:
      return "@-(" + name + ")";
    case 6:
      return octal(next_word()) + "(" + name + ")";
    default:
      return "@" + octal(next_word()) + "(" + name + ")";
    }
  }

  std::string with_operand(std::string_view name, bool byte, int field) {
    return std::string(name) + (byte ? "B " : " ") + operand(field);
  }

  static std::string flags(int code) {
    if (code == 0240 || code == 0260) {
      return "NOP";
    }
    const bool set = (code & 020) != 0;
    if ((code & 017) == 017) {
      return set ? "SCC" : "CCC";
    }
    constexpr std::string_view kLetters = "CVZN";
    std::string text;
    for (int bit = 3; bit >= 0; --bit) {
      if ((code & (1 << bit)) != 0) {
        if (!text.empty()) {
          text += '!';
        }
        text += set ? "SE" : "CL";
        text += kLetters[static_cast<std::size_t>(bit)];
      }
    }
    return text;
  }

  // What the 1801VM2 adds to the codes 000020 to 000037.
  static std::string console(int code) {
    switch (code) {
    case 020:
      return "RSEL";
    case 021:
      return "MFUS";
    case 030:
      return {}; // it has no name
    case 031:
      return "MTUS";
    default:
      break;
    }
    if (code < 030) {
      return code < 024 ? "RCPC" : "RCPS";
    }
    return code < 034 ? "WCPC" : "WCPS";
  }

  std::string decode(std::uint16_t code) {
    const bool byte = (code & 0x8000) != 0;
    const int operation = (code >> 12) & 7;
    const int source = (code >> 6) & 077;
    const int destination = code & 077;
    const std::string source_register(kRegisters[static_cast<std::size_t>(source & 7)]);
    if (operation >= 1 && operation <= 6) {
      std::string text;
      if (operation == 6) {
        text = byte ? "SUB " : "ADD ";
      } else {
        text = std::string(kTwoOperands[static_cast<std::size_t>(operation)]) + (byte ? "B " : " ");
      }
      text += operand(source);
      text += ',';
      text += operand(destination);
      return text;
    }
    if (operation == 7) {
      if (byte) {
        return {};
      }
      if ((source >> 3) == 4) {
        return "XOR " + source_register + "," + operand(destination);
      }
      if ((source >> 3) == 7) {
        return "SOB " + source_register + "," + octal(static_cast<std::uint16_t>(next_ - 2 * destination));
      }
      if (codes_ == Pdp11Codes::Vm2) {
        if ((source >> 3) < 4) {
          return std::string(kExtended[static_cast<std::size_t>(source >> 3)]) + " " + operand(destination) + "," +
                 source_register;
        }
        if (source == 050 && destination < 040) {
          return std::string(kFloating[static_cast<std::size_t>(destination >> 3)]) + " " +
                 std::string(kRegisters[static_cast<std::size_t>(destination & 7)]);
        }
      }
      return {};
    }
    const int group = (code >> 6) & 0777;
    if (group >= 0050 && group <= 0063) {
      return with_operand(kOneOperand[static_cast<std::size_t>(group - 0050)], byte, destination);
    }
    if (group == 0064) {
      return byte ? with_operand("MTPS", false, destination) : "MARK " + octal(static_cast<unsigned>(destination));
    }
    if (group == 0067) {
      return with_operand(byte ? "MFPS" : "SXT", false, destination);
    }
    if (group >= 0040 && group <= 0047) {
      if (byte) {
        return (group < 0044 ? "EMT " : "TRAP ") + octal(code & 0xFFu);
      }
      return "JSR " + source_register + "," + operand(destination);
    }
    if (group < 0040 && (byte || group >= 0004)) {
      const int condition = ((code >> 8) & 7) | (byte ? 8 : 0);
      const int offset = (code & 0x80) != 0 ? (code & 0xFF) - 0x100 : code & 0xFF;
      return std::string(kBranches[static_cast<std::size_t>(condition)]) + " " +
             octal(static_cast<std::uint16_t>(next_ + 2 * offset));
    }
    if (byte || group > 0004) {
      return {};
    }
    switch (group) {
    case 0001:
      return with_operand("JMP", false, destination);
    case 0002:
      if (destination < 010) {
        return "RTS " + std::string(kRegisters[static_cast<std::size_t>(destination)]);
      }
      return destination >= 040 ? flags(code) : std::string{};
    case 0003:
      return with_operand("SWAB", false, destination);
    default:
      break;
    }
    if (code < kPlain.size()) {
      return std::string(kPlain[code]);
    }
    if (code >= 010 && code < 020) {
      return code < 014 ? "START" : "STEP";
    }
    if (codes_ == Pdp11Codes::Vm2 && code >= 020 && code < 040) {
      return console(code);
    }
    return {};
  }

  std::uint16_t start_;
  std::uint16_t next_;
  const std::function<std::uint8_t(std::uint16_t)>& read_;
  Pdp11Codes codes_;
};

} // namespace

Pdp11Disassembly disassemble_pdp11(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read,
                                   Pdp11Codes codes) {
  return Decoder(address, read, codes).run();
}

} // namespace vitrine::devices
