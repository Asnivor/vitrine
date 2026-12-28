// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019 Michael Steil
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/video.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/vera/vera.h"

#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::array<int, 16> kIncrements{0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 40, 80, 160, 320, 640};

// The modes of data port 1's address.
constexpr std::uint8_t kLineDraw = 1;
constexpr std::uint8_t kPolygonFill = 2;
constexpr std::uint8_t kAffine = 3;

// The low five bits of an address register's third byte: the increment's number, and whether it is taken away.
int increment_of(std::uint8_t setting) {
  const int step = kIncrements[static_cast<std::size_t>(setting >> 1)];
  return (setting & 1) != 0 ? -step : step;
}

// A step of the line drawer's or the polygon filler's position: 6.9 bits with a sign, times 32 if bit 15 says so.
std::uint32_t position_step(std::uint8_t low, std::uint8_t high) {
  std::uint32_t step = (static_cast<std::uint32_t>(high & 0x7F) << 15) + (static_cast<std::uint32_t>(low) << 7);
  if ((high & 0x40) != 0) {
    step |= 0xFFC00000u;
  }
  return (high & 0x80) != 0 ? step << 5 : step;
}

} // namespace

// In 4-bit mode an address has a half byte too.
void Vera::step_nibble(std::size_t port, bool down) {
  if (fx_.nibble[port]) {
    if (!down) {
      address_[port] += 1;
    }
    fx_.nibble[port] = false;
  } else {
    if (down) {
      address_[port] -= 1;
    }
    fx_.nibble[port] = true;
  }
}

// Moves a data port's address on after an access, and returns where it was.
std::uint32_t Vera::step_address(std::size_t port, bool writing) {
  const std::uint32_t address = address_[port];
  int step = increment_of(increment_[port]);
  if (fx_.nibbles && fx_.nibble_increment[port] && step == 0) {
    step_nibble(port, (increment_[port] & 1) != 0);
  }
  if (port == 1 && fx_.hop && (step == 4 || step == 320)) {
    step = fx_.hop_alignment == (address & 3) ? 1 : step - 1;
  }
  address_[port] += static_cast<std::uint32_t>(step);

  if (port == 1 && fx_.address_mode == kLineDraw) {
    // Along the line by port 1's increment, and across it by port 0's whenever the fraction overflows
    constexpr std::uint32_t kOverflow = 0x10000;
    fx_.x += fx_.x_increment;
    if ((fx_.x & kOverflow) != 0) {
      fx_.x &= ~kOverflow;
      if (fx_.nibbles && fx_.nibble_increment[0]) {
        step_nibble(1, (increment_[0] & 1) != 0);
      }
      address_[1] += static_cast<std::uint32_t>(increment_of(increment_[0]));
    }
  } else if (fx_.address_mode == kPolygonFill && !writing) {
    fx_.x += fx_.x_increment;
    fx_.y += fx_.y_increment;
    fx_.fill_length = static_cast<std::uint16_t>((static_cast<std::int32_t>(fx_.y) >> 16) -
                                                 (static_cast<std::int32_t>(fx_.x) >> 16));
    if (port == 0 && fx_.cache_cycling && !fx_.cache_fill) {
      fx_.cache_index = (fx_.cache_index + 1) & 3;
    }
    if (port == 1) {
      if (fx_.nibbles) {
        address_[1] = address_[0] + (fx_.x >> 17);
        fx_.nibble[1] = ((fx_.x >> 16) & 1) != 0;
      } else {
        address_[1] = address_[0] + (fx_.x >> 16);
      }
    }
  } else if (port == 1 && fx_.address_mode == kAffine && !writing) {
    fx_.x += fx_.x_increment;
    fx_.y += fx_.y_increment;
  }
  address_[0] &= kMemoryBytes - 1;
  address_[1] &= kMemoryBytes - 1;
  return address;
}

// Port 1 looks at the pixel that the position is over, in a map of tiles of 8 by 8 pixels.
void Vera::prefetch_affine() {
  if (fx_.address_mode != kAffine) {
    return;
  }
  auto tile_x = static_cast<int>((fx_.x >> 19) & 0xFF);
  auto tile_y = static_cast<int>((fx_.y >> 19) & 0xFF);
  const std::uint32_t x = (fx_.x >> 16) & 7;
  const std::uint32_t y = (fx_.y >> 16) & 7;
  if (!fx_.affine_clip) {
    tile_x &= fx_.map_size - 1;
    tile_y &= fx_.map_size - 1;
  }
  std::uint32_t tile = 0; // what is outside the map, clipped
  if (tile_x < fx_.map_size && tile_y < fx_.map_size) {
    tile = byte_at(fx_.map_base + static_cast<std::uint32_t>(tile_y * fx_.map_size + tile_x));
  }
  const int half = fx_.nibbles ? 1 : 0;
  address_[1] = (fx_.tile_base + (tile << (6 - half)) + (y << (3 - half)) + (x >> half)) & (kMemoryBytes - 1);
  fx_.nibble[1] = fx_.nibbles && (x & 1) != 0;
  data_[1] = byte_at(address_[1]);
}

void Vera::fill_cache(std::uint8_t value, bool low_nibble) {
  std::uint8_t& byte = fx_.cache[fx_.cache_index];
  if (fx_.nibbles) {
    const int nibble = low_nibble ? value & 0x0F : value >> 4;
    if (fx_.cache_nibble) {
      byte = static_cast<std::uint8_t>((byte & 0xF0) | nibble);
      fx_.cache_index = (fx_.cache_index + 1) & 3;
    } else {
      byte = static_cast<std::uint8_t>((byte & 0x0F) | (nibble << 4));
    }
    fx_.cache_nibble = !fx_.cache_nibble;
    return;
  }
  byte = value;
  if (fx_.cache_increment) {
    fx_.cache_index ^= 1; // within its half
  } else {
    fx_.cache_index = (fx_.cache_index + 1) & 3;
  }
}

std::uint8_t Vera::read_data(std::size_t port) {
  const bool low_nibble = fx_.nibble[port];
  static_cast<void>(step_address(port, false));
  const std::uint8_t value = data_[port];
  if (port == 1 && fx_.address_mode == kAffine) {
    prefetch_affine();
  } else {
    data_[port] = byte_at(address_[port]);
  }
  if (fx_.cache_fill) {
    fill_cache(value, low_nibble);
  }
  return value;
}

std::int32_t Vera::accumulated() const {
  const auto word = [this](std::size_t low) {
    return static_cast<std::int16_t>(fx_.cache[low] | (fx_.cache[low + 1] << 8));
  };
  const auto product = static_cast<std::uint32_t>(word(0) * word(2));
  const auto sum = static_cast<std::uint32_t>(fx_.accumulator);
  return static_cast<std::int32_t>(fx_.subtract ? sum - product : sum + product);
}

// One byte of the four that a cache write puts down. `kept_nibbles`: bit 1 the high one stays as it was, bit 0 the low.
void Vera::write_cached(std::uint32_t address, std::uint8_t value, int kept_nibbles) {
  const int kept = ((kept_nibbles & 2) != 0 ? 0xF0 : 0) | ((kept_nibbles & 1) != 0 ? 0x0F : 0);
  if (kept != 0xFF) {
    store(address, static_cast<std::uint8_t>((byte_at(address) & kept) | (value & ~kept)));
  }
}

void Vera::write_data(std::size_t port, std::uint8_t value) {
  if (fx_.two_bit_poke && fx_.address_mode != 0) {
    // One pixel of two bits, whose place in the byte the value's top bits give
    fx_.two_bit_poke = false;
    const int mask = 0xC0 >> ((value >> 6) * 2);
    store(address_[1], static_cast<std::uint8_t>((fx_.cache[fx_.cache_index] & mask) | (data_[1] & ~mask)));
    return;
  }

  const bool low_nibble = fx_.nibble[port];
  const std::uint32_t address = step_address(port, true);
  const std::uint8_t byte = fx_.cache_cycling ? fx_.cache[fx_.cache_index] : value;

  if (fx_.cache_write) {
    std::array<std::uint8_t, 4> bytes{byte, byte, byte, byte};
    if (!fx_.cache_cycling && fx_.multiplier) {
      const auto result = static_cast<std::uint32_t>(accumulated());
      for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::uint8_t>(result >> (8 * index));
      }
    } else if (!fx_.cache_cycling) {
      bytes = fx_.cache;
    }
    const std::uint32_t base = address & ~3u;
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      int kept = (value >> (2 * index)) & 3;
      if (fx_.transparent) {
        kept = ((bytes[index] & 0xF0) == 0 ? 2 : 0) | ((bytes[index] & 0x0F) == 0 ? 1 : 0);
        if (!fx_.nibbles && kept != 3) {
          kept = 0;
        }
      }
      write_cached(base + static_cast<std::uint32_t>(index), bytes[index], kept);
    }
  } else if (fx_.nibbles) {
    const int mask = low_nibble ? 0x0F : 0xF0;
    if (!fx_.transparent || (byte & mask) != 0) {
      store(address, static_cast<std::uint8_t>((byte_at(address) & ~mask) | (byte & mask)));
    }
  } else if (!fx_.transparent || byte != 0) {
    store(address, byte);
  }
  data_[port] = byte_at(address_[port]);
}

std::uint8_t Vera::fill_length_low() const {
  const bool two_bit = fx_.two_bit_polygon && fx_.address_mode == kPolygonFill;
  constexpr int kTooLong = 768;
  if (fx_.fill_length >= kTooLong) {
    return two_bit ? 0x00 : 0x80;
  }
  const auto x_low = static_cast<int>((fx_.x >> 11) & 0x60);
  if (!fx_.nibbles) {
    return static_cast<std::uint8_t>(((fx_.fill_length & 0xFFF0) != 0 ? 0x80 : 0) | x_low |
                                     ((fx_.fill_length & 0x0F) << 1));
  }
  const int common = x_low | static_cast<int>((fx_.x >> 14) & 0x10) | ((fx_.fill_length & 7) << 1);
  if (two_bit) {
    return static_cast<std::uint8_t>(static_cast<int>((fx_.y & 0x8000) >> 8) | common |
                                     static_cast<int>((fx_.x & 0x8000) >> 15));
  }
  return static_cast<std::uint8_t>(((fx_.fill_length & 0xFFF8) != 0 ? 0x80 : 0) | common);
}

// $9F29 to $9F2C with DCSEL 2 to 6.
void Vera::write_fx(int index, std::uint8_t value) {
  constexpr std::uint32_t kWhole = 0x07FF0000;
  const std::uint32_t wide = value;
  const auto reset_fraction = [this](std::uint32_t& position) {
    if (fx_.address_mode == kLineDraw || fx_.address_mode == kPolygonFill) {
      position = (position & kWhole) | 0x8000; // half a pixel
    }
  };
  switch (index) {
  case 0x08: // FX_CTRL
    fx_.address_mode = value & 3;
    fx_.nibbles = (value & 0x04) != 0;
    fx_.hop = (value & 0x08) != 0;
    fx_.cache_cycling = (value & 0x10) != 0;
    fx_.cache_fill = (value & 0x20) != 0;
    fx_.cache_write = (value & 0x40) != 0;
    fx_.transparent = (value & 0x80) != 0;
    break;
  case 0x09: // FX_TILEBASE
    fx_.tile_base = (wide & 0xFC) << 9;
    fx_.affine_clip = (value & 2) != 0;
    fx_.two_bit_polygon = (value & 1) != 0;
    break;
  case 0x0A: // FX_MAPBASE
    fx_.map_base = (wide & 0xFC) << 9;
    fx_.map_size = 2 << ((value & 3) * 2);
    break;
  case 0x0B: // FX_MULT
    fx_.cache_increment = (value & 1) != 0;
    fx_.cache_nibble = (value & 2) != 0;
    fx_.cache_index = (value >> 2) & 3;
    fx_.multiplier = (value & 0x10) != 0;
    fx_.subtract = (value & 0x20) != 0;
    if ((value & 0x40) != 0) {
      fx_.accumulator = accumulated();
    }
    if ((value & 0x80) != 0) {
      fx_.accumulator = 0;
    }
    break;
  case 0x0C: // FX_X_INCR
  case 0x0D:
    fx_.x_increment = position_step(composer_[0x0C], composer_[0x0D]);
    if (index == 0x0D) {
      reset_fraction(fx_.x);
    }
    break;
  case 0x0E: // FX_Y_INCR
  case 0x0F:
    fx_.y_increment = position_step(composer_[0x0E], composer_[0x0F]);
    if (index == 0x0F) {
      reset_fraction(fx_.y);
    }
    break;
  case 0x10: // FX_X_POS
    fx_.x = (fx_.x & 0x0700FF80) | (wide << 16);
    prefetch_affine();
    break;
  case 0x11:
    fx_.x = (fx_.x & 0x00FFFF00) | ((wide & 7) << 24) | (wide & 0x80);
    prefetch_affine();
    break;
  case 0x12: // FX_Y_POS
    fx_.y = (fx_.y & 0x0700FF80) | (wide << 16);
    prefetch_affine();
    break;
  case 0x13:
    fx_.y = (fx_.y & 0x00FFFF00) | ((wide & 7) << 24) | (wide & 0x80);
    prefetch_affine();
    break;
  case 0x14: // FX_X_POS_S
    fx_.x = (fx_.x & (kWhole | 0x80)) | (wide << 8);
    break;
  case 0x15: // FX_Y_POS_S
    fx_.y = (fx_.y & (kWhole | 0x80)) | (wide << 8);
    break;
  case 0x18: // FX_CACHE
  case 0x19:
  case 0x1A:
  case 0x1B:
    fx_.cache[static_cast<std::size_t>(index - 0x18)] = value;
    break;
  default:
    break;
  }
}

} // namespace vitrine::devices
