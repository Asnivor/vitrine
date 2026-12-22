// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

// What the x86 processors in devices/cpu share: the FLAGS bits, the parity table and the kinds of bus cycle.

namespace vitrine::devices::x86 {

// FLAGS / EFLAGS.
inline constexpr std::uint32_t kCarry = 0x0001;
inline constexpr std::uint32_t kParity = 0x0004;
inline constexpr std::uint32_t kAuxiliary = 0x0010;
inline constexpr std::uint32_t kZero = 0x0040;
inline constexpr std::uint32_t kSign = 0x0080;
inline constexpr std::uint32_t kTrap = 0x0100;
inline constexpr std::uint32_t kInterrupt = 0x0200;
inline constexpr std::uint32_t kDirection = 0x0400;
inline constexpr std::uint32_t kOverflow = 0x0800;
inline constexpr std::uint32_t kIoPrivilege = 0x3000; // 80286 on: IOPL
inline constexpr std::uint32_t kNestedTask = 0x4000;  // 80286 on: NT
inline constexpr std::uint32_t kResume = 0x10000;     // 80386 on: RF
inline constexpr std::uint32_t kVirtual86 = 0x20000;  // 80386 on: VM
inline constexpr std::uint32_t kAlignment = 0x40000;  // 80486 on: AC
inline constexpr std::uint32_t kIdentify = 0x200000;  // later 80486s on: ID (CPUID is there)

inline constexpr std::uint32_t kArithmeticFlags = kCarry | kParity | kAuxiliary | kZero | kSign | kOverflow;

// S2:S0 of the 8086 family's bus: the kind of bus cycle, with the pins' own encoding.
enum class BusCycle : std::uint8_t {
  kInterruptAcknowledge = 0,
  kIoRead = 1,
  kIoWrite = 2,
  kHalt = 3,
  kFetch = 4,
  kMemoryRead = 5,
  kMemoryWrite = 6,
  kPassive = 7,
};

constexpr std::array<std::uint8_t, 256> make_parity_table() {
  std::array<std::uint8_t, 256> table{};
  for (unsigned value = 0; value < 256; ++value) {
    unsigned bits = value;
    bits ^= bits >> 4;
    bits ^= bits >> 2;
    bits ^= bits >> 1;
    table[value] = (bits & 1) == 0 ? static_cast<std::uint8_t>(kParity) : std::uint8_t{0};
  }
  return table;
}

// The P flag (0x04 or 0) for each value of a result's low byte.
inline constexpr std::array<std::uint8_t, 256> kParityFlag = make_parity_table();

} // namespace vitrine::devices::x86
