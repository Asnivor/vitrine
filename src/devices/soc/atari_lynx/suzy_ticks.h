// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/suzy_defines.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// How long the parts of Suzy's work take, in ticks of 1/16 us.

#pragma once

namespace vitrine::devices::suzy_ticks {

constexpr unsigned kRamRead = 2;
constexpr unsigned kVisibleRow = 60;
constexpr unsigned kControlLine = 54;
constexpr unsigned kLinkedControlOverlap = 48;
constexpr unsigned kActiveBlock = 35;
constexpr unsigned kPalette = 8;
constexpr unsigned kClippedRow = 46;
constexpr unsigned kVerticalSkip = 18;
constexpr unsigned kStretchRow = 8;
constexpr unsigned kTiltRow = 18;

// The memory's bursts and the queues between
constexpr unsigned kCollisionClear = 10;
constexpr unsigned kCollisionDetect = 18;
constexpr unsigned kCollisionMerge = 8;
constexpr unsigned kCollisionGroup = 5;
constexpr unsigned kSourceBurst = 10;
constexpr unsigned kSourceQueueBytes = 8;
constexpr unsigned kSourceTurnover = 1;
constexpr unsigned kPixelQueue = 16;
constexpr unsigned kMergeGroup = 8;
constexpr unsigned kVideoWrite = 10;
constexpr unsigned kVideoRead = 10;
constexpr unsigned kVideoMerge = 8;
constexpr unsigned kXorByte = 2;
constexpr unsigned kPixelPair = 5;
constexpr unsigned kRegularClip = 6;

// Sprites that aren't packed
constexpr unsigned kLiteralRow = 70;
constexpr unsigned kLiteral1Pair = 4;
constexpr unsigned kLiteral1Record = 5;
constexpr unsigned kLiteral1HalfPair = 2;
constexpr unsigned kLiteral4Upscale = 72;
constexpr unsigned kLiteral4Collision = 78;
constexpr unsigned kLiteral4Overlap = 8;
constexpr unsigned kUnpackerBits = 12;
constexpr unsigned kCompleteEnd = 4;
constexpr unsigned kEvenEnd = 6;

// Packed ones
constexpr unsigned kPacket = 4;
constexpr unsigned kPackedReadiness = 72;
constexpr unsigned kScaledPacket = 1;
constexpr unsigned kScaledPacketPair = 3;
constexpr unsigned kPackedRowBus = 12;
constexpr unsigned kPackedRowInner = 24;
constexpr unsigned kPackedCollisionHandoff = 3;

// The display's transfers
constexpr unsigned kDisplayBurst = 28;
constexpr unsigned kGrantOverhead = 10;
constexpr unsigned kDisplayOverlap = 10;

} // namespace vitrine::devices::suzy_ticks
