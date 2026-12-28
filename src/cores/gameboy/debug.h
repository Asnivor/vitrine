// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/sm83_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::gameboy {

// The debugger's services over the chip's processor.
class Debug final : public CpuDebug {
public:
  using Chip = devices::GameBoyChip;

  Debug(Chip& chip, const std::int64_t& clocks) : chip_(chip), clocks_(clocks) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> out;
    for (const Name& name : kNames) {
      out.push_back({std::string(name.text), chip_.reg(name.index), 16});
    }
    return out;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    constexpr std::uint64_t kFlags = 0xFFF0; // the flags' lower half isn't there
    for (const Name& each : kNames) {
      if (each.text == name) {
        chip_.set_reg(each.index, static_cast<std::uint16_t>(value & (each.index == Chip::kAF ? kFlags : 0xFFFFU)));
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clocks_); }

  [[nodiscard]] std::string cpu_name() const override { return "SM83"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_sm83(static_cast<std::uint16_t>(address),
                                                 [this](std::uint16_t at) { return chip_.peek(at); });
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "SM83 PC, opcode bytes, instruction; AF BC DE HL SP CY";
  }

private:
  struct Name {
    std::string_view text;
    Chip::Register index;
  };
  static constexpr std::array<Name, Chip::kRegisters> kNames = {{{"PC", Chip::kPC},
                                                                 {"SP", Chip::kSP},
                                                                 {"AF", Chip::kAF},
                                                                 {"BC", Chip::kBC},
                                                                 {"DE", Chip::kDE},
                                                                 {"HL", Chip::kHL}}};

  [[nodiscard]] std::uint32_t stack_pointer() const override { return chip_.reg(Chip::kSP); }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    constexpr std::size_t kTextColumn = 15;
    const auto instruction = disassemble(pc);
    std::string line = hex(pc, 4) + " ";
    for (int index = 0; index < instruction.length; ++index) {
      line += " " + hex(chip_.peek(static_cast<std::uint16_t>(pc + static_cast<std::uint32_t>(index))), 2);
    }
    line.resize(kTextColumn, ' ');
    return line + instruction.text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out;
    for (const auto index : {Chip::kAF, Chip::kBC, Chip::kDE, Chip::kHL, Chip::kSP}) {
      const auto name = std::array{"AF=", " BC=", " DE=", " HL=", " SP="}[index];
      out += name + hex(chip_.reg(index), 4);
    }
    return out;
  }

  Chip& chip_;
  const std::int64_t& clocks_;
};

} // namespace vitrine::cores::gameboy
