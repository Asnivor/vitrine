// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/preview/picture.h"

#include "common/compress.h"
#include "media/preview/picture_files.h"
#include "media/volume/source.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

namespace vitrine::media {
namespace {

using Data = std::span<const std::uint8_t>;

template <std::size_t N>
constexpr std::array<std::uint32_t, N> colours(const std::array<std::uint32_t, N>& rrggbb) {
  std::array<std::uint32_t, N> out = {};
  for (std::size_t i = 0; i < N; ++i) {
    out[i] = colour(rrggbb[i]);
  }
  return out;
}
std::size_t at(int n) { return static_cast<std::size_t>(n); }
int bit(int value, int n) { return value >> n & 1; }

// Eight pixels of two colours.
void eight(Picture& p, int x, int y, int bits, std::uint32_t ink, std::uint32_t paper) {
  for (int i = 0; i < 8; ++i) {
    put(p, x + i, y, bit(bits, 7 - i) != 0 ? ink : paper);
  }
}

constexpr auto kSpectrum =
    colours<16>({0x000000, 0x0000D7, 0xD70000, 0xD700D7, 0x00D700, 0x00D7D7, 0xD7D700, 0xD7D7D7, 0x000000, 0x0000FF,
                 0xFF0000, 0xFF00FF, 0x00FF00, 0x00FFFF, 0xFFFF00, 0xFFFFFF});
int spectrum_line(int y) { return (y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2; }

Picture spectrum(Data file) {
  const Bytes0 d(file);
  auto p = blank_picture(256, 192);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < 32; ++x) {
      const int a = file.size() >= 6912 ? d[at(6144 + y / 8 * 32 + x)] : 0x38, bright = (a >> 6 & 1) * 8;
      eight(p, x * 8, y, d[at(spectrum_line(y) + x)], kSpectrum[at((a & 7) + bright)],
            kSpectrum[at((a >> 3 & 7) + bright)]);
    }
  }
  return p;
}

// The Timex's two others: colours for every line, and 512 pixels across.
Picture timex(Data file, bool wide) {
  const Bytes0 d(file);
  auto p = blank_picture(wide ? 512 : 256, 192, wide ? 0.5 : 1);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < 32; ++x) {
      const int first = d[at(spectrum_line(y) + x)], second = d[at(6144 + spectrum_line(y) + x)];
      if (wide) {
        eight(p, x * 16, y, first, kSpectrum[0], kSpectrum[7]);
        eight(p, x * 16 + 8, y, second, kSpectrum[0], kSpectrum[7]);
      } else {
        const int bright = (second >> 6 & 1) * 8;
        eight(p, x * 8, y, first, kSpectrum[at((second & 7) + bright)], kSpectrum[at((second >> 3 & 7) + bright)]);
      }
    }
  }
  return p;
}

std::uint32_t sam_colour(int v) {
  const auto level = [&](int n) { return (bit(v, n + 4) * 4 + bit(v, n) * 2 + bit(v, 3)) * 255 / 7; };
  return colour(level(1), level(2), level(0));
}

Picture sam(Data file, int mode) {
  const Bytes0 d(file);
  static constexpr std::array<int, 16> kFirst = {0, 17, 34, 51, 68, 85, 102, 119, 8, 25, 42, 59, 76, 93, 110, 127};
  const std::size_t size = mode == 2 ? 14336 : 24576;
  std::array<std::uint32_t, 16> pens = {};
  const bool kept = file.size() >= size + 16; // SCREEN$ keeps the palette after the screen
  for (std::size_t i = 0; i < 16; ++i) {
    pens[i] = sam_colour(kept ? d[size + i] : mode == 3 && i == 3 ? 127 : kFirst[i]);
  }
  auto p = blank_picture(mode == 3 ? 512 : 256, 192, mode == 3 ? 0.5 : 1);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < (mode == 2 ? 32 : 128); ++x) {
      if (mode == 2) {
        const int a = d[at(8192 + y * 32 + x)], bright = (a >> 6 & 1) * 8;
        eight(p, x * 8, y, d[at(y * 32 + x)], pens[at((a & 7) + bright)], pens[at((a >> 3 & 7) + bright)]);
        continue;
      }
      const int b = d[at(y * 128 + x)];
      if (mode == 4) {
        put(p, x * 2, y, pens[at(b >> 4)]);
        put(p, x * 2 + 1, y, pens[at(b & 15)]);
      } else {
        for (int i = 0; i < 4; ++i) {
          put(p, x * 4 + i, y, pens[at(b >> (6 - i * 2) & 3)]);
        }
      }
    }
  }
  return p;
}

Picture amstrad(Data file, int mode) {
  const Bytes0 d(file);
  static constexpr std::array<int, 16> kInks = {1, 24, 20, 6, 26, 0, 2, 8, 10, 12, 14, 16, 18, 22, 1, 16};
  const auto ink = [](int pen) {
    const int n = kInks[at(pen)]; // the firmware's numbers count blue, red and green in threes
    const auto level = [](int v) { return v == 0 ? 0 : v == 1 ? 128 : 255; };
    return colour(level(n / 3 % 3), level(n / 9), level(n % 3));
  };
  const int pixels = 2 << mode; // in a byte
  auto p = blank_picture(80 * pixels, 200, mode == 0 ? 2 : mode == 1 ? 1 : 0.5);
  for (int y = 0; y < 200; ++y) {
    for (int x = 0; x < 80; ++x) {
      const int b = d[at(y / 8 * 80 + y % 8 * 2048 + x)];
      for (int i = 0; i < pixels; ++i) {
        const int pen = mode == 0   ? bit(b, 7 - i) | bit(b, 3 - i) << 1 | bit(b, 5 - i) << 2 | bit(b, 1 - i) << 3
                        : mode == 1 ? bit(b, 7 - i) | bit(b, 3 - i) << 1
                                    : bit(b, 7 - i);
        put(p, x * pixels + i, y, ink(pen));
      }
    }
  }
  return p;
}

constexpr auto kC64 = colours<16>({0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
                                   0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595});

// `bitmap`, `screen` and `colour_ram`: where each is in the file. `background`: its colour; none: two colours a cell.
Picture c64(Data file, std::size_t bitmap, std::size_t screen, std::size_t colour_ram, std::size_t background) {
  const Bytes0 d(file);
  const bool multi = background != 0;
  const bool bare = screen >= file.size(); // only the bitmap was saved
  auto p = blank_picture(multi ? 160 : 320, 200, multi ? 2 : 1);
  for (int y = 0; y < 200; ++y) {
    for (int x = 0; x < 40; ++x) {
      const int cell = y / 8 * 40 + x, b = d[bitmap + at(cell * 8 + y % 8)], s = bare ? 0x10 : d[screen + at(cell)];
      if (!multi) {
        eight(p, x * 8, y, b, kC64[at(s >> 4)], kC64[at(s & 15)]);
        continue;
      }
      const std::array<int, 4> pens = {d[background] & 15, s >> 4, s & 15, d[colour_ram + at(cell)] & 15};
      for (int i = 0; i < 4; ++i) {
        put(p, x * 4 + i, y, kC64[at(pens[at(b >> (6 - i * 2) & 3)])]);
      }
    }
  }
  return p;
}

int apple_line(int y) { return (y & 7) << 10 | (y & 0x38) << 4 | (y >> 6) * 40; }

Picture apple(Data file) {
  const Bytes0 d(file);
  auto p = blank_picture(280, 192);
  constexpr auto kColours = colours<4>({0xFF44FD, 0x14F53C, 0x14CFFD, 0xFF6A3C}); // violet, green, blue, orange
  for (int y = 0; y < 192; ++y) {
    std::array<bool, 282> on = {}; // with one more at each end
    for (int x = 0; x < 280; ++x) {
      on[at(x + 1)] = bit(d[at(apple_line(y) + x / 7)], x % 7) != 0;
    }
    for (int x = 0; x < 280; ++x) {
      const int shifted = d[at(apple_line(y) + x / 7)] >> 7 << 1;
      const bool here = on[at(x + 1)], before = on[at(x)], after = on[at(x + 2)];
      if (here) { // two together are white; one alone has the colour of its place
        put(p, x, y, before || after ? colour(255, 255, 255) : kColours[at(shifted + x % 2)]);
      } else if (before && after) {
        put(p, x, y, kColours[at(shifted + (x + 1) % 2)]);
      }
    }
  }
  return p;
}

Picture apple_double(Data file) {
  const Bytes0 d(file);
  auto p = blank_picture(560, 192, 0.5);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < 560; ++x) { // the other memory's column, then the main one's
      const int column = x / 7, from = column % 2 == 0 ? 0 : 8192;
      if (bit(d[at(from + apple_line(y) + column / 2)], x % 7) != 0) {
        put(p, x, y, colour(255, 255, 255));
      }
    }
  }
  return p;
}

Picture apple_double_colour(Data file) {
  const Bytes0 d(file);
  constexpr auto kColours =
      colours<16>({0x000000, 0xE31E60, 0x604EBB, 0xFF44FD, 0x00A242, 0x9C9C9C, 0x14CFFD, 0xD0D0FF, 0xA86F20, 0xFF6A3C,
                   0xA0A0A0, 0xFF9C8C, 0x14F53C, 0xB8FFB8, 0x54C0A1, 0xFFFFFF});
  auto p = blank_picture(560, 192, 0.5);
  for (int y = 0; y < 192; ++y) {
    for (int dot = 0; dot < 140; ++dot) {
      int index = 0;
      for (int bit_n = 0; bit_n < 4; ++bit_n) {
        const int x = dot * 4 + bit_n;
        const int column = x / 7, from = column % 2 == 0 ? 0 : 8192;
        index |= bit(d[at(from + apple_line(y) + column / 2)], x % 7) << bit_n;
      }
      for (int bit_n = 0; bit_n < 4; ++bit_n) {
        put(p, dot * 4 + bit_n, y, kColours[at(index)]);
      }
    }
  }
  return p;
}

// Planes in words side by side, as the Atari ST has them.
Picture atari_st(Data file, int mode, std::size_t palette, std::size_t screen, bool packed) {
  const Bytes0 d(file);
  const int planes = mode == 0 ? 4 : mode == 1 ? 2 : 1, width = mode == 0 ? 320 : 640, height = mode == 2 ? 400 : 200;
  std::array<std::uint32_t, 16> pens = {};
  for (std::size_t i = 0; i < 16; ++i) {
    const int c = d.big(palette + i * 2);
    const auto level = [&](int shift) { return ((c >> shift & 7) << 1 | (c >> (shift + 3) & 1)) * 255 / 15; };
    pens[i] = (c & 0x888) == 0 ? colour((c >> 8 & 7) * 255 / 7, (c >> 4 & 7) * 255 / 7, (c & 7) * 255 / 7)
                               : colour(level(8), level(4), level(0)); // the STE's
  }
  if (mode == 2) {
    const bool inverse = (d.big(palette) & 1) == 0;
    pens[0] = inverse ? colour(0, 0, 0) : colour(255, 255, 255);
    pens[1] = inverse ? colour(255, 255, 255) : colour(0, 0, 0);
  }
  auto p = blank_picture(width, height, mode == 1 ? 0.5 : 1);
  const int row = width / 8; // of a plane
  for (int y = 0; y < height; ++y) {
    std::vector<std::uint8_t> line;
    if (packed) {
      line = unpack_bits(d, screen, at(row * planes)); // plane after plane
    }
    for (int x = 0; x < width; ++x) {
      int pen = 0;
      for (int n = 0; n < planes; ++n) {
        const int b = packed ? line[at(n * row + x / 8)]
                             : d[screen + at(y * row * planes + x / 16 * planes * 2 + n * 2 + x / 8 % 2)];
        pen |= bit(b, 7 - x % 8) << n;
      }
      put(p, x, y, pens[at(pen)]);
    }
  }
  return p;
}

constexpr auto kTms = colours<16>({0x000000, 0x000000, 0x21C842, 0x5EDC78, 0x5455ED, 0x7D76FC, 0xD4524D, 0x42EBF5,
                                   0xFC5554, 0xFF7978, 0xD4C154, 0xE6CE80, 0x21B03B, 0xC95BBA, 0xCCCCCC, 0xFFFFFF});

Picture msx2(Data file, std::size_t start) { // the TMS9918's third mode, in the MSX's usual places
  const Bytes0 d(file);
  auto p = blank_picture(256, 192);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < 32; ++x) {
      const int third = y / 64 * 2048,
                name = file.size() >= start + 0x1B00 ? d[start + at(0x1800 + y / 8 * 32 + x)] : y / 8 % 8 * 32 + x;
      const int place = third + name * 8 + y % 8, c = d[start + at(0x2000 + place)];
      eight(p, x * 8, y, d[start + at(place)], kTms[at(c >> 4)], kTms[at(c & 15)]);
    }
  }
  return p;
}

Picture v9938(Data file, std::size_t start, int screen) {
  const Bytes0 d(file);
  static constexpr std::array<int, 16> kFirst = {0x000, 0x000, 0x161, 0x373, 0x117, 0x237, 0x511, 0x267,
                                                 0x711, 0x733, 0x661, 0x664, 0x141, 0x625, 0x555, 0x777};
  const std::size_t palette = start + (screen < 7 ? 0x7680u : 0xFA80u);
  const bool kept =
      file.size() >= palette + 32 && std::ranges::any_of(file.subspan(palette, 32), [](auto b) { return b != 0; });
  std::array<std::uint32_t, 16> pens = {};
  for (std::size_t i = 0; i < 16; ++i) {
    const int first = kFirst[i];
    const int red = kept ? d[palette + i * 2] >> 4 & 7 : first >> 8, blue = kept ? d[palette + i * 2] & 7 : first & 7;
    const int green = kept ? d[palette + i * 2 + 1] & 7 : first >> 4 & 7;
    pens[i] = colour(red * 255 / 7, green * 255 / 7, blue * 255 / 7);
  }
  const bool wide = screen == 6 || screen == 7;
  auto p = blank_picture(wide ? 512 : 256, 212, wide ? 0.5 : 1);
  const int row = screen < 7 ? 128 : 256;
  for (int y = 0; y < 212; ++y) {
    for (int x = 0; x < p.width; ++x) {
      if (screen == 8) {
        const int b = d[start + at(y * row + x)];
        put(p, x, y, colour((b >> 2 & 7) * 255 / 7, (b >> 5) * 255 / 7, (b & 3) * 85));
      } else if (screen == 6) {
        put(p, x, y, pens[at(d[start + at(y * row + x / 4)] >> (6 - x % 4 * 2) & 3)]);
      } else {
        put(p, x, y, pens[at(d[start + at(y * row + x / 2)] >> (x % 2 == 0 ? 4 : 0) & 15)]);
      }
    }
  }
  return p;
}

Picture bbc(Data file, int mode) {
  const Bytes0 d(file);
  constexpr auto kColours =
      colours<8>({0x000000, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF});
  const int bits = mode == 0 || mode == 4 ? 1 : mode == 2 ? 4 : 2, columns = mode < 3 ? 80 : 40, pixels = 8 / bits;
  auto p = blank_picture(columns * pixels, 256, 320.0 / (columns * pixels));
  for (int y = 0; y < 256; ++y) {
    for (int x = 0; x < columns; ++x) {
      const int b = d[at((y / 8 * columns + x) * 8 + y % 8)];
      for (int i = 0; i < pixels; ++i) {
        const int c = bits == 1   ? bit(b, 7 - i) * 7
                      : bits == 2 ? std::array{0, 1, 3, 7}[at(bit(b, 7 - i) << 1 | bit(b, 3 - i))]
                                  : bit(b, 1 - i) | bit(b, 3 - i) << 1 | bit(b, 5 - i) << 2;
        put(p, x * pixels + i, y, kColours[at(c)]);
      }
    }
  }
  return p;
}

std::uint32_t atari_colour(int v) {
  const double light = (v & 15) / 15.0, turn = ((v >> 4) - 1) * 0.4488 - 1.0; // 15 hues round the circle
  const double i = v < 16 ? 0 : 0.25 * std::cos(turn), q = v < 16 ? 0 : 0.25 * std::sin(turn);
  const auto level = [](double x) { return static_cast<int>(std::lround(std::clamp(x, 0.0, 1.0) * 255)); };
  return colour(level(light + 0.956 * i + 0.621 * q), level(light - 0.272 * i - 0.647 * q),
                level(light - 1.106 * i + 1.703 * q));
}

Picture atari(Data file, bool four) {
  const Bytes0 d(file);
  const bool kept = file.size() == 7684; // Micro Painter's: the four colours at the end, the background last
  const std::array<std::uint32_t, 4> pens = {atari_colour(kept ? d[7683] : 0), atari_colour(kept ? d[7680] : 0x28),
                                             atari_colour(kept ? d[7681] : 0xCA), atari_colour(kept ? d[7682] : 0x94)};
  auto p = blank_picture(four ? 160 : 320, 192, four ? 2 : 1);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < 40; ++x) {
      const int b = d[at(y * 40 + x)];
      if (!four) {
        eight(p, x * 8, y, b, colour(255, 255, 255), colour(0, 0, 0));
        continue;
      }
      for (int i = 0; i < 4; ++i) {
        put(p, x * 4 + i, y, pens[at(b >> (6 - i * 2) & 3)]);
      }
    }
  }
  return p;
}

Picture atari_gr9(Data file) {
  const Bytes0 d(file);
  auto p = blank_picture(80, 192, 2);
  for (int y = 0; y < 192; ++y) {
    for (int x = 0; x < 40; ++x) {
      const int b = d[at(y * 40 + x)];
      for (int i = 0; i < 2; ++i) {
        const int shade = i == 0 ? b >> 4 : b & 15;
        const int level = shade * 255 / 15;
        put(p, x * 2 + i, y, colour(level, level, level));
      }
    }
  }
  return p;
}

Picture atari_tiny(Data file) {
  const Bytes0 d(file);
  int resolution = d[0];
  std::size_t palette = 1;
  if (resolution >= 3) {
    resolution -= 3;
    palette += 4;
  }
  if (resolution < 0 || resolution > 2) {
    throw std::runtime_error("it is a Tiny picture of an unknown resolution");
  }
  std::vector<std::uint8_t> combined;
  combined.resize(32);
  for (std::size_t i = 0; i < 16; ++i) {
    const int c = d.big(palette + i * 2);
    combined[i * 2] = static_cast<std::uint8_t>(c >> 8);
    combined[i * 2 + 1] = static_cast<std::uint8_t>(c);
  }
  const std::size_t control_count_at = palette + 32;
  const std::size_t control_count = static_cast<std::size_t>(d.big(control_count_at));
  const std::size_t data_count = static_cast<std::size_t>(d.big(control_count_at + 2));
  const std::size_t controls_at = control_count_at + 4;
  const std::size_t data_at = controls_at + control_count;
  std::vector<std::uint16_t> words;
  words.reserve(16000);
  std::size_t control = controls_at;
  std::size_t data = data_at;
  for (; control < controls_at + control_count && words.size() < 16000;) {
    const int c = d[control++] >= 128 ? d[control - 1] - 256 : d[control - 1];
    if (c < 0) {
      const int copy = -c;
      for (int i = 0; i < copy && words.size() < 16000 && data + 2 <= data_at + data_count * 2; ++i) {
        words.push_back(static_cast<std::uint16_t>(d.big(data)));
        data += 2;
      }
    } else if (c == 0 || c == 1) {
      if (control + 2 > controls_at + control_count) {
        break;
      }
      const int count = d[control] << 8 | d[control + 1];
      control += 2;
      if (c == 0) {
        if (data + 2 > data_at + data_count * 2) {
          break;
        }
        const std::uint16_t value = static_cast<std::uint16_t>(d.big(data));
        data += 2;
        for (int i = 0; i < count && words.size() < 16000; ++i) {
          words.push_back(value);
        }
      } else {
        for (int i = 0; i < count && words.size() < 16000 && data + 2 <= data_at + data_count * 2; ++i) {
          words.push_back(static_cast<std::uint16_t>(d.big(data)));
          data += 2;
        }
      }
    } else {
      if (data + 2 > data_at + data_count * 2) {
        break;
      }
      const std::uint16_t value = static_cast<std::uint16_t>(d.big(data));
      data += 2;
      for (int i = 0; i < c && words.size() < 16000; ++i) {
        words.push_back(value);
      }
    }
  }
  if (words.size() != 16000) {
    throw std::runtime_error("the Tiny picture has too few data words");
  }
  combined.resize(32 + 32000);
  for (std::size_t i = 0; i < words.size(); ++i) {
    // in the file one plane after another, and each of its twenty columns from top to bottom, as in low resolution
    const auto line = i % 200, column = i / 200 % 20, plane = i / 4000;
    const auto to = 32 + (line * 80 + column * 4 + plane) * 2;
    combined[to] = static_cast<std::uint8_t>(words[i] >> 8);
    combined[to + 1] = static_cast<std::uint8_t>(words[i]);
  }
  return atari_st(combined, resolution, 0, 32, false);
}

Picture oric(Data file) {
  const Bytes0 d(file);
  constexpr auto kColours =
      colours<8>({0x000000, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF});
  auto p = blank_picture(240, 200);
  for (int y = 0; y < 200; ++y) {
    int ink = 7, paper = 0;
    for (int x = 0; x < 40; ++x) {
      const int b = d[at(y * 40 + x)];
      const bool attribute = (b & 0x60) == 0;
      if (attribute) {
        ink = (b & 0x18) == 0 ? b & 7 : ink;
        paper = (b & 0x18) == 0x10 ? b & 7 : paper;
      }
      const int other = (b & 0x80) != 0 ? 7 : 0; // inverse
      for (int i = 0; i < 6; ++i) {
        put(p, x * 6 + i, y, kColours[at((!attribute && bit(b, 5 - i) != 0 ? ink : paper) ^ other)]);
      }
    }
  }
  return p;
}

Picture cga(Data file, std::size_t start, bool four) {
  const Bytes0 d(file);
  constexpr auto kColours = colours<4>({0x000000, 0x55FFFF, 0xFF55FF, 0xFFFFFF});
  auto p = blank_picture(four ? 320 : 640, 200, four ? 1 : 0.5);
  for (int y = 0; y < 200; ++y) {
    for (int x = 0; x < 80; ++x) {
      const int b = d[start + at(y % 2 * 8192 + y / 2 * 80 + x)];
      if (!four) {
        eight(p, x * 8, y, b, colour(255, 255, 255), colour(0, 0, 0));
        continue;
      }
      for (int i = 0; i < 4; ++i) {
        put(p, x * 4 + i, y, kColours[at(b >> (6 - i * 2) & 3)]);
      }
    }
  }
  return p;
}

// Two colours, line after line.
Picture plain(Data file, std::size_t start, int width, int height, std::uint32_t ink, std::uint32_t paper) {
  const Bytes0 d(file);
  auto p = blank_picture(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width / 8; ++x) {
      eight(p, x * 8, y, d[start + at(y * width / 8 + x)], ink, paper);
    }
  }
  return p;
}

Picture mac_paint(Data file, std::size_t start) {
  const Bytes0 d(file);
  std::size_t place = start + 512;
  const auto screen = unpack_bits(d, place, 72 * 720);
  return plain(screen, 0, 576, 720, colour(0, 0, 0), colour(255, 255, 255));
}

bool has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

struct Finder {
  Data d;
  const FileAbout& about;
  std::vector<PictureKind>& to;
  std::string extension;
  void add(const char* name, bool sure, std::function<Picture()> draw) const {
    to.push_back({name, sure, std::move(draw)});
  }
  [[nodiscard]] bool named(std::string_view list) const {
    return !extension.empty() && has(list, " " + extension + " ");
  }

  void commodore() const {
    const auto size = d.size(), address = std::size_t{le16(d, 0)};
    const auto file = d;
    if (size >= 10001 && size <= 10018 && address == 0x6000) {
      add("Koala picture", true, [file] { return c64(file, 2, 8002, 9002, 10002); });
    } else if (size == 10018 && address == 0x2000) {
      add("Advanced Art Studio picture", true, [file] { return c64(file, 2, 8002, 9018, 9003); });
    } else if (size == 10051 && address == 0x5800) {
      add("Drazpaint picture", true, [file] { return c64(file, 2050, 1026, 2, 10050); });
    } else if ((size == 9009 || size == 9002 || size == 9003) && address == 0x2000) {
      add("Art Studio picture", true, [file] { return c64(file, 2, 8002, 0, 0); });
    } else if (size == 9218 && address == 0x2000) {
      add("Hi-Eddi hires picture", true, [file] { return c64(file, 2, 8194, 0, 0); });
    } else if (size >= 9026 && size <= 9218 && address == 0x5C00) {
      add("Doodle picture", true, [file] { return c64(file, 1026, 2, 0, 0); });
    } else if (size == 8002 || size == 8194) {
      add("Hi-res screen", address % 0x2000 == 0, [file] { return c64(file, 2, file.size(), 0, 0); });
    }
  }
  void apple_two() const {
    const auto file = d;
    const bool screen = has(about.kind, "A$2000") || has(about.kind, "A$4000");
    if (d.size() >= 8184 && d.size() <= 8192) {
      add("Hi-res screen", screen, [file] { return apple(file); });
    } else if (d.size() == 16384 && named(" DHGR DHR A2FC ")) {
      add("Double hi-res picture", true, [file] { return apple_double_colour(file); });
    } else if (d.size() >= 16376 && d.size() <= 16384) {
      add("Double hi-res screen", screen, [file] { return apple_double(file); });
    }
  }
  void st() const {
    const auto file = d;
    if (named(" TNY TN1 TN2 TN3 ") && d.size() > 40) {
      add("Tiny picture", true, [file] { return atari_tiny(file); });
    }
    const auto mode = be32(d, 0) >> 16;
    if (d.size() >= 32034 && d.size() <= 32066 && mode <= 2) {
      add("Degas picture", named(" PI1 PI2 PI3 "),
          [file, mode] { return atari_st(file, static_cast<int>(mode), 2, 34, false); });
    } else if (d.size() > 40 && (mode & 0x7FFF) <= 2 && (mode & 0x8000) != 0 && named(" PC1 PC2 PC3 ")) {
      add("Degas picture, packed", true,
          [file, mode] { return atari_st(file, static_cast<int>(mode & 3), 2, 34, true); });
    } else if (d.size() == 32128 && mode == 0 && (be32(d, 0) & 0xFFFF) <= 2) {
      add("NEOchrome picture", true,
          [file] { return atari_st(file, static_cast<int>(be32(file, 0) & 3), 4, 128, false); });
    }
  }
  void msx() const {
    const auto file = d;
    const bool saved = d.size() > 7 && d[0] == 0xFE; // BSAVE's header
    const std::size_t start = saved ? 7 : 0, size = d.size() - start;
    const bool screen = saved && le16(d, 1) == 0; // of the video memory, from its start
    if (named(" SC2 GRP SC4 ") || (screen && size >= 0x3780 && size <= 0x4000)) {
      add("Screen 2", true, [file, start] { return msx2(file, start); });
    }
    if (named(" SC5 GE5 SR5 ") || (screen && size >= 27000 && size <= 0x8000)) {
      add("Screen 5", !named(" SC6 SR6 "), [file, start] { return v9938(file, start, 5); });
    }
    if (named(" SC6 SR6 ") || (screen && size >= 27000 && size <= 0x8000)) {
      add("Screen 6", named(" SC6 SR6 "), [file, start] { return v9938(file, start, 6); });
    }
    if (named(" SC8 GE8 SR8 ") || (screen && size > 54000)) {
      add("Screen 8", !named(" SC7 GE7 SR7 "), [file, start] { return v9938(file, start, 8); });
    }
    if (named(" SC7 GE7 SR7 ") || (screen && size > 54000)) {
      add("Screen 7", named(" SC7 GE7 SR7 "), [file, start] { return v9938(file, start, 7); });
    }
  }
  void acorn() const {
    const auto file = d;
    const auto mode = [&](int n, const char* name, bool sure) { add(name, sure, [file, n] { return bbc(file, n); }); };
    if (d.size() == 20480) {
      const bool there = has(about.kind, "3000");
      mode(1, "Mode 1 screen", there);
      mode(2, "Mode 2 screen", false);
      mode(0, "Mode 0 screen", false);
    } else if (d.size() == 10240) {
      const bool there = has(about.kind, "5800");
      mode(5, "Mode 5 screen", there);
      mode(4, "Mode 4 screen", false);
    }
  }
};

} // namespace

std::vector<PictureKind> pictures(Data file, const FileAbout& a) {
  std::vector<PictureKind> out;
  add_picture_files(out, file, a);
  constexpr std::size_t kHeader = 69; // of a +3DOS or AMSDOS file, as far as it is looked at
  if (!out.empty() || file.size() < kHeader) {
    return out;
  }
  // +3DOS and AMSDOS files have a header of their own first
  auto d = file;
  const bool plus3 = std::equal(d.begin(), d.begin() + 9, "PLUS3DOS\x1A");
  const auto sum = std::accumulate(d.begin(), d.begin() + 67, 0u);
  const bool amsdos = !plus3 && sum != 0 && le16(d, 67) == (sum & 0xFFFF);
  if (plus3 || amsdos) {
    d = d.subspan(128);
  }
  const Finder find{d, a, out, [&] {
                      const auto dot = a.name.rfind('.');
                      auto s = dot == std::string::npos ? std::string{} : a.name.substr(dot + 1);
                      for (auto& c : s) {
                        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
                      }
                      return s;
                    }()};
  const auto system = [&](std::string_view part) { return has(a.system, part); };
  const bool screen = has(a.kind, "SCREEN$") || has(a.kind, "16384");
  if (system("Commodore") || a.for_machine("c64") || a.kind.starts_with("PRG")) {
    find.commodore();
    return out;
  }
  if (find.named(" GR8 ") && d.size() == 7680) {
    find.add("Graphics 8 screen", true, [d] { return atari(d, false); });
    return out;
  }
  if (find.named(" MIC ") && (d.size() == 7680 || d.size() == 7684)) {
    find.add("Graphics 15 screen", d.size() == 7684, [d] { return atari(d, true); });
    return out;
  }
  if (find.named(" GR9 ") && d.size() == 7680) {
    find.add("Graphics 9 screen", true, [d] { return atari_gr9(d); });
    return out;
  }
  if (find.named(" DHGR DHR A2FC ") && d.size() == 16384) {
    find.add("Double hi-res picture", true, [d] { return apple_double_colour(d); });
    return out;
  }
  if (system("Apple DOS") || system("ProDOS")) {
    find.apple_two();
    return out;
  }
  if (system("Acorn") || system("ADFS")) {
    find.acorn();
    return out;
  }
  if (system("Atari DOS") || system("SpartaDOS")) {
    if (d.size() == 7680 || d.size() == 7684) {
      find.add("Graphics 15 screen", d.size() == 7684, [d] { return atari(d, true); });
      find.add("Graphics 8 screen", false, [d] { return atari(d, false); });
    }
    return out;
  }
  if (system("Macintosh")) {
    if (has(a.kind, "PNTG")) {
      find.add("MacPaint picture", true, [d] { return mac_paint(d, 0); });
    }
    return out;
  }
  if (has(a.kind, "SAM SCREEN$") || (a.for_machine("samcoupe") && !a.for_machine("zxspectrum"))) {
    if (d.size() >= 24576 && d.size() <= 24700) {
      const bool sure = has(a.kind, "SCREEN$");
      find.add("Mode 4 screen", sure, [d] { return sam(d, 4); });
      find.add("Mode 3 screen", false, [d] { return sam(d, 3); });
      return out;
    }
    if (d.size() >= 14336 && d.size() <= 14400) {
      find.add("Mode 2 screen", has(a.kind, "SCREEN$"), [d] { return sam(d, 2); });
      return out;
    }
  }
  if (amsdos || system("CPC") || system("AMSDOS")) {
    if (d.size() >= 16336 && d.size() <= 16512) {
      const bool sure = find.named(" SCR ") || has(a.kind, "&C000");
      find.add("Mode 0 screen", sure, [d] { return amstrad(d, 0); });
      find.add("Mode 1 screen", false, [d] { return amstrad(d, 1); });
      find.add("Mode 2 screen", false, [d] { return amstrad(d, 2); });
    }
    return out;
  }
  if (a.for_machine("oric")) {
    if (d.size() >= 8000 && d.size() <= 8192) {
      find.add("Hires screen", has(a.kind, "A000"), [d] { return oric(d); });
    }
    return out;
  }
  if (d.size() == 6912 || d.size() == 6913 || d.size() == 6976 || (screen && d.size() == 6144)) {
    find.add("Spectrum screen", true, [d] { return spectrum(d); });
    return out;
  }
  // a +D's snapshot of a 48K has the screen first; one of a 128K has the paging, then the banks: 5 or 7 is shown
  if (a.kind == "48K snapshot" && d.size() == 49152) {
    find.add("Spectrum screen", true, [d] { return spectrum(d.first(6912)); });
    return out;
  }
  if (a.kind == "128K snapshot" && d.size() == 131073) {
    const std::size_t bank = (d[0] & 8) != 0 ? 7 : 5;
    find.add("Spectrum screen", true, [d, bank] { return spectrum(d.subspan(1 + bank * 16384, 6912)); });
    return out;
  }
  if (d.size() == 12288 && (screen || find.named(" SCR "))) {
    find.add("Timex screen, colours for each line", true, [d] { return timex(d, false); });
    find.add("Timex screen, 512 across", false, [d] { return timex(d, true); });
    return out;
  }
  find.st();
  if (out.empty()) {
    find.msx();
  }
  if (out.empty() && d[0] == 0xFD && d.size() >= 16384 + 7 && d.size() <= 16384 + 8) { // the PC's BSAVE
    find.add("CGA screen, four colours", true, [d] { return cga(d, 7, true); });
    find.add("CGA screen, two colours", false, [d] { return cga(d, 7, false); });
  }
  if (out.empty() && find.named(" MAC ") && d.size() > 700) {
    find.add("MacPaint picture", true, [d] { return mac_paint(d, d[0] == 0 && d[1] > 0 && d[1] < 64 ? 128 : 0); });
  }
  return out;
}

std::vector<std::uint8_t> png_file(const Picture& p) {
  std::vector<std::uint8_t> raw;
  raw.reserve(static_cast<std::size_t>(p.height) * (static_cast<std::size_t>(p.width) * 4 + 1));
  for (std::size_t i = 0; i < p.rgba.size(); ++i) {
    if (i % static_cast<std::size_t>(p.width) == 0) {
      raw.push_back(0);
    }
    for (int shift = 0; shift < 32; shift += 8) {
      raw.push_back(static_cast<std::uint8_t>(p.rgba[i] >> shift));
    }
  }
  const auto packed = zlib_deflate(raw);
  if (!packed) {
    throw std::runtime_error("the picture can't be packed");
  }
  std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  const auto word = [](std::vector<std::uint8_t>& to, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) {
      to.push_back(static_cast<std::uint8_t>(v >> shift));
    }
  };
  const auto chunk = [&](std::string_view name, Data contents) {
    word(out, static_cast<std::uint32_t>(contents.size()));
    const auto start = static_cast<std::ptrdiff_t>(out.size());
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), contents.begin(), contents.end());
    std::uint32_t check = 0xFFFFFFFF;
    for (auto it = out.begin() + start; it != out.end(); ++it) {
      check ^= *it;
      for (int i = 0; i < 8; ++i) {
        check = check >> 1 ^ ((check & 1) != 0 ? 0xEDB88320u : 0u);
      }
    }
    word(out, ~check);
  };
  std::vector<std::uint8_t> header;
  word(header, static_cast<std::uint32_t>(p.width));
  word(header, static_cast<std::uint32_t>(p.height));
  header.insert(header.end(), {8, 6, 0, 0, 0});
  chunk("IHDR", header);
  chunk("IDAT", *packed);
  chunk("IEND", {});
  return out;
}

} // namespace vitrine::media
