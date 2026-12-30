// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: atari800 @ c85992c782 src/cartridge.c (the CAR type numbers), GPL-2.0-or-later,
//   Copyright (C) 2001-2010 Piotr Fusik, Copyright (C) 2001-2023 Atari800 development team

#include "devices/storage/cartridge/atari_car/atari_car.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <stdexcept>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeader = 16;

constexpr CarType kTypes[] = {
    {1, 8, "Standard 8K"},
    {2, 16, "Standard 16K"},
    {3, 16, "OSS two chip (034M)"},
    {5, 32, "DB 32K"},
    {8, 64, "Williams 64K"},
    {9, 64, "Express 64K"},
    {10, 64, "Diamond 64K"},
    {11, 64, "SpartaDOS X 64K"},
    {12, 32, "XEGS 32K"},
    {13, 64, "XEGS 64K (banks 0-7)"},
    {14, 128, "XEGS 128K"},
    {15, 16, "OSS one chip (M091)"},
    {17, 128, "Atrax 128K (decoded)"},
    {18, 40, "Bounty Bob Strikes Back 40K"},
    {21, 8, "Right slot 8K"},
    {22, 32, "Williams 32K"},
    {23, 256, "XEGS 256K"},
    {24, 512, "XEGS 512K"},
    {25, 1024, "XEGS 1M"},
    {26, 16, "MegaCart 16K"},
    {27, 32, "MegaCart 32K"},
    {28, 64, "MegaCart 64K"},
    {29, 128, "MegaCart 128K"},
    {30, 256, "MegaCart 256K"},
    {31, 512, "MegaCart 512K"},
    {32, 1024, "MegaCart 1M"},
    {33, 32, "Switchable XEGS 32K"},
    {34, 64, "Switchable XEGS 64K"},
    {35, 128, "Switchable XEGS 128K"},
    {36, 256, "Switchable XEGS 256K"},
    {37, 512, "Switchable XEGS 512K"},
    {38, 1024, "Switchable XEGS 1M"},
    {39, 8, "Phoenix 8K"},
    {40, 16, "Blizzard 16K"},
    {41, 128, "Atarimax 128K flash"},
    {42, 1024, "Atarimax 1M flash (old)"},
    {43, 128, "SpartaDOS X 128K"},
    {44, 8, "OSS 8K"},
    {45, 16, "OSS two chip (043M)"},
    {46, 4, "Blizzard 4K"},
    {48, 64, "Atrax SDX 64K"},
    {49, 128, "Atrax SDX 128K"},
    {50, 64, "Turbosoft 64K"},
    {51, 128, "Turbosoft 128K"},
    {52, 32, "Ultracart 32K"},
    {53, 8, "Low bank 8K"},
    {54, 128, "SIC! 128K"},
    {55, 256, "SIC! 256K"},
    {56, 512, "SIC! 512K"},
    {57, 2, "Standard 2K"},
    {58, 4, "Standard 4K"},
    {59, 4, "Right slot 4K"},
    {60, 32, "Blizzard 32K"},
    {61, 2048, "MegaMax 2M"},
    {64, 2048, "MegaCart 2M"},
    {67, 64, "XEGS 64K (banks 8-15)"},
    {68, 128, "Atrax 128K"},
    {69, 32, "aDawliah 32K"},
    {70, 64, "aDawliah 64K"},
    {75, 1024, "Atarimax 1M flash"},
    {76, 16, "Williams 16K"},
};

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return std::uint32_t{d[at]} << 24 | std::uint32_t{d[at + 1]} << 16 | std::uint32_t{d[at + 2]} << 8 | d[at + 3];
}

} // namespace

const CarType* car_type(int number) {
  const auto* it = std::ranges::find(kTypes, number, &CarType::number);
  return it != std::end(kTypes) ? it : nullptr;
}

bool is_car(std::span<const std::uint8_t> image) {
  return image.size() >= kHeader && image[0] == 'C' && image[1] == 'A' && image[2] == 'R' && image[3] == 'T';
}

CarFile read_car(std::span<const std::uint8_t> image) {
  if (!is_car(image)) {
    throw std::runtime_error("this is not an Atari cartridge");
  }
  return {static_cast<int>(be32(image, 4)), be32(image, 8), image.subspan(kHeader)};
}

} // namespace vitrine::devices
