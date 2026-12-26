// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/capricorn/capricorn_disassembler.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The debugger's services over a machine's Capricorn (devices::Capricorn). The registers are the two pointers, E, the
// flags, the words the processor itself uses (PC in R4/R5, SP in R6/R7, the index scratch in R2/R3), the register
// pairs below R40 as words and the eight-byte registers above as R40 to R70, shown as numbers with the low byte
// first in memory. A multi-byte literal at the program counter is disassembled as long as DRP makes it.
template <class Cpu>
class CapricornDebug final : public CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;

  CapricornDebug(Cpu& cpu, Peek peek) : cpu_(cpu), peek_(std::move(peek)) {}

  // Before each instruction; `interrupt` for the first of an interrupt's routine.
  void instruction_start(std::uint16_t pc, bool interrupt) { instruction(pc, interrupt); }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> out{{"PC", cpu_.pc(), 16}, {"SP", cpu_.sp(), 16}, {"ARP", cpu_.ARP, 8},
                                        {"DRP", cpu_.DRP, 8},  {"E", cpu_.E, 8},      {"FLAGS", cpu_.flags, 8}};
    for (unsigned index = 0; index < kWords; index += 2) {
      out.push_back({name_of(index), word(index), 16});
    }
    for (unsigned index = kWords; index < cpu_.R.size(); index += 8) {
      std::uint64_t value = 0;
      for (unsigned byte = 0; byte < 8; ++byte) {
        value |= static_cast<std::uint64_t>(cpu_.R[index + byte]) << (8 * byte);
      }
      out.push_back({name_of(index), value, 64});
    }
    return out;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>(value));
    } else if (name == "SP") {
      set_bytes(Cpu::kSp, 2, value);
    } else if (name == "ARP") {
      cpu_.ARP = static_cast<std::uint8_t>(value & 0x3F);
    } else if (name == "DRP") {
      cpu_.DRP = static_cast<std::uint8_t>(value & 0x3F);
    } else if (name == "E") {
      cpu_.E = static_cast<std::uint8_t>(value & 0x0F);
    } else if (name == "FLAGS") {
      cpu_.flags = static_cast<std::uint16_t>(value & 0xFF);
    } else {
      for (unsigned index = 0; index < cpu_.R.size(); index += index < kWords ? 2 : 8) {
        if (name == name_of(index)) {
          set_bytes(index, index < kWords ? 2 : 8, value);
          return true;
        }
      }
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cpu_.cycles()); }

  [[nodiscard]] std::string cpu_name() const override { return "Capricorn"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    const auto at = static_cast<std::uint16_t>(address);
    auto instruction = devices::disassemble_capricorn(at, peek_, at == cpu_.pc() ? cpu_.DRP : -1);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "Capricorn PC, instruction; ARP DRP (octal) E FLAGS, the registers DRP and ARP point at, SP CY";
  }

private:
  static constexpr unsigned kWords = 040; // below R40 the registers pair

  [[nodiscard]] static std::string name_of(unsigned index) {
    std::string name = "R";
    name += static_cast<char>('0' + (index >> 3));
    name += static_cast<char>('0' + (index & 7));
    return name;
  }
  [[nodiscard]] std::uint16_t word(unsigned index) const {
    return static_cast<std::uint16_t>(cpu_.R[index] | cpu_.R[index + 1] << 8);
  }
  void set_bytes(unsigned index, unsigned count, std::uint64_t value) {
    for (unsigned byte = 0; byte < count; ++byte) {
      cpu_.R[index + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
    }
  }

  [[nodiscard]] std::uint32_t stack_pointer() const override { return cpu_.sp(); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    const auto at = static_cast<std::uint16_t>(pc);
    return hex(pc, 4) + "  " + devices::disassemble_capricorn(at, peek_, cpu_.DRP).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    return "ARP=" + name_of(cpu_.ARP).substr(1) + " DRP=" + name_of(cpu_.DRP).substr(1) + " E=" + hex(cpu_.E, 1) +
           " F=" + hex(cpu_.flags, 2) + " DR=" + hex(cpu_.R[cpu_.DRP], 2) + " AR=" + hex(word(cpu_.ARP & 0x3Eu), 4) +
           " SP=" + hex(cpu_.sp(), 4);
  }

  Cpu& cpu_;
  Peek peek_;
};

} // namespace vitrine::cores
