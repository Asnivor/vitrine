// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::x68000 {

// The memory map (Inside X68000's chapter 1; docs/x68000.md section 3).
inline constexpr std::uint32_t kGraphicsMemory = 0xC00000;
inline constexpr std::uint32_t kTextMemory = 0xE00000;
inline constexpr std::uint32_t kCrtc = 0xE80000;
inline constexpr std::uint32_t kVideoController = 0xE82000;
inline constexpr std::uint32_t kDmaController = 0xE84000;
inline constexpr std::uint32_t kAreaSet = 0xE86000;
inline constexpr std::uint32_t kMfp = 0xE88000;
inline constexpr std::uint32_t kClock = 0xE8A000;
inline constexpr std::uint32_t kPrinter = 0xE8C000;
inline constexpr std::uint32_t kSystemPort = 0xE8E000;
inline constexpr std::uint32_t kFmSound = 0xE90000;
inline constexpr std::uint32_t kAdpcm = 0xE92000;
inline constexpr std::uint32_t kFloppyController = 0xE94000;
inline constexpr std::uint32_t kHardDisk = 0xE96000;
inline constexpr std::uint32_t kSerial = 0xE98000;
inline constexpr std::uint32_t kPorts = 0xE9A000;
inline constexpr std::uint32_t kIoController = 0xE9C000;
inline constexpr std::uint32_t kExpansion = 0xE9E000;
inline constexpr std::uint32_t kUnusedExpansion = 0xEAE000;
inline constexpr std::uint32_t kMidiCard = 0xEAFA00;     // the CZ-6BM1, as sold
inline constexpr std::uint32_t kExtraAreaSet = 0xEAFA80; // the X68030's
inline constexpr std::uint32_t kSprites = 0xEB0000;
inline constexpr std::uint32_t kUserIo = 0xEC0000;
inline constexpr std::uint32_t kStaticRam = 0xED0000;
inline constexpr std::uint32_t kUnusedIo = 0xEE0000;
inline constexpr std::uint32_t kCharacterRom = 0xF00000;
inline constexpr std::uint32_t kScsiRom = 0xFC0000;
inline constexpr std::uint32_t kIplRom = 0xFE0000;

// Clocks of a 10 MHz 68000 an access waits beyond its four, by 8 KB block from E80000.
//
// These are estimates. X68030 Inside/Out (p. 135) measured the same chips from a 25 MHz 68030, in 40 ns clocks:
// VRAM and CRTC 9, MFP 24, clock 29 to 38, printer and area set 7, YM2151 19 to 53, MSM6258 18 to 22, uPD72065 and 8255
// 19, SPC 18, SCC 41 to 49, DMA controller 31 to 37. Those hold the 68030's bridge to the 10 MHz bus, which costs about
// 7; what is left, less the 400 ns a 68000's own access lasts, in 100 ns clocks, is this table.
[[nodiscard]] constexpr int io_wait(std::uint32_t address) {
  switch (address & 0xFFE000) {
  case kCrtc:
  case kVideoController: return 1;
  case kDmaController: return 8;
  case kMfp: return 5;
  case kClock: return 6;
  case kSerial: return 6;
  case kFmSound:
  case kAdpcm:
  case kFloppyController:
  case kHardDisk:
  case kPorts: return 3;
  default: return 0;
  }
}

// The X68030's waits for the same chips, in 40 ns clocks beyond a bus cycle's three: X68030 Inside/Out p. 135's averages
// of repeated accesses, which it says vary with the 10 MHz bus's phase. The devices it doesn't list are given the
// printer port's.
[[nodiscard]] constexpr int io_wait_x68030(std::uint32_t address, bool write) {
  if (address < kCrtc) {
    return 9;
  }
  if (address >= kSprites && address < kUserIo) {
    return (address & 0x8000) != 0 ? (write ? 18 : 17) : write ? 20 : 17;
  }
  switch (address & 0xFFE000) {
  case kCrtc: return 9;
  case kVideoController: return write ? 11 : 9;
  case kDmaController: return write ? 31 : 37;
  case kMfp: return 24;
  case kClock: return write ? 38 : 29;
  case kFmSound: return write ? 53 : 19;
  case kAdpcm: return write ? 22 : 18;
  case kFloppyController: return 19;
  case kHardDisk: return write ? 19 : 18;
  case kSerial: return write ? 49 : 41;
  case kPorts: return 19;
  default: return 7;
  }
}

} // namespace vitrine::cores::x68000
