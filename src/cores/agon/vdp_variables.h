// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the numbers (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/agon.h

#pragma once

#include <cstdint>

namespace vitrine::agon::variable {

// The numbers of VDU 23,0,&F8
inline constexpr std::uint16_t kAffineTransforms = 0x0001; // it only has to exist
inline constexpr std::uint16_t kHardwareSprites = 0x0002;
inline constexpr std::uint16_t kFullDuplex = 0x0101;
inline constexpr std::uint16_t kEchoSize = 0x0102;
inline constexpr std::uint16_t kSkipPacket = 0x0103;
inline constexpr std::uint16_t kEcho = 0x0110;

inline constexpr std::uint16_t kYear = 0x0200;
inline constexpr std::uint16_t kMonth = 0x0201;
inline constexpr std::uint16_t kDay = 0x0202;
inline constexpr std::uint16_t kHour = 0x0203;
inline constexpr std::uint16_t kMinute = 0x0204;
inline constexpr std::uint16_t kSecond = 0x0205;
inline constexpr std::uint16_t kMilliseconds = 0x0206;
inline constexpr std::uint16_t kDayOfWeek = 0x0207;
inline constexpr std::uint16_t kDayOfYear = 0x0208;
inline constexpr std::uint16_t kFreeMemoryLow = 0x0210;
inline constexpr std::uint16_t kFreeMemoryHigh = 0x0211;
inline constexpr std::uint16_t kBuffersUsed = 0x0212;

inline constexpr std::uint16_t kKeyboardLayout = 0x0220;
inline constexpr std::uint16_t kControlKeys = 0x0221;
inline constexpr std::uint16_t kRepeatDelay = 0x0222;
inline constexpr std::uint16_t kRepeatRate = 0x0223;
inline constexpr std::uint16_t kLeds = 0x0224;
inline constexpr std::uint16_t kLedNum = 0x0225;
inline constexpr std::uint16_t kLedCaps = 0x0226;
inline constexpr std::uint16_t kLedScroll = 0x0227;
inline constexpr std::uint16_t kContextId = 0x0230;

inline constexpr std::uint16_t kPointer = 0x0240;
inline constexpr std::uint16_t kMouseEnabled = 0x0241;
inline constexpr std::uint16_t kMouseX = 0x0242; // on the screen
inline constexpr std::uint16_t kMouseY = 0x0243;
inline constexpr std::uint16_t kMouseButtons = 0x0244;
inline constexpr std::uint16_t kMouseWheel = 0x0245;
inline constexpr std::uint16_t kMouseRate = 0x0246;
inline constexpr std::uint16_t kMouseResolution = 0x0247;
inline constexpr std::uint16_t kMouseScaling = 0x0248;
inline constexpr std::uint16_t kMouseAcceleration = 0x0249;
inline constexpr std::uint16_t kWheelAcceleration = 0x024A;
inline constexpr std::uint16_t kPointerVisible = 0x024B;
inline constexpr std::uint16_t kMouseProgramX = 0x0250; // in the program's coordinates
inline constexpr std::uint16_t kMouseProgramY = 0x0251;
inline constexpr std::uint16_t kMouseDeltaX = 0x0252;
inline constexpr std::uint16_t kMouseDeltaY = 0x0253;
inline constexpr std::uint16_t kMouseProgramDeltaX = 0x0254;
inline constexpr std::uint16_t kMouseProgramDeltaY = 0x0255;

inline constexpr std::uint16_t kKeyCode = 0x0260;
inline constexpr std::uint16_t kKeyVirtual = 0x0261;
inline constexpr std::uint16_t kKeyDown = 0x0262;
inline constexpr std::uint16_t kKeyModifiers = 0x0263;
inline constexpr std::uint16_t kKeyControl = 0x0264; // the modifiers one by one, to
inline constexpr std::uint16_t kKeyGui = 0x026B;
inline constexpr std::uint16_t kPollByte = 0x0280;

inline constexpr std::uint16_t kTiles = 0x0300;
inline constexpr std::uint16_t kCopper = 0x0310;
inline constexpr std::uint16_t kAutomaticHardware = 0x0400;
inline constexpr std::uint16_t kLastCharacter = 0x0500;
inline constexpr std::uint16_t kLastRed = 0x0510;
inline constexpr std::uint16_t kLastGreen = 0x0511;
inline constexpr std::uint16_t kLastBlue = 0x0512;
inline constexpr std::uint16_t kLastNumber = 0x0513;
inline constexpr std::uint16_t kLastColour = 0x0514;
inline constexpr std::uint16_t kLastX = 0x0515;
inline constexpr std::uint16_t kLastY = 0x0516;
inline constexpr std::uint16_t kKeymap = 0x0800; // and the number of a key

// The current context's, from here on
inline constexpr std::uint16_t kContextFirst = 0x1000;
inline constexpr std::uint16_t kContextLast = 0x1FFF;
inline constexpr std::uint16_t kContextPalette = 0x0200;
inline constexpr std::uint16_t kContextCharacters = 0x0300;
inline constexpr std::uint16_t kContextMouse = 0x0440;

// What the mouse's settings are at first, and for a 0
inline constexpr int kUsualMouseRate = 60;
inline constexpr int kUsualMouseResolution = 2;
inline constexpr int kUsualMouseScaling = 1;
inline constexpr std::uint16_t kUsualAcceleration = 180;
inline constexpr std::uint32_t kUsualWheelAcceleration = 60000;

} // namespace vitrine::agon::variable
