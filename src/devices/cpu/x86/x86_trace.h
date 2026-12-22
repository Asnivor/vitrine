// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/i8080/i8080_disassembler.h"
#include "devices/cpu/x86/x86_disassembler.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What a core's Debuggable, Disassembler and Tracer need from an x86 CPU of either kind (I8086 and V30, or X86Core).
// Call the trace functions from the Link's instruction_start(), when ip() is the instruction about to run.
namespace vitrine::devices {

namespace x86_trace_detail {

inline constexpr std::array<const char*, 8> kRegisters{"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
inline constexpr std::array<const char*, 6> kSegments{"ES", "CS", "SS", "DS", "FS", "GS"};

// An 80386 or later.
template <class Cpu>
consteval bool is_32bit() {
  if constexpr (requires { Cpu::k32; }) {
    return Cpu::k32;
  } else {
    return false;
  }
}
template <class Cpu>
inline constexpr bool kWide = is_32bit<Cpu>();
// X86Core; the others have their segment registers in an array.
template <class Cpu>
inline constexpr bool kHasSegmentStates = requires(const Cpu& cpu) { cpu.segment(0).selector; };

template <class Cpu>
std::uint16_t selector(const Cpu& cpu, std::size_t index) {
  if constexpr (kHasSegmentStates<Cpu>) {
    return cpu.segment(static_cast<int>(index)).selector;
  } else {
    return cpu.segments[index];
  }
}

template <class Cpu>
bool native(const Cpu& cpu) {
  if constexpr (requires { cpu.native_mode(); }) {
    return cpu.native_mode();
  } else {
    return true;
  }
}

} // namespace x86_trace_detail

inline constexpr const char* kX86TraceHeader =
    "x86: CS:IP, machine code, instruction, registers (AX, BX, CX, DX, SI, DI, BP, SP, DS, ES, SS), "
    "flags (ODITSZAPC), clock";

// The instruction at an offset of the code segment, as the CPU's present mode decodes it: the V20's and V30's 8080 mode
// and the 80386's 32-bit segments are followed. `read` gives the byte at an offset of the segment, without side
// effects.
template <class Cpu>
[[nodiscard]] X86Disassembly disassemble_as_cpu(const Cpu& cpu, std::uint32_t offset,
                                                const std::function<std::uint8_t(std::uint32_t)>& read, X86Isa isa) {
  if (!x86_trace_detail::native(cpu)) {
    I8080Disassembly line =
        disassemble_i8080(static_cast<std::uint16_t>(offset), [&](std::uint16_t address) { return read(address); });
    return {std::move(line.text), line.length};
  }
  bool code32 = false;
  if constexpr (requires { cpu.code_is_32bit(); }) {
    code32 = cpu.code_is_32bit();
  }
  return disassemble_x86(offset, read, isa, code32);
}

// "F000:E05B  EA 5B E0 00 F0           JMP F000:E05Bh"
template <class Cpu>
[[nodiscard]] std::string x86_trace_disassembly(const Cpu& cpu, const std::function<std::uint8_t(std::uint32_t)>& read,
                                                X86Isa isa) {
  const std::uint32_t offset = cpu.ip();
  const X86Disassembly instruction = disassemble_as_cpu(cpu, offset, read, isa);
  std::string bytes;
  for (int i = 0; i < instruction.length; ++i) {
    bytes += std::format("{:02X} ", read(offset + static_cast<std::uint32_t>(i)));
  }
  return std::format("{:04X}:{:0{}X}  {:<24} {:<32}", x86_trace_detail::selector(cpu, 1), offset,
                     x86_trace_detail::kWide<Cpu> ? 8 : 4, bytes, instruction.text);
}

// "AX:0001 BX:... SS:0030 oditsZaPc 1234"
template <class Cpu>
[[nodiscard]] std::string x86_trace_registers(const Cpu& cpu) {
  constexpr std::array<std::size_t, 8> kOrder{0, 3, 1, 2, 6, 7, 5, 4};
  std::string line;
  for (const std::size_t index : kOrder) {
    line += std::format("{}{}:{:0{}X} ", x86_trace_detail::kWide<Cpu> ? "E" : "", x86_trace_detail::kRegisters[index],
                        cpu.regs[index], x86_trace_detail::kWide<Cpu> ? 8 : 4);
  }
  for (const std::size_t index : {std::size_t{3}, std::size_t{0}, std::size_t{2}}) {
    line += std::format("{}:{:04X} ", x86_trace_detail::kSegments[index], x86_trace_detail::selector(cpu, index));
  }
  constexpr std::string_view kSet = "ODITSZAPC";
  constexpr std::string_view kClear = "oditszapc";
  constexpr std::array<int, 9> kBits{11, 10, 9, 8, 7, 6, 4, 2, 0};
  for (std::size_t i = 0; i < kBits.size(); ++i) {
    line += (cpu.flags() >> kBits[i] & 1) != 0 ? kSet[i] : kClear[i];
  }
  return line + std::format(" {}", cpu.cycles());
}

// For Debuggable. PC is the linear address of the next instruction, for the disassembler.
template <class Cpu>
[[nodiscard]] std::vector<emu::RegisterValue> x86_registers(const Cpu& cpu) {
  constexpr bool kWide = x86_trace_detail::kWide<Cpu>;
  constexpr std::uint8_t kBits = kWide ? 32 : 16;
  const std::string prefix = kWide ? "E" : "";
  std::vector<emu::RegisterValue> values;
  std::uint32_t code_base = static_cast<std::uint32_t>(x86_trace_detail::selector(cpu, 1)) << 4;
  if constexpr (x86_trace_detail::kHasSegmentStates<Cpu>) {
    code_base = cpu.segment(1).base;
  }
  values.push_back({"PC", static_cast<std::uint32_t>(code_base + cpu.ip()), 32});
  for (std::size_t i = 0; i < x86_trace_detail::kRegisters.size(); ++i) {
    values.push_back({prefix + x86_trace_detail::kRegisters[i], cpu.regs[i], kBits});
  }
  values.push_back({prefix + "IP", cpu.ip(), kBits});
  values.push_back({prefix + "FLAGS", cpu.flags(), kBits});
  for (std::size_t i = 0; i < (kWide ? 6U : 4U); ++i) {
    values.push_back({x86_trace_detail::kSegments[i], x86_trace_detail::selector(cpu, i), 16});
  }
  if constexpr (requires { cpu.cr0(); }) {
    values.push_back({kWide ? "CR0" : "MSW", cpu.cr0(), kBits});
  }
  return values;
}

// False for an unknown register, and for PC, the control registers, and segments in protected mode, which can't be set.
template <class Cpu>
bool set_x86_register(Cpu& cpu, std::string_view name, std::uint64_t value) {
  using Register = typename decltype(cpu.regs)::value_type;
  using Address = decltype(cpu.ip());
  for (std::size_t i = 0; i < x86_trace_detail::kSegments.size(); ++i) {
    if (name != x86_trace_detail::kSegments[i]) {
      continue;
    }
    if constexpr (x86_trace_detail::kHasSegmentStates<Cpu>) {
      if (cpu.protected_mode() || (i >= 4 && !x86_trace_detail::kWide<Cpu>)) {
        return false;
      }
      const auto offset = cpu.ip();
      cpu.set_real_segment(static_cast<int>(i), static_cast<std::uint16_t>(value));
      if (i == 1) {
        cpu.set_ip(offset);
      }
    } else {
      if (i >= cpu.segments.size()) {
        return false;
      }
      const auto offset = cpu.ip();
      cpu.segments[i] = static_cast<std::uint16_t>(value);
      if (i == 1) {
        cpu.set_ip(offset);
      }
    }
    return true;
  }
  if constexpr (x86_trace_detail::kWide<Cpu>) {
    if (!name.starts_with('E')) {
      return false;
    }
    name.remove_prefix(1);
  } else {
    value &= 0xFFFF;
  }
  if (name == "IP") {
    cpu.set_ip(static_cast<Address>(value));
    return true;
  }
  if (name == "FLAGS") {
    cpu.set_flags(static_cast<Address>(value));
    return true;
  }
  for (std::size_t i = 0; i < x86_trace_detail::kRegisters.size(); ++i) {
    if (name == x86_trace_detail::kRegisters[i]) {
      cpu.regs[i] = static_cast<Register>(value);
      return true;
    }
  }
  return false;
}

} // namespace vitrine::devices
