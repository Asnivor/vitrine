// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/video/huc6271.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/huc6271/huc6271.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {
namespace {

// Codes of one length that follow each other; their values are in a list of their own.
struct CodeRun {
  std::uint8_t length;
  std::uint16_t first;
  std::uint8_t count;
};

// Y's average against the last: 0 to 14 bits of difference; 15, some blocks are empty; from 16, a new scale.
constexpr std::array<CodeRun, 5> kLumaStepRuns{
    {{3, 0x000, 7}, {4, 0x00E, 1}, {6, 0x03C, 1}, {7, 0x07A, 2}, {9, 0x1F0, 16}}};
constexpr std::array<std::uint8_t, 27> kLumaStepValues{0x00, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x01, 0x08,
                                                       0x09, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16,
                                                       0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};
// The same for U and V, bits only.
constexpr std::array<CodeRun, 7> kChromaStepRuns{
    {{2, 0x000, 3}, {3, 0x006, 1}, {4, 0x00E, 1}, {5, 0x01E, 1}, {6, 0x03E, 1}, {7, 0x07E, 1}, {8, 0x0FE, 2}}};
constexpr std::array<std::uint8_t, 10> kChromaStepValues{0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09};
// The other coefficients: how many noughts come first, and the bits of the one after them.
constexpr std::array<CodeRun, 10> kLumaRuns{{{2, 0x000, 2},
                                             {3, 0x004, 1},
                                             {4, 0x00A, 2},
                                             {5, 0x018, 3},
                                             {5, 0x01F, 1},
                                             {6, 0x036, 4},
                                             {7, 0x074, 3},
                                             {9, 0x1DC, 2},
                                             {11, 0x778, 16},
                                             {12, 0xF10, 112}}};
constexpr std::array<std::uint8_t, 146> kLumaValues{
    0x01, 0x02, 0x03, 0x04, 0x11, 0x05, 0x12, 0x21, 0x00, 0x06, 0x31, 0x41, 0x51, 0x13, 0x22, 0x61, 0x07, 0x71, 0x09,
    0x19, 0x29, 0x39, 0x49, 0x59, 0x69, 0x79, 0x89, 0x99, 0xA9, 0xB9, 0xC9, 0xD9, 0xE9, 0xF9, 0x08, 0x14, 0x15, 0x16,
    0x17, 0x18, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x42, 0x43, 0x44, 0x45,
    0x46, 0x47, 0x48, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x72, 0x73,
    0x74, 0x75, 0x76, 0x77, 0x78, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96,
    0x97, 0x98, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xC1,
    0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xE1, 0xE2, 0xE3, 0xE4,
    0xE5, 0xE6, 0xE7, 0xE8, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0x10};
constexpr std::array<CodeRun, 10> kChromaRuns{{{2, 0x000, 2},
                                               {3, 0x004, 1},
                                               {4, 0x00A, 2},
                                               {5, 0x018, 4},
                                               {5, 0x01F, 1},
                                               {6, 0x038, 1},
                                               {7, 0x072, 5},
                                               {9, 0x1DC, 2},
                                               {11, 0x778, 16},
                                               {12, 0xF10, 112}}};
constexpr std::array<std::uint8_t, 146> kChromaValues{
    0x01, 0x02, 0x11, 0x03, 0x21, 0x04, 0x12, 0x31, 0x41, 0x00, 0x51, 0x05, 0x13, 0x22, 0x61, 0x71, 0x32, 0x81, 0x09,
    0x19, 0x29, 0x39, 0x49, 0x59, 0x69, 0x79, 0x89, 0x99, 0xA9, 0xB9, 0xC9, 0xD9, 0xE9, 0xF9, 0x06, 0x07, 0x08, 0x14,
    0x15, 0x16, 0x17, 0x18, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x42, 0x43, 0x44,
    0x45, 0x46, 0x47, 0x48, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x72,
    0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96,
    0x97, 0x98, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xC1,
    0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xE1, 0xE2, 0xE3, 0xE4,
    0xE5, 0xE6, 0xE7, 0xE8, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0x10};

constexpr std::array<std::uint8_t, 63> kZigzag{1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12,
                                               19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35,
                                               42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58,
                                               59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

struct Code {
  std::uint8_t value = 0;
  std::uint8_t length = 0;
};
// By the next `kBits` bits of the stream.
template <unsigned kBits>
using CodeTable = std::array<Code, std::size_t{1} << kBits>;

template <unsigned kBits, std::size_t kRuns, std::size_t kValues>
CodeTable<kBits> make_table(const std::array<CodeRun, kRuns>& runs, const std::array<std::uint8_t, kValues>& values) {
  CodeTable<kBits> table{};
  std::size_t next = 0;
  for (const CodeRun& run : runs) {
    const unsigned spare = kBits - run.length;
    for (unsigned code = run.first; code < unsigned{run.first} + run.count; ++code) {
      const Code entry{values[next++], run.length};
      std::fill_n(table.begin() + static_cast<std::ptrdiff_t>(code << spare), std::size_t{1} << spare, entry);
    }
  }
  return table;
}

constexpr unsigned kLumaStepBits = 9, kChromaStepBits = 8, kCoefficientBits = 12;
struct Tables {
  CodeTable<kLumaStepBits> luma_step = make_table<kLumaStepBits>(kLumaStepRuns, kLumaStepValues);
  CodeTable<kChromaStepBits> chroma_step = make_table<kChromaStepBits>(kChromaStepRuns, kChromaStepValues);
  CodeTable<kCoefficientBits> luma = make_table<kCoefficientBits>(kLumaRuns, kLumaValues);
  CodeTable<kCoefficientBits> chroma = make_table<kCoefficientBits>(kChromaRuns, kChromaValues);
};
const Tables& tables() {
  static const Tables kTables;
  return kTables;
}

// ---- the cosine transform, in whole numbers so that every machine gets the same dots ----
constexpr int kCosineShift = 14;
// cos(n * pi / 16) for a whole turn; a nought's row is by the root of a half.
constexpr std::int32_t cosine(int angle) {
  constexpr std::array<std::int32_t, 9> kQuarter{16384, 16069, 15137, 13623, 11585, 9102, 6270, 3196, 0};
  angle &= 31;
  if (angle > 16) {
    angle = 32 - angle;
  }
  return angle <= 8 ? kQuarter[static_cast<std::size_t>(angle)] : -kQuarter[static_cast<std::size_t>(16 - angle)];
}
constexpr auto kWaves = [] {
  std::array<std::array<std::int32_t, 8>, 8> waves{}; // by the place, then the frequency
  for (int place = 0; place < 8; ++place) {
    for (int wave = 0; wave < 8; ++wave) {
      waves[static_cast<std::size_t>(place)][static_cast<std::size_t>(wave)] =
          cosine(wave == 0 ? 4 : (2 * place + 1) * wave);
    }
  }
  return waves;
}();

std::array<std::uint8_t, 64> transform(const std::array<std::int32_t, 64>& block) {
  constexpr std::int64_t kRound = std::int64_t{1} << (2 * kCosineShift - 1);
  const auto level = [](std::int64_t sum) {
    constexpr std::int64_t kMiddle = 128, kFull = 255;
    return static_cast<std::uint8_t>(
        std::clamp(((sum + kRound) >> (2 * kCosineShift)) + kMiddle, std::int64_t{0}, kFull));
  };
  std::array<std::uint8_t, 64> out{};
  if (std::all_of(block.begin() + 1, block.end(), [](std::int32_t part) { return part == 0; })) {
    out.fill(level(std::int64_t{block[0]} * kWaves[0][0] * kWaves[0][0]));
    return out;
  }
  std::array<std::int64_t, 64> half{};
  std::array<bool, 8> used{};
  for (std::size_t column = 0; column < 8; ++column) {
    for (std::size_t wave = 0; wave < 8; ++wave) {
      const std::int64_t part = block[wave * 8 + column];
      if (part != 0) {
        used[column] = true;
        for (std::size_t row = 0; row < 8; ++row) {
          half[row * 8 + column] += part * kWaves[row][wave];
        }
      }
    }
  }
  for (std::size_t row = 0; row < 8; ++row) {
    // The even waves are the same from both ends, the odd ones the other way up.
    std::array<std::array<std::int64_t, 4>, 2> sums{};
    for (std::size_t wave = 0; wave < 8; ++wave) {
      if (used[wave]) {
        for (std::size_t column = 0; column < 4; ++column) {
          sums[wave & 1][column] += half[row * 8 + wave] * kWaves[column][wave];
        }
      }
    }
    for (std::size_t column = 0; column < 4; ++column) {
      out[row * 8 + column] = level(sums[0][column] + sums[1][column]);
      out[row * 8 + 7 - column] = level(sums[0][column] - sums[1][column]);
    }
  }
  return out;
}

std::uint8_t scaled(unsigned value) {
  constexpr unsigned kMost = 0xFE;
  return static_cast<std::uint8_t>(std::clamp(value >> 2, 1U, kMost));
}

} // namespace

// ---- the stream ----

std::uint8_t HuC6271::Stream::next() {
  const std::uint32_t word = bank[position >> 1 & 0x3FFFF];
  const auto byte = static_cast<std::uint8_t>(word >> ((position & 1) * 8));
  position = (position & 0x40000) | ((position + 1) & 0x3FFFF);
  return byte;
}

// The bits of a block, the highest first. An FFh has a byte after it that means nothing but counts.
struct HuC6271::Bits {
  Stream& stream;
  int left; // bytes
  std::uint32_t held = 0;
  int count = 0;

  std::uint8_t byte() {
    if (left <= 0) {
      return 0;
    }
    const std::uint8_t value = stream.next();
    --left;
    if (value == 0xFF) {
      stream.next();
      --left;
    }
    return value;
  }
  std::uint32_t peek(int bits) {
    while (count < bits) {
      held = held << 8 | byte();
      count += 8;
    }
    return held >> (count - bits) & ((1U << bits) - 1);
  }
  // A number of so many bits: the lower half of them are the negative ones.
  std::int32_t number(int bits) {
    if (bits == 0) {
      return 0;
    }
    const auto value = static_cast<std::int32_t>(peek(bits));
    count -= bits;
    return value < 1 << (bits - 1) ? value + 1 - (1 << bits) : value;
  }
  template <std::size_t kSize>
  std::uint8_t code(const std::array<Code, kSize>& table) {
    constexpr int kBits = kSize == 4096 ? 12 : (kSize == 512 ? 9 : 8);
    const Code entry = table[peek(kBits)];
    count -= entry.length;
    return entry.value;
  }
  std::int32_t coefficient(const CodeTable<kCoefficientBits>& table, int& noughts) {
    const std::uint8_t what = code(table);
    noughts = what >> 4;
    return number(what & 15);
  }
  // A block of 8 by 8, by the average `average` and the coefficients in the stream.
  Coefficients block(std::int32_t average, const Quantiser& steps, const CodeTable<kCoefficientBits>& table) {
    const auto times = [](std::int32_t step, std::int32_t value) {
      return std::int32_t{static_cast<std::int16_t>(step * value)};
    };
    Coefficients out{};
    out[0] = times(steps[0], average);
    for (std::size_t place = 0; place < kZigzag.size();) {
      int noughts = 0;
      const std::int32_t value = coefficient(table, noughts);
      if (value == 0) {
        if (noughts == 0) { // the rest is nought
          break;
        }
        if (noughts == 1) {
          noughts = 15;
        }
      }
      place += static_cast<std::size_t>(noughts);
      if (place < kZigzag.size()) {
        const std::size_t index = kZigzag[place++];
        out[index] = times(steps[index], value);
      }
    }
    return out;
  }
};

// ---- the registers ----

void HuC6271::reset() {
  scroll_ = control_ = next_control_ = sync_adjust_ = 0;
  empty_.fill(0);
  formats_.fill(Format::None);
  shown_ = line_ = 0;
  for (std::size_t kind = 0; kind < given_.size(); ++kind) {
    given_[kind].fill(0);
    scaled_[kind].fill(0);
  }
  lost_ = false;
}

void HuC6271::write(int address, std::uint16_t value, std::uint16_t mask) {
  const auto merge = [value, mask](std::uint16_t& what) {
    what = static_cast<std::uint16_t>((what & ~mask) | (value & mask));
  };
  if (address == 4) { // taken at the next line's sync; a chip at rest only takes the bit that starts it
    merge(next_control_);
    if (!running()) {
      next_control_ &= 1;
    }
    return;
  }
  if (!running()) {
    return;
  }
  switch (address) {
  case 0:
  case 2: // the low byte of each half
    if ((mask & 0xFF) != 0) {
      const int part = value & 0xFF;
      scroll_ =
          static_cast<std::uint16_t>((address == 0 ? (scroll_ & 0x100) | part : (scroll_ & 0xFF) | part << 8) & 0x1FF);
    }
    break;
  case 8:
    merge(empty_[0]);
    break;
  case 12:
    merge(empty_[1]);
    break;
  case 16:
    merge(empty_[2]);
    break;
  case 20:
    merge(sync_adjust_);
    break;
  default:
    break;
  }
}

void HuC6271::hsync() {
  if ((next_control_ & 1) == 0) {
    if (running()) { // back to rest
      scroll_ = sync_adjust_ = 0;
      empty_.fill(0);
      line_ = 0;
      formats_.fill(Format::None);
      lost_ = false;
    }
    next_control_ = 0;
  }
  control_ = next_control_;
}

// ---- unpacking ----

// Y's average less the last one's; or, with `empty_run`, that many blocks of 16 by 16 have nothing in them.
int HuC6271::luma_step(Bits& bits, int& empty_run) {
  constexpr int kEmptyBlocks = 15, kFirstScale = 16;
  empty_run = 0;
  while (true) {
    const int code = bits.code(tables().luma_step);
    if (code < kEmptyBlocks) {
      return bits.number(code);
    }
    if (code == kEmptyBlocks) {
      bits.coefficient(tables().luma, empty_run);
      ++empty_run;
      return 0;
    }
    const auto scale = static_cast<unsigned>(code - kFirstScale);
    for (std::size_t index = 0; index < scaled_[0].size(); ++index) {
      scaled_[0][index] = scaled(given_[0][index] * scale);
      scaled_[1][index] = scaled(index == 0 ? given_[1][index] : given_[1][index] * scale);
    }
  }
}

// Sixteen blocks of 16 by 16 dots: four of 8 by 8 for Y, one each for U and V at half the size.
void HuC6271::decode_colours(Picture& picture, Stream& stream, int size) {
  constexpr int kBlocks = kWidth / 16;
  const auto shifted = [](std::uint16_t value) { return static_cast<std::uint32_t>(value + 0x80) & 0xFF; };
  const std::uint32_t nothing = shifted(empty_[0]) << 16 | shifted(empty_[1]) << 8 | shifted(empty_[2]);
  Bits bits{stream, size};
  std::int32_t luma = 0;
  std::array<std::int32_t, 2> chroma{};
  for (int column = 0; column < kBlocks; ++column) {
    int empty_run = 0;
    luma += luma_step(bits, empty_run);
    std::uint32_t* const corner = &picture[static_cast<std::size_t>(column) * 16];
    if (empty_run != 0) {
      const int run = std::min(empty_run, kBlocks - column);
      for (int row = 0; row < kBlockLines; ++row) {
        std::fill_n(corner + row * kWidth, run * 16, nothing);
      }
      column += run - 1;
      luma = 0;
      chroma.fill(0);
      continue;
    }

    std::array<std::array<std::uint8_t, 64>, 6> parts{};
    for (std::size_t part = 0; part < 4; ++part) { // top left, bottom left, top right, bottom right
      if (part != 0) {
        luma += luma_step(bits, empty_run);
      }
      parts[part] = transform(bits.block(luma, scaled_[0], tables().luma));
    }
    for (std::size_t part = 0; part < 2; ++part) {
      chroma[part] += bits.number(bits.code(tables().chroma_step));
      parts[4 + part] = transform(bits.block(chroma[part], scaled_[1], tables().chroma));
    }
    for (unsigned y = 0; y < 16; ++y) {
      for (unsigned x = 0; x < 16; ++x) {
        const std::size_t small = y / 2 * 8 + x / 2;
        corner[y * unsigned{kWidth} + x] = static_cast<std::uint32_t>(parts[x / 8 * 2 + y / 8][y % 8 * 8 + x % 8])
                                               << 16 |
                                           static_cast<std::uint32_t>(parts[4][small]) << 8 | parts[5][small];
      }
    }
  }
}

// Runs of one colour: its number in the upper 4 to 1 bits of a byte, the run in the rest, or in the byte after.
void HuC6271::decode_runs(Picture& picture, Stream& stream, int type, int size) {
  const int shift = 4 - (type & 3);
  const auto next = [&] {
    const std::uint8_t byte = stream.next();
    --size;
    if (byte == 0xFF) {
      stream.next();
      --size;
    }
    return byte;
  };
  std::size_t at = 0;
  while (size > 0) {
    const std::uint8_t byte = next();
    std::size_t run = byte & ((1U << shift) - 1);
    if (run == 0) {
      run = std::size_t{next()} + 1;
    }
    run = std::min(run, picture.size() - at);
    std::fill_n(picture.begin() + static_cast<std::ptrdiff_t>(at), run, std::uint32_t{byte} >> shift);
    at += run;
  }
}

void HuC6271::decode_block(bool first, Stream& stream) {
  constexpr int kColours = 0xF8, kColoursWithSteps = 0xFF;
  constexpr int kSearch = 0x200, kSteps = 128;
  if (!running()) {
    return;
  }
  const std::size_t hidden = shown_ ^ 1U;
  if (first) {
    lost_ = false;
  }

  // the block's mark: FFh, its kind, and its size with the two bytes that say it
  int patience = lost_ ? 0 : kSearch;
  int type = 0;
  int size = 0;
  do {
    do {
      while (stream.next() != 0xFF && patience > 0) {
        --patience;
      }
      type = stream.next();
      --patience;
    } while ((type < 0xF0 || type > 0xF3) && type != kColours && type != kColoursWithSteps && patience > 0);
    const int high = stream.next();
    size = std::int32_t{static_cast<std::int16_t>(high << 8 | stream.next())} - 2;
    if (type == kColoursWithSteps && size <= 0) {
      for (int index = 0; index < kSteps; ++index, --patience) {
        stream.next();
      }
    }
  } while (size <= 0 && patience > 0);

  Picture& picture = buffers_[hidden];
  if (patience <= 0) {
    lost_ = true;
    formats_[hidden] = Format::Palette;
    picture.fill(0);
    return;
  }
  if (type == kColours || type == kColoursWithSteps) {
    formats_[hidden] = Format::Yuv;
    if (type == kColoursWithSteps) {
      for (std::size_t kind = 0; kind < given_.size(); ++kind) {
        for (std::uint8_t& step : given_[kind]) {
          step = stream.next();
        }
        scaled_[kind] = given_[kind];
      }
      size -= kSteps;
    }
    decode_colours(picture, stream, size);
  } else {
    formats_[hidden] = Format::Palette;
    decode_runs(picture, stream, type, size);
  }
}

void HuC6271::swap_buffers() {
  shown_ ^= 1;
  line_ = 0;
}

HuC6271::Format HuC6271::fetch_line(Line& line) {
  line.fill(0);
  if (!running()) {
    return Format::None;
  }
  const Format format = formats_[shown_];
  if (format != Format::None) {
    const unsigned places = (control_ & 2) != 0 ? 0xFF : 0x1FF; // round and round, or off the side
    const auto row = std::span(buffers_[shown_]).subspan(std::size_t{line_} * kWidth, kWidth);
    for (unsigned x = 0; x < unsigned{kWidth}; ++x) {
      const unsigned place = (scroll_ + x) & places;
      if (place < unsigned{kWidth}) {
        line[x] = row[place];
      }
    }
    if (format == Format::Yuv) {
      std::ranges::fill(row, 0U);
    }
  }
  line_ = static_cast<std::uint8_t>((line_ + 1) % kBlockLines);
  if (line_ == 0) {
    formats_[shown_] = Format::None;
  }
  return format;
}

void HuC6271::sync_state(emu::StateArchive& archive) {
  archive.section("huc6271", 1, [&] {
    archive.sync("scroll", scroll_);
    archive.sync("control", control_);
    archive.sync("next_control", next_control_);
    archive.sync_array("empty", std::span(empty_));
    archive.sync("sync_adjust", sync_adjust_);
    for (std::size_t index = 0; index < 2; ++index) {
      const std::string number = std::to_string(index);
      archive.sync_array("buffer" + number, std::span(buffers_[index]));
      archive.sync("format" + number, formats_[index]);
      archive.sync_array("given" + number, std::span(given_[index]));
      archive.sync_array("scaled" + number, std::span(scaled_[index]));
    }
    archive.sync("shown", shown_);
    archive.sync("line", line_);
    archive.sync("lost", lost_);
    shown_ &= 1;
    line_ &= kBlockLines - 1;
  });
}

} // namespace vitrine::devices
