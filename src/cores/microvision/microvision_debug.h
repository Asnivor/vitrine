// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/running_order.h"
#include "cores/microvision/cartridges.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/mcs48/mcs48_disasm.h"
#include "devices/cpu/tms1000/tms1000_instructions.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::microvision {

// The debugger's services over the processor of whichever cartridge is in. A TMS1100's addresses are in the order that
// its pages run in (RunningOrder).
template <class Tms, class Mcs>
class MicrovisionDebug final : public CpuDebug {
public:
  MicrovisionDebug(Tms& tms, Mcs& mcs, const devices::Tms1000Program& program, const std::int64_t& cycles)
      : tms_(tms), mcs_(mcs), program_(program), cycles_(cycles) {}

  void set_cartridge(Chip chip, std::span<const std::uint8_t> image) {
    chip_ = chip;
    image_ = image;
  }

  [[nodiscard]] static const handhelds::RunningOrder& order() {
    static const handhelds::RunningOrder kOrder(
        kPage, [](std::uint16_t place) { return devices::tms1000_next_counter(place, kCounterBits); });
    return kOrder;
  }

  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    if (chip_ == Chip::Tms1100) {
      return {{"PC", order().order(tms_.next_address()), 12},
              {"A", tms_.accumulator(), 4},
              {"X", tms_.x(), 4},
              {"Y", tms_.y(), 4},
              {"S", tms_.status() ? 1u : 0u, 1},
              {"SL", tms_.status_latch() ? 1u : 0u, 1},
              {"R", tms_.r_lines(), 16},
              {"O", tms_.o_lines(), 8}};
    }
    std::vector<emu::RegisterValue> out = {{"PC", mcs_.pc(), 12},  {"A", mcs_.a(), 8},   {"PSW", mcs_.psw(), 8},
                                           {"T", mcs_.timer(), 8}, {"P1", mcs_.p1(), 8}, {"P2", mcs_.p2(), 8}};
    for (int index = 0; index < 8; ++index) {
      out.push_back({"R" + std::to_string(index), mcs_.reg(index), 8});
    }
    return out;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const bool tms = chip_ == Chip::Tms1100;
    if (name == "PC" && tms) {
      tms_.set_next_address(static_cast<std::uint16_t>(order().address(static_cast<std::uint32_t>(value & 0x7FF))));
    } else if (name == "PC") {
      mcs_.set_pc(static_cast<std::uint16_t>(value & 0x3FF));
    } else if (name == "A" && tms) {
      tms_.set_accumulator(static_cast<std::uint8_t>(value & 0x0F));
    } else if (name == "A") {
      mcs_.set_a(static_cast<std::uint8_t>(value & 0xFF));
    } else if (name == "X" && tms) {
      tms_.set_x(static_cast<std::uint8_t>(value & 0x0F));
    } else if (name == "Y" && tms) {
      tms_.set_y(static_cast<std::uint8_t>(value & 0x0F));
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }

  [[nodiscard]] std::string cpu_name() const override { return chip_ == Chip::Tms1100 ? "TMS1100" : "8021"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    if (chip_ == Chip::Tms1100) {
      return {tms_text(static_cast<std::uint32_t>(address & 0x7FF)), 1};
    }
    const auto at = static_cast<std::uint16_t>(address & 0x3FF);
    return devices::disassemble_mcs48(at, byte(at), byte(static_cast<std::uint16_t>((at + 1) & 0x3FF)));
  }
  [[nodiscard]] std::string trace_header() const override { return cpu_name() + " PC, instruction; registers CY"; }

private:
  static constexpr int kCounterBits = 6;
  static constexpr std::size_t kPage = std::size_t{1} << kCounterBits;

  [[nodiscard]] std::uint32_t stack_pointer() const override {
    return chip_ == Chip::Tms1100 ? 0u : mcs_.psw() & 7u; // the TMS1100's return is a register
  }
  [[nodiscard]] std::uint8_t byte(std::uint16_t at) const { return at < image_.size() ? image_[at] : std::uint8_t{0}; }
  [[nodiscard]] std::string tms_text(std::uint32_t at) const {
    using devices::Tms1000Instruction;
    const std::uint16_t opcode = program_.opcode(static_cast<std::uint16_t>(order().address(at)));
    std::string written = devices::disassemble_tms1000(program_.model(), opcode);
    if ((program_.instruction(opcode, false).fixed & (Tms1000Instruction::kBranch | Tms1000Instruction::kCall)) != 0) {
      written += " (here " + hex(order().order(opcode & (kPage - 1)), 2) + ")";
    }
    return written;
  }
  [[nodiscard]] std::string trace_instruction(std::uint32_t pc) const override {
    return hex(pc, 3) + "  " + disassemble(pc).text;
  }
  [[nodiscard]] std::string trace_registers() const override {
    std::string out;
    for (const emu::RegisterValue& value : registers()) {
      if (value.name != "PC") {
        out += (out.empty() ? "" : " ") + value.name + "=" + hex(static_cast<std::uint32_t>(value.value), 2);
      }
    }
    return out;
  }

  Tms& tms_;
  Mcs& mcs_;
  const devices::Tms1000Program& program_;
  const std::int64_t& cycles_;
  Chip chip_ = Chip::Tms1100;
  std::span<const std::uint8_t> image_;
};

} // namespace vitrine::cores::microvision
