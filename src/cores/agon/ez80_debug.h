// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cpu_debug.h"
#include "devices/cpu/ez80/ez80_disassembler.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::agon {

// The debugger's services over an eZ80, whose cycles the machine counts. An address is disassembled in the mode that
// the processor is in at the time.
template <class Cpu>
class Ez80Debug final : public cores::CpuDebug {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;

  Ez80Debug(Cpu& cpu, Peek peek, const std::int64_t& cycles) : cpu_(cpu), peek_(std::move(peek)), cycles_(cycles) {}

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values{{"A", cpu_.a(), 8}, {"F", cpu_.f(), 8}};
    for (std::size_t index = 0; index < kPairs.size(); ++index) {
      values.push_back({std::string(kPairs[index]), cpu_.pair(static_cast<int>(index)), 24});
    }
    values.push_back({"SPS", cpu_.sps(), 16});
    values.push_back({"PC", cpu_.pc(), 24});
    values.push_back({"I", cpu_.i(), 8});
    values.push_back({"MBASE", cpu_.mbase(), 8});
    values.push_back({"ADL", cpu_.adl() ? 1u : 0u, 1});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      cpu_.set_a(byte);
    } else if (name == "F") {
      cpu_.set_f(byte);
    } else if (name == "MBASE") {
      cpu_.set_mbase(byte);
    } else if (name == "ADL") {
      cpu_.set_adl(value != 0);
    } else if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint32_t>(value & 0xFFFFFF));
    } else if (name == "SPS") {
      cpu_.set_sps(static_cast<std::uint16_t>(value & 0xFFFF));
    } else {
      for (std::size_t index = 0; index < kPairs.size(); ++index) {
        if (name == kPairs[index]) {
          cpu_.set_pair(static_cast<int>(index), static_cast<std::uint32_t>(value & 0xFFFFFF));
          return true;
        }
      }
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return "eZ80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_ez80(static_cast<std::uint32_t>(address), cpu_.adl(), peek_);
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "eZ80 PC, instruction; AF BC DE HL IX IY SPL SPS MBASE ADL CY";
  }

private:
  static constexpr std::array<std::string_view, 6> kPairs{"BC", "DE", "HL", "IX", "IY", "SP"}; // Cpu::Pair's order

  [[nodiscard]] std::uint32_t stack_pointer() const override {
    return cpu_.adl() ? cpu_.pair(Cpu::kSp) : static_cast<std::uint32_t>(cpu_.mbase()) << 16 | cpu_.sps();
  }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 6) + "  " + disassemble(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string text = "AF=" + hex(cpu_.a(), 2) + hex(cpu_.f(), 2);
    for (std::size_t index = 0; index < kPairs.size(); ++index) {
      text += " " + std::string(kPairs[index]) + "=" + hex(cpu_.pair(static_cast<int>(index)), 6);
    }
    return text + " SPS=" + hex(cpu_.sps(), 4) + " MB=" + hex(cpu_.mbase(), 2) + (cpu_.adl() ? " ADL" : " Z80");
  }

  Cpu& cpu_;
  Peek peek_;
  const std::int64_t& cycles_;
};

} // namespace vitrine::agon
