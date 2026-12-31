// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/preview/picture_files.h"

#include "common/compress.h"
#include "devices/storage/memory_card/psx/psx_card.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>
#include <string>

namespace vitrine::media {
namespace {

using Data = std::span<const std::uint8_t>;

bool starts(Data d, std::string_view text, std::size_t at = 0) {
  return d.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; });
}

using Palette = std::vector<std::uint32_t>;
std::uint32_t of(const Palette& p, int n) {
  return n >= 0 && static_cast<std::size_t>(n) < p.size() ? p[static_cast<std::size_t>(n)] : colour(0, 0, 0);
}

Picture png(Data file) {
  const Bytes0 d(file);
  const auto width = d.big32(16), height = d.big32(20);
  const int bits = d[24], kind = d[25];
  const bool interlaced = d[28] == 1;
  auto out = blank_picture(width, height);
  Palette palette;
  std::vector<std::uint8_t> packed;
  for (std::size_t at = 8; at + 12 <= file.size();) {
    const auto size = static_cast<std::size_t>(d.big32(at));
    if (size > file.size() - at - 12) {
      break;
    }
    if (starts(file, "PLTE", at + 4)) {
      for (std::size_t i = 0; i + 3 <= size; i += 3) {
        palette.push_back(colour(d[at + 8 + i], d[at + 9 + i], d[at + 10 + i]));
      }
    } else if (starts(file, "tRNS", at + 4) && kind == 3) {
      for (std::size_t i = 0; i < std::min(size, palette.size()); ++i) {
        palette[i] = (palette[i] & 0xFFFFFFu) | static_cast<std::uint32_t>(d[at + 8 + i]) << 24;
      }
    } else if (starts(file, "IDAT", at + 4)) {
      const auto part = file.subspan(at + 8, size);
      packed.insert(packed.end(), part.begin(), part.end());
    }
    at += size + 12;
  }
  const int channels = kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 1;
  if ((bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16) || (channels > 1 && bits < 8)) {
    throw std::runtime_error("it is a PNG of an unknown kind");
  }
  struct Pass {
    int x, y, across, down;
  };
  static constexpr std::array<Pass, 7> kPasses = {
      {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}}};
  static constexpr std::array<Pass, 1> kWhole = {{{0, 0, 1, 1}}};
  const auto passes = interlaced ? std::span<const Pass>(kPasses) : std::span<const Pass>(kWhole);
  const auto line_size = [&](int pixels) {
    return (static_cast<std::size_t>(pixels) * static_cast<std::size_t>(bits * channels) + 7) / 8;
  };
  std::size_t whole = 0; // how much there has to be: what says it is more isn't believed
  for (const auto& p : passes) {
    const int w = (out.width - p.x + p.across - 1) / p.across, h = (out.height - p.y + p.down - 1) / p.down;
    whole += w > 0 && h > 0 ? static_cast<std::size_t>(h) * (line_size(w) + 1) : 0;
  }
  std::vector<std::uint8_t> raw(whole);
  if (!zlib_inflate_into(packed, raw)) {
    throw std::runtime_error("the PNG is damaged");
  }
  const auto step = std::max<std::size_t>(1, static_cast<std::size_t>(bits * channels) / 8);
  std::size_t at = 0;
  for (const auto& p : passes) {
    const int w = (out.width - p.x + p.across - 1) / p.across, h = (out.height - p.y + p.down - 1) / p.down;
    if (w <= 0 || h <= 0) {
      continue;
    }
    const auto size = line_size(w);
    std::vector<std::uint8_t> above(size), line(size);
    for (int row = 0; row < h; ++row) {
      const int filter = raw[at++];
      for (std::size_t i = 0; i < size; ++i) {
        const int left = i >= step ? line[i - step] : 0, up = above[i], corner = i >= step ? above[i - step] : 0;
        int guess = 0;
        if (filter == 1) {
          guess = left;
        } else if (filter == 2) {
          guess = up;
        } else if (filter == 3) {
          guess = (left + up) / 2;
        } else if (filter == 4) {
          const int a = std::abs(up - corner), b = std::abs(left - corner), c = std::abs(left + up - 2 * corner);
          guess = a <= b && a <= c ? left : b <= c ? up : corner;
        }
        line[i] = static_cast<std::uint8_t>(raw[at + i] + guess);
      }
      at += size;
      for (int x = 0; x < w; ++x) {
        const auto sample = [&](int channel) -> int {
          const auto n =
              static_cast<std::size_t>(x) * static_cast<std::size_t>(channels) + static_cast<std::size_t>(channel);
          if (bits >= 8) {
            return line[n * static_cast<std::size_t>(bits / 8)];
          }
          const auto per = static_cast<std::size_t>(8 / bits);
          return line[n / per] >> (8 - bits - static_cast<int>(n % per) * bits) & ((1 << bits) - 1);
        };
        std::uint32_t c = 0;
        if (kind == 3) {
          c = of(palette, sample(0));
        } else if (channels >= 3) {
          c = colour(sample(0), sample(1), sample(2));
        } else {
          const int grey = bits < 8 ? sample(0) * 255 / ((1 << bits) - 1) : sample(0);
          c = colour(grey, grey, grey);
        }
        if (channels == 2 || channels == 4) {
          c = (c & 0xFFFFFFu) | static_cast<std::uint32_t>(sample(channels - 1)) << 24;
        }
        put(out, p.x + x * p.across, p.y + row * p.down, c);
      }
      std::swap(line, above);
    }
  }
  return out;
}

Picture gif(Data file) { // the first picture of it
  const Bytes0 d(file);
  auto out = blank_picture(d.little(6), d.little(8));
  const auto read_palette = [&](std::size_t& at, int flags) {
    Palette p;
    for (int i = 0; i < 2 << (flags & 7); ++i, at += 3) {
      p.push_back(colour(d[at], d[at + 1], d[at + 2]));
    }
    return p;
  };
  std::size_t at = 13;
  Palette palette = (d[10] & 0x80) != 0 ? read_palette(at, d[10]) : Palette{};
  int clear = -1; // the colour that isn't drawn
  while (at < file.size() && d[at] != 0x2C) {
    if (d[at] != 0x21) {
      throw std::runtime_error("the GIF is damaged");
    }
    if (d[at + 1] == 0xF9 && (d[at + 3] & 1) != 0) {
      clear = d[at + 6];
    }
    for (at += 2; d[at] != 0; at += static_cast<std::size_t>(d[at]) + 1) {
    }
    ++at;
  }
  const int left = d.little(at + 1), top = d.little(at + 3), width = d.little(at + 5), height = d.little(at + 7);
  const int flags = d[at + 9];
  at += 10;
  if ((flags & 0x80) != 0) {
    palette = read_palette(at, flags);
  }
  const int first = d[at++];
  if (first < 1 || first > 11 || width == 0) {
    throw std::runtime_error("the GIF is damaged");
  }
  std::vector<std::uint8_t> codes;
  for (; d[at] != 0; at += static_cast<std::size_t>(d[at]) + 1) {
    const auto part =
        d.from(at + 1).first(std::min<std::size_t>(static_cast<std::size_t>(d[at]), d.from(at + 1).size()));
    codes.insert(codes.end(), part.begin(), part.end());
  }
  std::array<std::int16_t, 4096> before = {};
  std::array<std::uint8_t, 4096> last = {};
  const int reset = 1 << first, end = reset + 1;
  int bits = first + 1, next = end + 1, previous = -1, x = 0, y = 0, pass = 0;
  std::uint8_t start = 0; // the first of what `previous` stands for
  const bool interlaced = (flags & 0x40) != 0;
  const auto draw = [&](std::uint8_t c) {
    if (y < height && left + x < out.width && top + y < out.height && c != clear) {
      put(out, left + x, top + y, of(palette, c));
    }
    if (++x == width) {
      x = 0;
      y += !interlaced ? 1 : pass == 0 ? 8 : 16 >> pass;
      while (interlaced && y >= height && pass < 3) {
        ++pass;
        y = 8 >> pass;
      }
    }
  };
  std::vector<std::uint8_t> stack;
  for (std::size_t place = 0; place + static_cast<std::size_t>(bits) <= codes.size() * 8 && y < height;) {
    int code = 0;
    for (int i = 0; i < bits; ++i, ++place) {
      code |= (codes[place / 8] >> (place % 8) & 1) << i;
    }
    if (code == end) {
      break;
    }
    if (code == reset) {
      bits = first + 1;
      next = end + 1;
      previous = -1;
      continue;
    }
    if (code > next || (code == next && previous < 0)) {
      break; // damaged: what came before it stands
    }
    stack.clear();
    int c = code;
    if (code == next) {
      stack.push_back(start);
      c = previous;
    }
    for (; c > end; c = before[static_cast<std::size_t>(c)]) {
      stack.push_back(last[static_cast<std::size_t>(c)]);
    }
    start = static_cast<std::uint8_t>(c);
    stack.push_back(start);
    for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
      draw(*it);
    }
    if (previous >= 0 && next < 4096) {
      before[static_cast<std::size_t>(next)] = static_cast<std::int16_t>(previous);
      last[static_cast<std::size_t>(next)] = start;
      ++next;
      if (next == 1 << bits && bits < 12) {
        ++bits;
      }
    }
    previous = code;
  }
  return out;
}

Picture bmp(Data file) {
  const Bytes0 d(file);
  const auto pixels = static_cast<std::size_t>(d.little32(10)), header = static_cast<std::size_t>(d.little32(14));
  const bool old = header == 12;
  const auto width = old ? d.little(18) : static_cast<std::int32_t>(static_cast<std::uint32_t>(d.little32(18)));
  const auto tall = old ? d.little(20) : static_cast<std::int32_t>(static_cast<std::uint32_t>(d.little32(22)));
  const int bits = old ? d.little(24) : d.little(28);
  const auto packing = old ? 0 : d.little32(30);
  auto out = blank_picture(width, std::abs(static_cast<std::int64_t>(tall)));
  if ((packing != 0 && packing != 1 && packing != 2 && packing != 3) ||
      (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32)) {
    throw std::runtime_error("it is a BMP of an unknown kind");
  }
  Palette palette;
  if (bits <= 8) {
    const std::size_t each = old ? 3 : 4;
    for (std::size_t i = 0; i < std::size_t{1} << bits; ++i) {
      const auto at = 14 + header + i * each;
      palette.push_back(colour(d[at + 2], d[at + 1], d[at]));
    }
  }
  const auto row_of = [&](int y) { return tall < 0 ? y : out.height - 1 - y; };
  if (packing == 1 || packing == 2) { // runs
    int x = 0, y = 0;
    const auto draw = [&](int c) {
      if (x < out.width && y < out.height) {
        put(out, x, row_of(y), of(palette, c));
      }
      ++x;
    };
    for (auto at = pixels; at + 1 < file.size() && y < out.height;) {
      const int count = d[at], what = d[at + 1];
      at += 2;
      if (count > 0) {
        for (int i = 0; i < count; ++i) {
          draw(packing == 1 ? what : i % 2 == 0 ? what >> 4 : what & 15);
        }
      } else if (what == 0) {
        x = 0;
        ++y;
      } else if (what == 1) {
        break;
      } else if (what == 2) {
        x += d[at];
        y += d[at + 1];
        at += 2;
      } else {
        for (int i = 0; i < what; ++i) {
          const auto n = static_cast<std::size_t>(i);
          draw(packing == 1 ? d[at + n] : i % 2 == 0 ? d[at + n / 2] >> 4 : d[at + n / 2] & 15);
        }
        const auto used = static_cast<std::size_t>(packing == 1 ? what : (what + 1) / 2);
        at += used + used % 2;
      }
    }
    return out;
  }
  const auto stride = (static_cast<std::size_t>(out.width) * static_cast<std::size_t>(bits) + 31) / 32 * 4;
  const bool six = packing == 3 && d.little32(58) == 0x7E0; // green has six bits
  for (int y = 0; y < out.height; ++y) {
    const auto line = pixels + static_cast<std::size_t>(y) * stride;
    for (int x = 0; x < out.width; ++x) {
      const auto n = static_cast<std::size_t>(x);
      std::uint32_t c = 0;
      if (bits <= 8) {
        const auto per = static_cast<std::size_t>(8 / bits);
        c = of(palette, d[line + n / per] >> (8 - bits - static_cast<int>(n % per) * bits) & ((1 << bits) - 1));
      } else if (bits == 16) {
        const int v = d.little(line + n * 2);
        c = six ? colour((v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31)
                : colour((v >> 10 & 31) * 255 / 31, (v >> 5 & 31) * 255 / 31, (v & 31) * 255 / 31);
      } else {
        const auto at = line + n * static_cast<std::size_t>(bits / 8);
        c = colour(d[at + 2], d[at + 1], d[at]);
      }
      put(out, x, row_of(y), c);
    }
  }
  return out;
}

Picture pcx(Data file) {
  const Bytes0 d(file);
  const int bits = d[3], planes = d[65];
  auto out = blank_picture(d.little(8) - d.little(4) + 1, d.little(10) - d.little(6) + 1);
  const auto line_size = static_cast<std::size_t>(d.little(66));
  if (planes < 1 || planes > 4 || (bits != 1 && bits != 2 && bits != 4 && bits != 8) || line_size == 0) {
    throw std::runtime_error("it is a PCX of an unknown kind");
  }
  Palette palette;
  const auto end = file.size() >= 769 ? file.size() - 769 : 0;
  if (bits == 8 && planes == 1 && end > 128 && d[end] == 12) {
    for (std::size_t i = 0; i < 256; ++i) {
      palette.push_back(colour(d[end + 1 + i * 3], d[end + 2 + i * 3], d[end + 3 + i * 3]));
    }
  } else if (bits * planes == 1) {
    palette = {colour(0, 0, 0), colour(255, 255, 255)};
  } else if (bits == 8 && planes == 1) {
    for (int i = 0; i < 256; ++i) {
      palette.push_back(colour(i, i, i));
    }
  } else {
    for (std::size_t i = 0; i < 16; ++i) {
      palette.push_back(colour(d[16 + i * 3], d[17 + i * 3], d[18 + i * 3]));
    }
  }
  std::vector<std::uint8_t> line(line_size * static_cast<std::size_t>(planes));
  std::size_t at = 128;
  int left = 0, value = 0;
  for (int y = 0; y < out.height && at < file.size(); ++y) {
    for (auto& b : line) {
      if (left == 0) {
        value = d[at++];
        left = 1;
        if (d[2] == 1 && value >= 0xC0) {
          left = value & 0x3F;
          value = d[at++];
        }
      }
      b = static_cast<std::uint8_t>(value);
      left = std::max(0, left - 1);
    }
    for (int x = 0; x < out.width; ++x) {
      const auto n = static_cast<std::size_t>(x);
      const auto per = static_cast<std::size_t>(8 / bits);
      const auto sample = [&](int plane) {
        const auto i = static_cast<std::size_t>(plane) * line_size + n / per;
        return n / per < line_size ? line[i] >> (8 - bits - static_cast<int>(n % per) * bits) & ((1 << bits) - 1) : 0;
      };
      if (bits == 8 && planes >= 3) {
        put(out, x, y, colour(sample(0), sample(1), sample(2)));
      } else {
        int index = 0;
        for (int p = 0; p < planes; ++p) {
          index |= sample(p) << (p * bits);
        }
        put(out, x, y, of(palette, index));
      }
    }
  }
  return out;
}

Picture tga(Data file) {
  const Bytes0 d(file);
  const int kind = d[2], bits = d[16];
  auto out = blank_picture(d.little(12), d.little(14));
  const auto each = static_cast<std::size_t>(bits / 8);
  auto at = 18 + static_cast<std::size_t>(d[0]);
  const auto read = [&](std::size_t place, int its_bits) {
    if (its_bits == 8) {
      return colour(d[place], d[place], d[place]);
    }
    if (its_bits < 24) {
      const int v = d.little(place);
      return colour((v >> 10 & 31) * 255 / 31, (v >> 5 & 31) * 255 / 31, (v & 31) * 255 / 31);
    }
    return colour(d[place + 2], d[place + 1], d[place]);
  };
  Palette palette;
  if (d[1] == 1) {
    const int its_bits = d[7];
    for (int i = 0; i < d.little(5); ++i, at += static_cast<std::size_t>(its_bits + 7) / 8) {
      palette.push_back(read(at, its_bits));
    }
  }
  const auto pixels = static_cast<std::int64_t>(out.width) * out.height;
  int left = 0;
  bool same = false;
  std::uint32_t c = 0;
  for (std::int64_t n = 0; n < pixels && at < file.size(); ++n) {
    if (kind >= 8 && left == 0) {
      left = (d[at] & 0x7F) + 1;
      same = (d[at++] & 0x80) != 0;
      c = (kind & 7) == 1 ? of(palette, d[at]) : read(at, bits);
      at += same ? each : 0;
    }
    if (kind < 8 || !same) {
      c = (kind & 7) == 1 ? of(palette, d[at]) : read(at, bits);
      at += each;
    }
    left = std::max(0, left - 1);
    const int x = static_cast<int>(n % out.width), y = static_cast<int>(n / out.width);
    put(out, x, (d[17] & 0x20) != 0 ? y : out.height - 1 - y, c);
  }
  return out;
}

// The Amiga's, and Deluxe Paint's on the PC (PBM).
Picture ilbm(Data file) {
  const Bytes0 d(file);
  const bool chunky = starts(file, "PBM ", 8);
  std::size_t header = 0, body = 0;
  std::int64_t mode = 0;
  Palette palette;
  for (std::size_t at = 12; at + 8 <= file.size() && body == 0;) {
    const auto size = static_cast<std::size_t>(d.big32(at + 4));
    if (starts(file, "BMHD", at)) {
      header = at + 8;
    } else if (starts(file, "CMAP", at)) {
      for (std::size_t i = 0; i + 3 <= std::min<std::size_t>(size, 768); i += 3) {
        palette.push_back(colour(d[at + 8 + i], d[at + 9 + i], d[at + 10 + i]));
      }
    } else if (starts(file, "CAMG", at)) {
      mode = d.big32(at + 8);
    } else if (starts(file, "BODY", at)) {
      body = at + 8;
    }
    at += 8 + size + size % 2;
  }
  if (header == 0 || body == 0) {
    throw std::runtime_error("there is no picture in it");
  }
  const int planes = d[header + 8], packing = d[header + 10];
  const bool masked = d[header + 9] == 1;
  const bool hires = (mode & 0x8000) != 0, laced = (mode & 4) != 0;
  auto out = blank_picture(d.big(header), d.big(header + 2), hires == laced ? 1 : hires ? 0.5 : 2);
  if (planes < 1 || (planes > 8 && planes != 24) || packing > 1) {
    throw std::runtime_error("it is an ILBM of an unknown kind");
  }
  if (chunky) {
    out.shape = 1;
  }
  const bool ham = (mode & 0x800) != 0 && (planes == 6 || planes == 8);
  // the older palettes have only their high four bits
  if (std::ranges::all_of(palette, [](auto c) { return (c & 0x0F0F0F) == 0; })) {
    for (auto& c : palette) {
      c |= (c & 0xF0F0F0) >> 4;
    }
  }
  if (planes == 6 && !ham && palette.size() <= 32) { // half-brite: the same again, darker
    palette.resize(32, colour(0, 0, 0));
    for (std::size_t i = 0; i < 32; ++i) {
      palette.push_back((palette[i] >> 1 & 0x7F7F7F) | 0xFF000000u);
    }
  }
  const auto row = (static_cast<std::size_t>(out.width) + 15) / 16 * 2;
  const auto line_size = chunky ? static_cast<std::size_t>(out.width + out.width % 2)
                                : row * static_cast<std::size_t>(planes + (masked ? 1 : 0));
  std::vector<std::uint8_t> line;
  for (int y = 0; y < out.height && body < file.size(); ++y) {
    line.clear();
    if (packing == 1) {
      for (std::size_t done = 0; done < line_size; done += chunky ? line_size : row) {
        const auto part = unpack_bits(d, body, chunky ? line_size : row);
        line.insert(line.end(), part.begin(), part.end());
      }
    } else {
      const auto rest = d.from(body);
      line.assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(std::min(rest.size(), line_size)));
      line.resize(line_size);
      body += line_size;
    }
    std::uint32_t held = of(palette, 0);
    for (int x = 0; x < out.width; ++x) {
      const auto n = static_cast<std::size_t>(x);
      if (chunky) {
        put(out, x, y, of(palette, line[n]));
        continue;
      }
      std::uint32_t v = 0;
      for (int p = 0; p < planes; ++p) {
        v |= (static_cast<std::uint32_t>(line[static_cast<std::size_t>(p) * row + n / 8]) >> (7 - n % 8) & 1) << p;
      }
      if (planes == 24) {
        put(out, x, y, v | 0xFF000000u);
      } else if (ham) {
        const int kept = planes - 2;
        const auto low = v & ((1u << kept) - 1);
        const auto level = planes == 6 ? low * 17 : low << 2 | low >> 4;
        const auto which = v >> kept;
        if (which == 0) {
          held = of(palette, static_cast<int>(low));
        } else {
          const int shift = which == 1 ? 16 : which == 2 ? 0 : 8; // blue, red, green
          held = (held & ~(0xFFu << shift)) | level << shift;
        }
        put(out, x, y, held);
      } else {
        put(out, x, y, of(palette, static_cast<int>(v)));
      }
    }
  }
  return out;
}

} // namespace

Picture blank_picture(std::int64_t width, std::int64_t height, double shape) {
  if (width <= 0 || height <= 0 || width > 20'000 || height > 20'000 || width * height > 40'000'000) {
    throw std::runtime_error("no picture is of the size it says");
  }
  Picture p;
  p.width = static_cast<int>(width);
  p.height = static_cast<int>(height);
  p.shape = shape;
  p.rgba.assign(static_cast<std::size_t>(width * height), colour(0, 0, 0));
  return p;
}

std::vector<std::uint8_t> unpack_bits(const Bytes0& d, std::size_t& at, std::size_t size) {
  std::vector<std::uint8_t> out;
  out.reserve(size);
  while (out.size() < size && at < d.size()) {
    const int code = d[at++];
    if (code < 128) {
      for (int i = 0; i <= code && out.size() < size; ++i) {
        out.push_back(static_cast<std::uint8_t>(d[at++]));
      }
    } else if (code > 128) {
      const auto value = static_cast<std::uint8_t>(d[at++]);
      out.insert(out.end(), std::min<std::size_t>(static_cast<std::size_t>(257 - code), size - out.size()), value);
    }
  }
  out.resize(size);
  return out;
}

// The icon of a PlayStation save: 16 by 16 dots of 16 colours, one to three of them that take turns, here side by side.
Picture psx_icon(Data d) {
  constexpr int kSide = 16;
  constexpr std::size_t kPalette = 0x60, kIcon = 0x80;
  const int count = std::clamp(d[2] & 0x0F, 1, 3);
  Picture p;
  p.width = kSide * count;
  p.height = kSide;
  p.rgba.resize(static_cast<std::size_t>(p.width * p.height));
  for (int y = 0; y < kSide; ++y) {
    for (int x = 0; x < p.width; ++x) {
      const auto at = kIcon + static_cast<std::size_t>(x / kSide * kSide * kSide / 2 + y * kSide / 2 + x % kSide / 2);
      const auto colour = (d[at] >> (x % 2 * 4)) & 0x0F;
      const auto from = kPalette + static_cast<std::size_t>(colour) * 2;
      const std::uint32_t c = d[from] | static_cast<std::uint32_t>(d[from + 1]) << 8;
      const auto part = [c](int shift) {
        const std::uint32_t five = c >> shift & 0x1F;
        return five << 3 | five >> 2;
      };
      p.rgba[static_cast<std::size_t>(y * p.width + x)] = 0xFF000000u | part(10) << 16 | part(5) << 8 | part(0);
    }
  }
  return p;
}

void add_picture_files(std::vector<PictureKind>& to, Data d, const FileAbout& about) {
  const Bytes0 b(d);
  if (devices::psx_card_file(d, d.size()) == devices::PsxCardFile::Save) {
    to.push_back({"Save's icon", true, [d] { return psx_icon(d); }});
    return;
  }
  if (starts(d, "\x89PNG\r\n\x1A\n") && starts(d, "IHDR", 12)) {
    to.push_back({"PNG picture", true, [d] { return png(d); }});
  } else if (starts(d, "GIF8")) {
    to.push_back({"GIF picture", true, [d] { return gif(d); }});
  } else if (starts(d, "BM") && d.size() > 30 && b.little32(10) < std::ssize(d) &&
             (b.little32(14) == 12 || (b.little32(14) >= 40 && b.little32(14) <= 124))) {
    to.push_back({"BMP picture", true, [d] { return bmp(d); }});
  } else if (starts(d, "FORM") && (starts(d, "ILBM", 8) || starts(d, "PBM ", 8))) {
    to.push_back({starts(d, "PBM ", 8) ? "PBM picture" : "ILBM picture", true, [d] { return ilbm(d); }});
  } else if (d.size() > 128 && b[0] == 10 && b[1] <= 5 && b[2] <= 1 && b[64] == 0 && b[65] >= 1 && b[65] <= 4 &&
             b.little(8) > b.little(4) && b.little(10) > b.little(6)) {
    to.push_back({"PCX picture", true, [d] { return pcx(d); }});
  } else if (const auto dot = about.name.rfind('.');
             dot != std::string::npos && (about.name.substr(dot) == ".TGA" || about.name.substr(dot) == ".tga") &&
             d.size() > 18 && b[1] <= 1 && ((b[2] & 7) == 1 || (b[2] & 7) == 2 || (b[2] & 7) == 3) &&
             (b[16] == 8 || b[16] == 15 || b[16] == 16 || b[16] == 24 || b[16] == 32)) {
    to.push_back({"TGA picture", true, [d] { return tga(d); }});
  }
}

} // namespace vitrine::media
