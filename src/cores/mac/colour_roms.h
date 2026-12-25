// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::mac {

// A ROM that the later Macintoshes ask the host for, as the firmware "mac.<file>".
struct RomFile {
  const char* file;
  const char* description;
  const char* sha1;
  std::size_t size;
};

inline constexpr const char* kRomIiB = "9779d2c4.rom";
inline constexpr const char* kRomIiA = "97851db6.rom";
inline constexpr const char* kRom030 = "97221136.rom";
inline constexpr const char* kRomSe30Video = "se30vrom.uk6";
inline constexpr const char* kRomToby = "342-0008-a.bin";
inline constexpr const char* kRomMdc824 = "3410868.bin";
inline constexpr const char* kRomLc = "350eacf0.rom";
inline constexpr const char* kRomPortable = "93ca3846.rom";
inline constexpr const char* kRomPowerBook100 = "96645f9c.rom";
inline constexpr const char* kRomQuadra700 = "420dbff3.rom";
inline constexpr const char* kRomPmu = "pmuv1.bin";
inline constexpr const char* kRomEgret = "341s0850.bin";
// Four chips side by side on the bus, the highest byte's first.
inline constexpr std::array<const char*, 4> kRomIici = {"341-0736.um12", "341-0735.um11", "342-0734.um10",
                                                        "342-0733.um9"};
inline constexpr std::array<const char*, 4> kRomLc2 = {"341-0476_ue2-hh.bin", "341-0475_ud2-mh.bin",
                                                       "341-0474_uc2-ml.bin", "341-0473_ub2-ll.bin"};

[[nodiscard]] std::span<const RomFile> colour_rom_files();

// The file's bytes. Throws, naming it, if the host has no such file of the right size.
[[nodiscard]] std::vector<std::uint8_t> load_colour_rom(const emu::CoreCreateParams& params, const char* file);
[[nodiscard]] std::vector<std::uint8_t> load_colour_rom(const emu::CoreCreateParams& params,
                                                        std::span<const char* const, 4> files);

} // namespace vitrine::cores::mac
