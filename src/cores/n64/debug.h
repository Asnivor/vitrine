// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/n64/machine.h"
#include "cores/shared/cpu_debug.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::n64 {

class Debug final : public CpuDebug {
public:
  explicit Debug(Machine& board) : board_(board) {}

  std::string cpu_name() const override { return "VR4300"; }
  std::string pc_register() const override { return "PC"; }
  std::string trace_header() const override { return "PC  Instruction  R1-R31  CY"; }
  std::uint64_t total_cycles() const override { return board_.cpu().clocks(); }

  // The VR4300 has memory-mapped I/O. A bus monitor alone would miss
  // loads and stores that hit the primary data cache.
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)>) override { return false; }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)>) override { return false; }

  std::vector<emu::RegisterValue> registers() const override {
    const auto& cpu = board_.cpu();
    std::vector<emu::RegisterValue> values{{"PC", cpu.pc(), 64}, {"HI", cpu.hi(), 64}, {"LO", cpu.lo(), 64},
                                           {"Status", cpu.system(12), 32}, {"Cause", cpu.system(13), 32},
                                           {"EPC", cpu.system(14), 64}};
    for (int i = 0; i < 32; ++i) {
      values.push_back({"R" + std::to_string(i), cpu.gpr(i), 64});
    }
    return values;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      board_.cpu().set_pc(extended(value));
      return true;
    }
    for (int i = 1; i < 32; ++i) {
      if (name == "R" + std::to_string(i)) {
        board_.cpu().set_gpr(i, value);
        return true;
      }
    }
    return false;
  }

  emu::Disassembly disassemble(std::uint64_t address) const override {
    std::uint32_t physical = 0;
    if (!board_.cpu().where(extended(address), physical)) {
      return {"unmapped", 4};
    }
    const auto op = board_.peek(physical);
    const auto code = op >> 26;
    const auto rs = reg(op >> 21);
    const auto rt = reg(op >> 16);
    const auto rd = reg(op >> 11);
    const auto pc = static_cast<std::uint32_t>(address);
    const auto imm = static_cast<std::int16_t>(op);
    if (op == 0) {
      return {"nop", 4};
    }
    if (code == 0) {
      const auto fn = op & 63;
      if (fn == 8 || fn == 9) {
        return {fn == 8 ? "jr " + rs : "jalr " + rd + ", " + rs, 4};
      }
      if (fn == 12 || fn == 13) {
        return {fn == 12 ? "syscall" : "break", 4};
      }
      static constexpr const char* kAlu[] = {"add", "addu", "sub", "subu", "and", "or", "xor", "nor",
                                             "", "", "slt", "sltu", "dadd", "daddu", "dsub", "dsubu"};
      if (fn >= 32 && fn < 48 && fn != 40 && fn != 41) {
        return {std::string(kAlu[fn - 32]) + " " + rd + ", " + rs + ", " + rt, 4};
      }
    }
    if (code == 2 || code == 3) {
      return {(code == 2 ? "j $" : "jal $") + hex(((pc + 4) & 0xf0000000) | ((op << 2) & 0xfffffff), 8), 4};
    }
    if (code == 4 || code == 5) {
      return {(code == 4 ? "beq " : "bne ") + rs + ", " + rt + ", $" +
                  hex(pc + 4 + static_cast<std::uint32_t>(imm * 4), 8), 4};
    }
    if (code >= 8 && code <= 15) {
      static constexpr const char* kImmediate[] = {"addi", "addiu", "slti", "sltiu", "andi", "ori", "xori", "lui"};
      return {std::string(kImmediate[code - 8]) + " " + rt + ", " + (code == 15 ? "" : rs + ", ") +
                  "$" + hex(op, 4), 4};
    }
    if (code >= 32) {
      static constexpr const char* kMemory[] = {
          "lb", "lh", "lwl", "lw", "lbu", "lhu", "lwr", "lwu", "sb", "sh", "swl", "sw", "sdl", "sdr", "swr", "cache",
          "ll", "lwc1", "lwc2", "", "lld", "ldc1", "ldc2", "ld", "sc", "swc1", "swc2", "", "scd", "sdc1", "sdc2", "sd"};
      if (code != 51 && code != 59) {
        const auto operand = code >= 48 && (code & 3) == 1 ? "f" + std::to_string((op >> 16) & 31) : rt;
        return {std::string(kMemory[code - 32]) + " " + operand + ", " + std::to_string(imm) + "(" + rs + ")", 4};
      }
    }
    return {".word $" + hex(op, 8), 4};
  }

private:
  static std::uint64_t extended(std::uint64_t value) {
    return value <= 0xffffffff ? static_cast<std::uint64_t>(static_cast<std::int32_t>(value)) : value;
  }
  static std::string reg(std::uint32_t index) { return "r" + std::to_string(index & 31); }
  std::uint32_t stack_pointer() const override { return static_cast<std::uint32_t>(board_.cpu().gpr(29)); }
  std::string trace_instruction(std::uint32_t pc) const override { return hex(pc, 8) + "  " + disassemble(pc).text; }
  std::string trace_registers() const override {
    std::string line;
    for (int i = 1; i < 32; ++i) {
      const auto value = board_.cpu().gpr(i);
      line += " R" + std::to_string(i) + "=" + hex(static_cast<std::uint32_t>(value >> 32), 8) +
              hex(static_cast<std::uint32_t>(value), 8);
    }
    return line;
  }

  Machine& board_;
};

} // namespace vitrine::cores::n64
