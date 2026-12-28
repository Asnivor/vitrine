// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

// The Game Boy chip's registers, by their place from FF00h, and the bits of the picture's control register.
namespace vitrine::devices::gb {

inline constexpr std::uint8_t kButtons = 0x00;
inline constexpr std::uint8_t kLinkData = 0x01;
inline constexpr std::uint8_t kLinkControl = 0x02;
inline constexpr std::uint8_t kDivider = 0x04;
inline constexpr std::uint8_t kTimer = 0x05;
inline constexpr std::uint8_t kTimerReload = 0x06;
inline constexpr std::uint8_t kTimerControl = 0x07;
inline constexpr std::uint8_t kRequests = 0x0F;
inline constexpr std::uint8_t kNr10 = 0x10;
inline constexpr std::uint8_t kNr11 = 0x11;
inline constexpr std::uint8_t kNr12 = 0x12;
inline constexpr std::uint8_t kNr13 = 0x13;
inline constexpr std::uint8_t kNr14 = 0x14;
inline constexpr std::uint8_t kNr21 = 0x16;
inline constexpr std::uint8_t kNr22 = 0x17;
inline constexpr std::uint8_t kNr23 = 0x18;
inline constexpr std::uint8_t kNr24 = 0x19;
inline constexpr std::uint8_t kNr30 = 0x1A;
inline constexpr std::uint8_t kNr31 = 0x1B;
inline constexpr std::uint8_t kNr32 = 0x1C;
inline constexpr std::uint8_t kNr33 = 0x1D;
inline constexpr std::uint8_t kNr34 = 0x1E;
inline constexpr std::uint8_t kNr41 = 0x20;
inline constexpr std::uint8_t kNr42 = 0x21;
inline constexpr std::uint8_t kNr43 = 0x22;
inline constexpr std::uint8_t kNr44 = 0x23;
inline constexpr std::uint8_t kNr50 = 0x24;
inline constexpr std::uint8_t kNr51 = 0x25;
inline constexpr std::uint8_t kNr52 = 0x26;
inline constexpr std::uint8_t kWaveRam = 0x30;
inline constexpr std::uint8_t kWaveRamEnd = 0x3F;
inline constexpr std::uint8_t kLcdc = 0x40;
inline constexpr std::uint8_t kStat = 0x41;
inline constexpr std::uint8_t kScy = 0x42;
inline constexpr std::uint8_t kScx = 0x43;
inline constexpr std::uint8_t kLy = 0x44;
inline constexpr std::uint8_t kLyc = 0x45;
inline constexpr std::uint8_t kDma = 0x46;
inline constexpr std::uint8_t kBgp = 0x47;
inline constexpr std::uint8_t kObp0 = 0x48;
inline constexpr std::uint8_t kObp1 = 0x49;
inline constexpr std::uint8_t kWy = 0x4A;
inline constexpr std::uint8_t kWx = 0x4B;
// the Color's
inline constexpr std::uint8_t kColorMode = 0x4C;
inline constexpr std::uint8_t kSpeed = 0x4D;
inline constexpr std::uint8_t kVideoBank = 0x4F;
inline constexpr std::uint8_t kBootOff = 0x50;
inline constexpr std::uint8_t kHdma1 = 0x51;
inline constexpr std::uint8_t kHdma2 = 0x52;
inline constexpr std::uint8_t kHdma3 = 0x53;
inline constexpr std::uint8_t kHdma4 = 0x54;
inline constexpr std::uint8_t kHdma5 = 0x55;
inline constexpr std::uint8_t kInfrared = 0x56;
inline constexpr std::uint8_t kBgPaletteIndex = 0x68;
inline constexpr std::uint8_t kBgPaletteData = 0x69;
inline constexpr std::uint8_t kObjPaletteIndex = 0x6A;
inline constexpr std::uint8_t kObjPaletteData = 0x6B;
inline constexpr std::uint8_t kObjPriority = 0x6C;
inline constexpr std::uint8_t kRamBank = 0x70;
inline constexpr std::uint8_t kSpare72 = 0x72;
inline constexpr std::uint8_t kSpare73 = 0x73;
inline constexpr std::uint8_t kSpare74 = 0x74;
inline constexpr std::uint8_t kSpare75 = 0x75;
inline constexpr std::uint8_t kPcm12 = 0x76;
inline constexpr std::uint8_t kPcm34 = 0x77;

inline constexpr unsigned kBgOn = 0x01;
inline constexpr unsigned kObjOn = 0x02;
inline constexpr unsigned kObjTall = 0x04;
inline constexpr unsigned kBgMap = 0x08;
inline constexpr unsigned kTileSelect = 0x10;
inline constexpr unsigned kWindowOn = 0x20;
inline constexpr unsigned kWindowMap = 0x40;
inline constexpr unsigned kPanelOn = 0x80;

inline constexpr unsigned kVblankRequest = 0x01;
inline constexpr unsigned kStatRequest = 0x02;
inline constexpr unsigned kTimerRequest = 0x04;
inline constexpr unsigned kLinkRequest = 0x08;
inline constexpr unsigned kButtonRequest = 0x10;

// The picture's times, in periods of the clock.
inline constexpr unsigned kLineCycles = 456;
inline constexpr unsigned kSearchCycles = 80;
inline constexpr unsigned kLines = 154;
inline constexpr unsigned kFrameCycles = kLineCycles * kLines;

constexpr std::uint8_t low8(unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); }
constexpr std::uint16_t low16(unsigned value) { return static_cast<std::uint16_t>(value & 0xFFFF); }

} // namespace vitrine::devices::gb
