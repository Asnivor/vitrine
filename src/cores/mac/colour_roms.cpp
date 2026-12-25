// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mac/colour_roms.h"

#include <algorithm>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::mac {
namespace {

constexpr std::size_t kKilobyte = 1024;
constexpr RomFile kRomFiles[] = {
    {kRomIiB, "Macintosh II ROM (second)", "db6b504744281369794e26ba71a6e385cf6227fa", 256 * kKilobyte},
    {kRomIiA, "Macintosh II ROM (first)", "5c264fe976f1e8495d364947c932a5e8309b4300", 256 * kKilobyte},
    {kRom030, "Macintosh IIx, IIcx and SE/30 ROM", "753b94351d94c369616c2c87b19d568dc5e2764e", 256 * kKilobyte},
    {kRomSe30Video, "Macintosh SE/30 video ROM", "584201cc67d9452b2488f7aaaf91619ed8ce8f03", 8 * kKilobyte},
    {kRomToby, "Macintosh II Video Card ROM", "abe85d8a882bb2b8187a28bd6707fc2f5d77eedd", 4 * kKilobyte},
    {kRomMdc824, "Macintosh Display Card 8*24 ROM", "4d3c0632711b7b31c8e0c5cfdd7ec1904f178336", 32 * kKilobyte},
    {kRomIici[0], "Macintosh IIci ROM, first byte", "3e39c80b52f40798502fcbdfc97b315545c4c4d3", 128 * kKilobyte},
    {kRomIici[1], "Macintosh IIci ROM, second byte", "be9f653cab04c304d7ee8d4ec312c23ff5d47efc", 128 * kKilobyte},
    {kRomIici[2], "Macintosh IIci ROM, third byte", "e11ca97181faf26cd0d05bd639d65998805c7822", 128 * kKilobyte},
    {kRomIici[3], "Macintosh IIci ROM, fourth byte", "fecf849c9ac9717c18c13184e24a471888028e46", 128 * kKilobyte},
    {kRomLc, "Macintosh LC ROM", "6bef5853ae736f3f06c2b4e79772f65910c3b7d4", 512 * kKilobyte},
    {kRomEgret, "Macintosh LC and LC II Egret ROM", "95e08ba0c5d4b242f115f104aba9905dbd3fd87c", 0x1100},
    {kRomPortable, "Macintosh Portable ROM", "79b468b33fc53f11e87e2e4b195aac981bf0c0a6", 256 * kKilobyte},
    {kRomPowerBook100, "PowerBook 100 ROM", "7f3acf40b1f63612de2314a2e9fcfeafca0711fc", 256 * kKilobyte},
    {kRomPmu, "Macintosh Portable and PowerBook 100 power manager ROM", "29d2fca7426c31f2b9334832ed3d257974a61bb1",
     0x1800},
    {kRomQuadra700, "Macintosh Quadra 700 ROM", "7a8ee468d16e64f2ad10cb8d1a45e6f07cc9e212", 1024 * kKilobyte},
    {kRomLc2[0], "Macintosh LC II ROM, first byte", "e4e8c883d7f2e002a3f7b7aefaa3840991e57025", 128 * kKilobyte},
    {kRomLc2[1], "Macintosh LC II ROM, second byte", "0b82d8fac570270db9774f6254017d28611ae756", 128 * kKilobyte},
    {kRomLc2[2], "Macintosh LC II ROM, third byte", "876850df61d0233c1dd3c00d48d8d6690186b164", 128 * kKilobyte},
    {kRomLc2[3], "Macintosh LC II ROM, fourth byte", "bb5104110507ca543d106f11c6061245fd90c1a7", 128 * kKilobyte},
};

} // namespace

std::span<const RomFile> colour_rom_files() { return kRomFiles; }

std::vector<std::uint8_t> load_colour_rom(const emu::CoreCreateParams& params, const char* file) {
  const auto* known =
      std::ranges::find_if(kRomFiles, [&](const RomFile& rom) { return std::string_view(rom.file) == file; });
  auto bytes = params.firmware ? params.firmware(std::string("mac.") + file) : std::nullopt;
  if (!bytes || bytes->size() != known->size) {
    throw std::runtime_error(std::format("This Macintosh needs the {}, {}.", known->description, file));
  }
  return std::move(*bytes);
}

std::vector<std::uint8_t> load_colour_rom(const emu::CoreCreateParams& params,
                                          std::span<const char* const, 4> files) {
  std::vector<std::uint8_t> rom;
  for (std::size_t chip = 0; chip < files.size(); ++chip) {
    const auto bytes = load_colour_rom(params, files[chip]);
    rom.resize(bytes.size() * files.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      rom[i * files.size() + chip] = bytes[i];
    }
  }
  return rom;
}

} // namespace vitrine::cores::mac
