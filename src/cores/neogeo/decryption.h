// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) S. Smith, David Haywood, Fabio Priuli
// Derived from: MAME @ db241df3f0 src/devices/bus/neogeo/prot_cmc.cpp, src/devices/bus/neogeo/prot_sma.cpp,
// src/devices/bus/neogeo/prot_pvc.cpp, src/devices/bus/neogeo/prot_pcm2.cpp, src/devices/bus/neogeo/prot_kof2k2.cpp,
// src/devices/bus/neogeo/prot_kof98.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

// From 1998 on the ROMs of SNK's cartridges are scrambled, and chips on the boards put them right. These do it once, to
// whole ROMs as they are in the dumps.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::neogeo {

// How a program is scrambled, by the game that began it.
enum class ProgramCipher : std::uint8_t {
  None,
  Kof98,
  Kof99,
  Garou,
  GarouH,
  Mslug3,
  Mslug3a,
  Kof2000,
  Kof2002,
  Samsho5,
  Samsho5Sp,
  Mslug5,
  Svc,
  Kof2003,
  Kof2003h
};

// Leaves the program as the processor sees it: the fixed megabyte, then the banks. Throws std::runtime_error if it is
// too short to be what it should.
void decipher_program(std::vector<std::uint8_t>& program, ProgramCipher cipher);

enum class GraphicsChip : std::uint8_t { None, Cmc42, Cmc50 };
void decipher_graphics(std::span<std::uint8_t> graphics, GraphicsChip chip, std::uint8_t key);
// The characters of a cartridge with one of these chips are at the end of its graphics.
std::vector<std::uint8_t> characters_in(std::span<const std::uint8_t> graphics, std::size_t size);

// The sound program of a board with a CMC50.
void decipher_sound_program(std::span<std::uint8_t> program);

// The samples behind a NEO-PCM2: blocks of this many bytes have their halves the other way round ...
void swap_samples(std::span<std::uint8_t> samples, std::size_t block);
// ... or, on the later ones, all of the 16M is mixed, in one of seven ways.
inline constexpr int kSampleMixes = 7;
void unmix_samples(std::span<std::uint8_t> samples, int way);

} // namespace vitrine::cores::neogeo
