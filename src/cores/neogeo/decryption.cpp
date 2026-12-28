// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) S. Smith, David Haywood, Fabio Priuli
// Derived from: MAME @ db241df3f0 src/devices/bus/neogeo/prot_cmc.cpp, src/devices/bus/neogeo/prot_sma.cpp,
// src/devices/bus/neogeo/prot_pvc.cpp, src/devices/bus/neogeo/prot_pcm2.cpp, src/devices/bus/neogeo/prot_kof2k2.cpp,
// src/devices/bus/neogeo/prot_kof98.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "cores/neogeo/decryption.h"

#include "cores/neogeo/cmc_tables.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>

namespace vitrine::cores::neogeo {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kBank = 0x100000;

// Makes a number of some of another's bits, which are given from the highest down.
template <std::size_t Size>
constexpr std::uint32_t pick(std::uint32_t value, const std::array<std::uint8_t, Size>& bits) {
  std::uint32_t result = 0;
  for (const std::uint8_t bit : bits) {
    result = result << 1 | (value >> bit & 1);
  }
  return result;
}

void expect(const Bytes& program, std::size_t size) {
  if (program.size() < size) {
    throw std::runtime_error("the cartridge's program isn't whole");
  }
}

// Programs are words with the low byte first.
std::uint32_t word(std::span<const std::uint8_t> from, std::size_t number) {
  return from[number * 2] | static_cast<std::uint32_t>(from[number * 2 + 1]) << 8;
}
void put_word(std::span<std::uint8_t> to, std::size_t number, std::uint32_t value) {
  to[number * 2] = static_cast<std::uint8_t>(value & 0xFF);
  to[number * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
}

// ---- the boards with an SMA chip: its own 256K are the last of the fixed megabyte, whose rest is hidden in the banks
// ----
template <std::size_t BlockBits>
struct SmaCipher {
  std::array<std::uint8_t, 16> data;
  std::size_t fixed_at; // from the start of the banks
  std::array<std::uint8_t, 19> fixed;
  std::array<std::uint8_t, BlockBits> block;
  std::size_t mixed_size;
  bool blocks_first;
};

constexpr SmaCipher<10> kKof99 = {{13, 7, 3, 0, 9, 4, 5, 6, 1, 12, 8, 14, 10, 11, 2, 15},
                                  0x600000,
                                  {18, 11, 6, 14, 17, 16, 5, 8, 10, 12, 0, 4, 3, 2, 7, 9, 15, 13, 1},
                                  {6, 2, 4, 9, 8, 3, 1, 7, 0, 5},
                                  0x600000,
                                  true};
constexpr SmaCipher<14> kGarou = {{13, 12, 14, 10, 8, 2, 3, 1, 5, 9, 11, 4, 15, 0, 6, 7},
                                  0x610000,
                                  {18, 4, 5, 16, 14, 7, 9, 6, 13, 17, 15, 3, 1, 2, 12, 11, 8, 10, 0},
                                  {9, 4, 8, 3, 13, 6, 2, 7, 0, 12, 1, 11, 10, 5},
                                  0x800000,
                                  false};
constexpr SmaCipher<14> kGarouH = {{14, 5, 1, 11, 7, 4, 10, 15, 3, 12, 8, 13, 0, 2, 9, 6},
                                   0x6F8000,
                                   {18, 5, 16, 11, 2, 6, 7, 17, 3, 12, 8, 14, 4, 0, 9, 1, 10, 15, 13},
                                   {12, 8, 1, 7, 11, 3, 13, 10, 6, 9, 5, 4, 0, 2},
                                   0x800000,
                                   false};
constexpr SmaCipher<15> kMslug3 = {{4, 11, 14, 3, 1, 13, 0, 7, 2, 8, 12, 15, 10, 9, 5, 6},
                                   0x4D0000,
                                   {18, 15, 2, 1, 13, 3, 0, 9, 6, 16, 4, 11, 5, 7, 12, 17, 14, 10, 8},
                                   {2, 11, 0, 14, 6, 4, 13, 8, 9, 3, 10, 7, 5, 12, 1},
                                   0x800000,
                                   false};
constexpr SmaCipher<15> kMslug3a = {{2, 11, 12, 14, 9, 3, 1, 4, 13, 7, 6, 8, 10, 15, 0, 5},
                                    0x4D0000,
                                    {18, 1, 16, 14, 7, 17, 5, 8, 4, 15, 6, 3, 2, 0, 13, 10, 12, 9, 11},
                                    {12, 0, 11, 3, 4, 13, 6, 8, 14, 7, 5, 2, 10, 9, 1},
                                    0x800000,
                                    false};
constexpr SmaCipher<10> kKof2000 = {{12, 8, 11, 3, 15, 14, 7, 0, 10, 13, 6, 5, 9, 2, 1, 4},
                                    0x63A000,
                                    {18, 8, 4, 15, 13, 3, 14, 16, 2, 6, 17, 7, 12, 10, 0, 5, 11, 1, 9},
                                    {4, 1, 3, 8, 6, 2, 7, 0, 9, 5},
                                    0x63A000,
                                    true};

template <std::size_t BlockBits>
void decipher_sma(Bytes& program, const SmaCipher<BlockBits>& cipher) {
  constexpr std::size_t kBanksSize = 0x800000;
  constexpr std::size_t kHidden = 0xC0000;
  constexpr std::size_t kBlockWords = std::size_t{1} << BlockBits;
  expect(program, kBank + kBanksSize);
  const auto banks = std::span(program).subspan(kBank, kBanksSize);
  for (std::size_t at = 0; at < kBanksSize / 2; ++at) {
    put_word(banks, at, pick(word(banks, at), cipher.data));
  }
  const auto unmix_blocks = [&] {
    Bytes block(kBlockWords * 2);
    for (std::size_t at = 0; at + kBlockWords * 2 <= cipher.mixed_size; at += kBlockWords * 2) {
      std::copy_n(banks.begin() + static_cast<std::ptrdiff_t>(at), block.size(), block.begin());
      for (std::uint32_t number = 0; number < kBlockWords; ++number) {
        put_word(banks, at / 2 + number, word(block, pick(number, cipher.block)));
      }
    }
  };
  if (cipher.blocks_first) {
    unmix_blocks();
  }
  for (std::uint32_t number = 0; number < kHidden / 2; ++number) {
    put_word(program, number, word(banks, cipher.fixed_at / 2 + pick(number, cipher.fixed)));
  }
  if (!cipher.blocks_first) {
    unmix_blocks();
  }
}

// ---- the boards with a PVC chip ----
struct PvcCipher {
  std::array<std::uint8_t, 32> fixed; // as the processor has its bytes
  std::array<std::uint8_t, 32> banks;
  std::array<std::uint8_t, 8> middle; // bits 11 to 4 of what the second and the third byte of a long word are
  std::array<std::uint8_t, 4> fixed_blocks;
  std::size_t page;
  std::array<std::uint8_t, 8> pages;
  bool third_rom;
};

constexpr PvcCipher kMslug5 = {
    {0xC2, 0x4B, 0x74, 0xFD, 0x0B, 0x34, 0xEB, 0xD7, 0x10, 0x6D, 0xF9, 0xCE, 0x5D, 0xD5, 0x61, 0x29,
     0xF5, 0xBE, 0x0D, 0x82, 0x72, 0x45, 0x0F, 0x24, 0xB3, 0x34, 0x1B, 0x99, 0xEA, 0x09, 0xF3, 0x03},
    {0x36, 0x09, 0xB0, 0x64, 0x95, 0x0F, 0x90, 0x42, 0x6E, 0x0F, 0x30, 0xF6, 0xE5, 0x08, 0x30, 0x64,
     0x08, 0x04, 0x00, 0x2F, 0x72, 0x09, 0xA0, 0x13, 0xC9, 0x0B, 0xA0, 0x3E, 0xC2, 0x00, 0x40, 0x2B},
    {10, 11, 8, 9, 6, 7, 4, 5},
    {1, 0, 3, 2},
    0x700,
    {5, 4, 7, 6, 1, 0, 3, 2},
    false};
constexpr PvcCipher kSvc = {
    {0x3B, 0x6A, 0xF7, 0xB7, 0xE8, 0xA9, 0x20, 0x99, 0x9F, 0x39, 0x34, 0x0C, 0xC3, 0x9A, 0xA5, 0xC8,
     0xB8, 0x18, 0xCE, 0x56, 0x94, 0x44, 0xE3, 0x7A, 0xF7, 0xDD, 0x42, 0xF0, 0x18, 0x60, 0x92, 0x9F},
    {0x69, 0x0B, 0x60, 0xD6, 0x4F, 0x01, 0x40, 0x1A, 0x9F, 0x0B, 0xF0, 0x75, 0x58, 0x0E, 0x60, 0xB4,
     0x14, 0x04, 0x20, 0xE4, 0xB9, 0x0D, 0x10, 0x89, 0xEB, 0x07, 0x30, 0x90, 0x50, 0x0E, 0x20, 0x26},
    {10, 11, 8, 9, 6, 7, 4, 5},
    {2, 3, 0, 1},
    0xA00,
    {4, 5, 6, 7, 1, 0, 3, 2},
    false};
constexpr PvcCipher kKof2003 = {kSvc.fixed,
                                {0x2F, 0x02, 0x60, 0xBB, 0x77, 0x01, 0x30, 0x08, 0xD8, 0x01, 0xA0,
                                 0xDF, 0x37, 0x0A, 0xF0, 0x65, 0x28, 0x03, 0xD0, 0x23, 0xD3, 0x03,
                                 0x70, 0x42, 0xBB, 0x06, 0xF0, 0x28, 0xBA, 0x0F, 0xF0, 0x7A},
                                {5, 4, 7, 6, 9, 8, 11, 10},
                                {0, 1, 2, 3},
                                0x800,
                                {4, 5, 6, 7, 1, 0, 3, 2},
                                true};
constexpr PvcCipher kKof2003h = {kMslug5.fixed,
                                 {0x2B, 0x09, 0xD0, 0x7F, 0x51, 0x0B, 0x10, 0x4C, 0x5B, 0x07, 0x70,
                                  0x9D, 0x3E, 0x0B, 0xB0, 0xB6, 0x54, 0x09, 0xE0, 0xCC, 0x3D, 0x0D,
                                  0x80, 0x99, 0x87, 0x03, 0x90, 0x82, 0xFE, 0x04, 0x20, 0x18},
                                 {10, 11, 8, 9, 6, 7, 4, 5},
                                 {1, 0, 3, 2},
                                 0x400,
                                 {6, 7, 4, 5, 0, 1, 2, 3},
                                 true};

void decipher_pvc(Bytes& program, const PvcCipher& cipher) {
  constexpr std::size_t kCiphered = 0x800000;
  constexpr std::size_t kBlock = 0x10000;
  constexpr std::size_t kPage = 0x100;
  const std::size_t size = kCiphered + (cipher.third_rom ? kBank : 0);
  expect(program, size);
  if (cipher.third_rom) {
    for (std::size_t at = 0; at < kBank; ++at) {
      program[kCiphered + at] ^= program[0x100002 | at];
    }
  }
  for (std::size_t at = 0; at < kCiphered; ++at) {
    program[at] ^= (at < kBank ? cipher.fixed : cipher.banks)[(at ^ 1) % cipher.fixed.size()];
  }
  for (std::size_t at = kBank; at < kCiphered; at += 4) {
    const std::uint32_t middle = program[at] | static_cast<std::uint32_t>(program[at + 3]) << 8;
    const std::uint32_t right = (middle & 0xF00F) | pick(middle, cipher.middle) << 4;
    program[at] = static_cast<std::uint8_t>(right & 0xFF);
    program[at + 3] = static_cast<std::uint8_t>(right >> 8);
  }

  Bytes sorted(size);
  const auto from = program.begin();
  for (std::uint32_t block = 0; block < kBank / kBlock; ++block) {
    std::copy_n(from + static_cast<std::ptrdiff_t>(pick(block, cipher.fixed_blocks) * kBlock), kBlock,
                sorted.begin() + static_cast<std::ptrdiff_t>(block * kBlock));
  }
  for (std::size_t at = kBank; at < size; at += kPage) {
    const std::size_t source = (at & 0xF00000) | ((at & 0xF00) ^ cipher.page) |
                               std::size_t{pick(static_cast<std::uint32_t>(at >> 12), cipher.pages)} << 12;
    // The last megabyte is the first of the banks.
    const std::size_t to = at + kBank < size ? at + kBank : at + 2 * kBank - size;
    std::copy_n(from + static_cast<std::ptrdiff_t>(source), kPage, sorted.begin() + static_cast<std::ptrdiff_t>(to));
  }
  program = std::move(sorted);
}

// ---- the others ----
template <std::size_t Count>
void sort_blocks(Bytes& program, std::size_t start, const std::array<std::uint8_t, Count>& from) {
  constexpr std::size_t kBlock = 0x80000;
  expect(program, start + Count * kBlock);
  const Bytes before(program.begin() + static_cast<std::ptrdiff_t>(start), program.end());
  for (std::size_t block = 0; block < Count; ++block) {
    std::copy_n(before.begin() + static_cast<std::ptrdiff_t>(from[block] * kBlock), kBlock,
                program.begin() + static_cast<std::ptrdiff_t>(start + block * kBlock));
  }
}

void decipher_kof98(Bytes& program) {
  constexpr std::size_t kCiphered = 0x200000;
  constexpr std::size_t kFirst = 0x800;
  constexpr std::array<std::size_t, 8> kFrom = {0x000000, 0x100000, 0x000004, 0x100004,
                                                0x10000A, 0x00000A, 0x10000E, 0x00000E};
  constexpr std::array<std::size_t, 4> kPlaces = {0x0, 0x4, 0xA, 0xE};
  constexpr std::size_t kHalf = 0x100;
  expect(program, kCiphered);
  const Bytes before(program.begin(), program.begin() + kCiphered);
  const auto copy = [&](std::size_t to, std::size_t from) {
    program[to] = before[from];
    program[to + 1] = before[from + 1];
  };
  for (std::size_t block = kFirst; block < kBank; block += 2 * kHalf) {
    for (std::size_t line = block; line < block + kHalf; line += 0x10) {
      for (std::size_t number = 0; number < kFrom.size(); ++number) {
        copy(line + number * 2, line + kFrom[number] + kHalf);
        copy(line + number * 2 + kHalf, line + kFrom[number]);
      }
      if (block >= 0x80000) {
        const std::size_t crossed = block >= 0xC0000 ? kHalf : 0;
        for (const std::size_t place : kPlaces) {
          copy(line + place, line + place + crossed);
          copy(line + place + kHalf, line + place + (kHalf - crossed));
        }
      }
    }
    copy(block, block);
    copy(block + 2, block + kBank);
    copy(block + kHalf, block + kHalf);
    copy(block + kHalf + 2, block + kBank + kHalf);
  }
  program.erase(program.begin() + kBank, program.begin() + kCiphered);
}

} // namespace

void decipher_program(Bytes& program, ProgramCipher cipher) {
  static constexpr std::array<std::uint8_t, 8> kKof2002Blocks = {2, 5, 6, 3, 0, 7, 4, 1};
  static constexpr std::array<std::uint8_t, 16> kSamsho5Blocks = {0, 1, 14, 13, 10, 3, 4, 9, 6, 15, 12, 5, 2, 11, 8, 7};
  static constexpr std::array<std::uint8_t, 16> kSamsho5SpBlocks = {0, 1,  10, 9,  12, 11, 14, 5,
                                                                    2, 13, 8,  15, 4,  7,  6,  3};
  switch (cipher) {
  case ProgramCipher::None:
    break;
  case ProgramCipher::Kof98:
    decipher_kof98(program);
    break;
  case ProgramCipher::Kof99:
    decipher_sma(program, kKof99);
    break;
  case ProgramCipher::Garou:
    decipher_sma(program, kGarou);
    break;
  case ProgramCipher::GarouH:
    decipher_sma(program, kGarouH);
    break;
  case ProgramCipher::Mslug3:
    decipher_sma(program, kMslug3);
    break;
  case ProgramCipher::Mslug3a:
    decipher_sma(program, kMslug3a);
    break;
  case ProgramCipher::Kof2000:
    decipher_sma(program, kKof2000);
    break;
  case ProgramCipher::Kof2002:
    sort_blocks(program, kBank, kKof2002Blocks);
    break;
  case ProgramCipher::Samsho5:
    sort_blocks(program, 0, kSamsho5Blocks);
    break;
  case ProgramCipher::Samsho5Sp:
    sort_blocks(program, 0, kSamsho5SpBlocks);
    break;
  case ProgramCipher::Mslug5:
    decipher_pvc(program, kMslug5);
    break;
  case ProgramCipher::Svc:
    decipher_pvc(program, kSvc);
    break;
  case ProgramCipher::Kof2003:
    decipher_pvc(program, kKof2003);
    break;
  case ProgramCipher::Kof2003h:
    decipher_pvc(program, kKof2003h);
    break;
  }
}

// ---- graphics: four bytes at a time, first their values and then their places ----

void decipher_graphics(std::span<std::uint8_t> graphics, GraphicsChip chip, std::uint8_t key) {
  if (chip == GraphicsChip::None) {
    return;
  }
  const CmcTables& tables = chip == GraphicsChip::Cmc42 ? kCmc42 : kCmc50;
  const std::size_t words = graphics.size() / 4;
  Bytes values(words * 4);
  const auto pair = [&](std::size_t at, std::size_t first, std::size_t second, const CmcTable& high,
                        const CmcTable& other, const CmcTable& low, bool swapped) {
    const std::size_t middle = at >> 8 & 0xFF;
    const std::uint8_t mixed = low[(at & 0xFF) ^ tables.low_by_middle[middle]];
    const auto key0 = static_cast<std::uint8_t>((high[middle] & 0xFE) | (mixed & 0x01));
    const auto key1 = static_cast<std::uint8_t>((mixed & 0xFE) | (other[middle] & 0x01));
    values[at * 4 + first] = graphics[at * 4 + (swapped ? second : first)] ^ key0;
    values[at * 4 + second] = graphics[at * 4 + (swapped ? first : second)] ^ key1;
  };
  for (std::size_t at = 0; at < words; ++at) {
    pair(at, 0, 3, tables.outer_high, tables.inner_high, tables.outer_low, (at >> 8 & 1) != 0);
    pair(at, 1, 2, tables.inner_high, tables.outer_high, tables.inner_low,
         ((at >> 16 ^ tables.top_by_middle[at >> 8 & 0xFF]) & 1) != 0);
  }

  constexpr std::size_t kUneven = 0x3000000 / 4; // three times 16M: the last third is on its own
  constexpr std::size_t kEven = 0x2000000 / 4;
  for (std::size_t at = 0; at < words; ++at) {
    std::size_t from = at ^ key;
    from ^= std::size_t{tables.middle_by_top[from >> 16 & 0xFF]} << 8;
    from ^= std::size_t{tables.middle_by_low[from & 0xFF]} << 8;
    from ^= std::size_t{tables.top_by_low[from & 0xFF]} << 16;
    from ^= std::size_t{tables.top_by_middle[from >> 8 & 0xFF]} << 16;
    from ^= tables.low_by_middle[from >> 8 & 0xFF];
    if (words == kUneven) {
      from = at < kEven ? from & (kEven - 1) : kEven + (from & (kEven / 2 - 1));
    } else {
      from &= words - 1;
    }
    std::copy_n(values.begin() + static_cast<std::ptrdiff_t>(from * 4), 4,
                graphics.begin() + static_cast<std::ptrdiff_t>(at * 4));
  }
}

std::vector<std::uint8_t> characters_in(std::span<const std::uint8_t> graphics, std::size_t size) {
  Bytes characters(size);
  if (graphics.size() < size) {
    return characters;
  }
  const auto from = graphics.last(size);
  for (std::size_t at = 0; at < size; ++at) {
    characters[at] = from[(at & ~std::size_t{0x1F}) + ((at & 7) << 2) + ((~at & 8) >> 2) + ((at & 0x10) >> 4)];
  }
  return characters;
}

// ---- the sound's ----

void decipher_sound_program(std::span<std::uint8_t> program) {
  constexpr std::size_t kSummed = 0x10000;
  constexpr std::array<std::uint8_t, 16> kKeyBits = {12, 0, 2, 4, 8, 15, 7, 13, 10, 1, 3, 6, 11, 9, 14, 5};
  constexpr std::array<std::uint8_t, 16> kLastBits = {7, 15, 14, 6, 5, 13, 12, 4, 11, 3, 10, 2, 9, 1, 8, 0};
  constexpr std::array<std::array<std::uint8_t, 16>, 8> kBlockBits = {
      {// the lowest first
       {15, 14, 10, 7, 1, 2, 3, 8, 0, 12, 11, 13, 6, 9, 5, 4},
       {7, 1, 8, 11, 15, 9, 2, 3, 5, 13, 4, 14, 10, 0, 6, 12},
       {8, 6, 14, 3, 10, 7, 15, 1, 4, 0, 2, 5, 13, 11, 12, 9},
       {2, 8, 15, 9, 3, 4, 11, 7, 13, 6, 0, 10, 1, 12, 14, 5},
       {1, 13, 6, 15, 14, 3, 8, 10, 9, 4, 7, 12, 5, 2, 0, 11},
       {11, 15, 3, 4, 7, 0, 9, 2, 6, 14, 12, 1, 8, 5, 10, 13},
       {10, 5, 13, 8, 6, 15, 1, 14, 11, 9, 3, 0, 12, 7, 4, 2},
       {9, 3, 7, 0, 2, 12, 4, 11, 14, 10, 5, 8, 15, 13, 1, 6}}};
  if (program.size() < kSummed) {
    return;
  }
  std::uint32_t sum = 0; // the chip adds up the first 64K for its key
  for (const std::uint8_t byte : program.first(kSummed)) {
    sum += byte;
  }
  const std::uint32_t key = pick(sum & 0xFFFF, kKeyBits);
  const Bytes before(program.begin(), program.end());
  for (std::size_t block = 0; block < std::min(kBlockBits.size(), program.size() / kSummed); ++block) {
    auto bits = kBlockBits[block];
    std::ranges::reverse(bits);
    for (std::uint32_t at = 0; at < kSummed; ++at) {
      std::uint32_t from = pick(at ^ key, bits);
      from ^= kSoundLowByHigh[from >> 8];
      from ^= std::uint32_t{kSoundHighByLow[from & 0xFF]} << 8;
      program[block * kSummed + at] = before[block * kSummed + pick(from, kLastBits)];
    }
  }
}

void swap_samples(std::span<std::uint8_t> samples, std::size_t block) {
  for (; samples.size() >= block; samples = samples.subspan(block)) {
    std::swap_ranges(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(block / 2),
                     samples.begin() + static_cast<std::ptrdiff_t>(block / 2));
  }
}

void unmix_samples(std::span<std::uint8_t> samples, int way) {
  constexpr std::size_t kSize = 0x1000000;
  constexpr std::array<std::array<std::uint32_t, 2>, kSampleMixes> kPlaces = {{{0x000000, 0xA5000},
                                                                               {0xFFCE20, 0x01000},
                                                                               {0xFE2CF6, 0x4E001},
                                                                               {0xFFAC28, 0xC2000},
                                                                               {0xFEB2C0, 0x0A000},
                                                                               {0xFF14EA, 0xA7001},
                                                                               {0xFFB440, 0x02000}}};
  constexpr std::array<std::array<std::uint8_t, 8>, kSampleMixes> kKeys = {
      {{0xF9, 0xE0, 0x5D, 0xF3, 0xEA, 0x92, 0xBE, 0xEF},
       {0xC4, 0x83, 0xA8, 0x5F, 0x21, 0x27, 0x64, 0xAF},
       {0xC3, 0xFD, 0x81, 0xAC, 0x6D, 0xE7, 0xBF, 0x9E},
       {0xC3, 0xFD, 0x81, 0xAC, 0x6D, 0xE7, 0xBF, 0x9E},
       {0xCB, 0x29, 0x7D, 0x43, 0xD2, 0x3A, 0xC2, 0xB4},
       {0x4B, 0xA4, 0x63, 0x46, 0xF0, 0x91, 0xEA, 0x62},
       {0x4B, 0xA4, 0x63, 0x46, 0xF0, 0x91, 0xEA, 0x62}}};
  if (samples.size() < kSize) {
    throw std::runtime_error("the cartridge's samples aren't whole");
  }
  const auto& [offset, turned] = kPlaces[static_cast<std::size_t>(way)];
  const auto& keys = kKeys[static_cast<std::size_t>(way)];
  const Bytes before(samples.begin(), samples.begin() + kSize);
  for (std::uint32_t at = 0; at < kSize; ++at) {
    // Bits 0 and 16 change places.
    const std::uint32_t place = ((at & 0xFEFFFE) | (at & 1) << 16 | (at >> 16 & 1)) ^ turned;
    samples[place] = before[(at + offset) & (kSize - 1)] ^ keys[place & 7];
  }
}

} // namespace vitrine::cores::neogeo
