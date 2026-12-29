// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/blitter.cpp

#include "cores/neo6502/blitter.h"

#include <algorithm>
#include <cstring>
#include <span>

namespace vitrine::neo6502 {

namespace {

enum Action : std::uint8_t { kCopy, kMasked, kSolid };
enum Format : std::uint8_t { kBytes, kPairs, kBits, kHigh, kLow };

constexpr int kAreaBytes = 12;

struct Area {
  std::uint16_t address = 0;
  std::uint8_t page = 0;
  std::int16_t stride = 0;
  std::uint8_t format = 0;
  std::uint8_t transparent = 0;
  std::uint8_t solid = 0;
  std::uint8_t height = 0;
  std::uint16_t width = 0;
};

struct Place {
  std::span<std::uint8_t> memory;
  int offset = 0;
};

Place place(Memory& memory, int page, int address) {
  Place found;
  switch (page) {
  case 0x00:
    found = {memory.ram, address};
    break;
  case 0x80:
  case 0x81:
    found = {memory.picture, (page - 0x80) << 16 | address};
    break;
  case 0x90:
    found = {memory.objects, address};
    break;
  default:
    return {};
  }
  return found.offset < static_cast<int>(found.memory.size()) ? found : Place{};
}

// All of the rows are in one memory.
bool fits(const Place& at, int stride, int rows, int bytes) {
  if (at.memory.empty()) {
    return false;
  }
  if (rows <= 0 || bytes <= 0) {
    return true;
  }
  const int last = at.offset + (rows - 1) * stride;
  return std::min(at.offset, last) >= 0 && std::max(at.offset, last) + bytes <= static_cast<int>(at.memory.size());
}

Area read_area(const Memory& memory, int at) {
  return {static_cast<std::uint16_t>(memory.word(at)),
          memory.read(at + 2),
          static_cast<std::int16_t>(memory.word(at + 4)),
          memory.read(at + 6),
          memory.read(at + 7),
          memory.read(at + 8),
          memory.read(at + 9),
          static_cast<std::uint16_t>(memory.word(at + 10))};
}

std::uint8_t copy_area(Memory& memory, int action, const Area& source, const Area& target) {
  const int per_byte = source.format == kPairs ? 2 : source.format == kBits ? 8 : 1;
  const int bytes = source.width / per_byte;
  const Place from = place(memory, source.page, source.address);
  const Place to = place(memory, target.page, target.address);
  if (!fits(from, source.stride, source.height, bytes) || !fits(to, target.stride, source.height, bytes * per_byte)) {
    return 1;
  }
  if (action > kSolid) {
    return 0;
  }
  if (source.format > kBits || (target.format != kBytes && target.format != kHigh && target.format != kLow)) {
    return 1;
  }
  const auto put = [&target](std::uint8_t& pixel, int value) {
    switch (target.format) {
    case kHigh:
      pixel = static_cast<std::uint8_t>((pixel & 0x0F) | value << 4);
      break;
    case kLow:
      pixel = static_cast<std::uint8_t>((pixel & 0xF0) | (value & 0x0F));
      break;
    default:
      pixel = static_cast<std::uint8_t>(value);
    }
  };
  // A pair's solid colour is a nibble even where whole bytes are written.
  const int solid = source.format == kPairs ? source.solid & 0x0F : source.solid;
  for (int row = 0; row < source.height; ++row) {
    const std::uint8_t* in = from.memory.data() + from.offset + row * source.stride;
    std::uint8_t* out = to.memory.data() + to.offset + row * target.stride;
    if (action == kCopy && source.format == kBytes && target.format == kBytes) {
      std::memmove(out, in, static_cast<std::size_t>(bytes));
      continue;
    }
    for (int i = 0; i < bytes; ++i, ++in) {
      for (int part = per_byte - 1; part >= 0; --part, ++out) {
        const int value = source.format == kPairs  ? *in >> part * 4 & 0x0F
                          : source.format == kBits ? *in >> part & 1
                                                   : *in;
        if (action == kCopy || value != source.transparent) {
          put(*out, action == kSolid ? solid : value);
        }
      }
    }
  }
  return 0;
}

} // namespace

std::uint8_t blit(Memory& memory, int from_page, int from, int to_page, int to, int size) {
  if (size == 0) {
    return 0;
  }
  const Place source = place(memory, from_page, from);
  const Place target = place(memory, to_page, to);
  if (!fits(source, 0, 1, size) || !fits(target, 0, 1, size)) {
    return 1;
  }
  std::memmove(target.memory.data() + target.offset, source.memory.data() + source.offset,
               static_cast<std::size_t>(size));
  return 0;
}

std::uint8_t blit_area(Memory& memory, int action, int source, int target) {
  if (source > 0x10000 - kAreaBytes || target > 0x10000 - kAreaBytes) {
    return 1;
  }
  return copy_area(memory, action, read_area(memory, source), read_area(memory, target));
}

std::uint8_t blit_image(Memory& memory, int action, int source, int x, int y, int format) {
  if (source > 0x10000 - kAreaBytes) {
    return 1;
  }
  Area image = read_area(memory, source);
  int width = static_cast<std::int16_t>(image.width);
  if (x < 0) {
    // Whole bytes of the image go, so up to seven more pixels than are off the screen.
    const int per_byte = image.format == kPairs ? 2 : image.format == kBits ? 8 : 1;
    if (image.format > kBits) {
      return 1;
    }
    const int off = (-x + per_byte - 1) / per_byte;
    image.address = static_cast<std::uint16_t>(image.address + off);
    width -= off * per_byte;
    x += off * per_byte;
    if (width <= 0) {
      return 0;
    }
  }
  width = std::min(width, kWidth - x);
  if (width <= 0) {
    return 0;
  }
  image.width = static_cast<std::uint16_t>(width);
  int height = image.height;
  if (y < 0) {
    height += y;
    if (height <= 0) {
      return 0;
    }
    image.address = static_cast<std::uint16_t>(image.address - y * image.stride);
    y = 0;
  }
  height = std::min(height, kHeight - y);
  if (height <= 0) {
    return 0;
  }
  image.height = static_cast<std::uint8_t>(height);
  const int offset = y * kWidth + x;
  Area target;
  target.address = static_cast<std::uint16_t>(offset);
  target.page = static_cast<std::uint8_t>(0x80 + (offset >> 16));
  target.stride = kWidth;
  target.format = static_cast<std::uint8_t>(format);
  return copy_area(memory, action, image, target);
}

} // namespace vitrine::neo6502
