// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 mem/memvram.c, mem/memegc.c, io/egc.c and io/gdc_pset.c
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/graphics_memory.h"

#include "devices/video/upd7220/upd7220.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::cores::pc98 {
namespace {

// The EGC's registers, by port 4A0's word.
enum EgcRegister { kAccess, kColourSelect, kOperation, kForeground, kMask, kBackground, kShift, kLength };

constexpr int kLoadPatternOnRead = 0x0100;
constexpr int kLoadPatternOnWrite = 0x0200;
constexpr int kPatternLoad = 0x0300;
constexpr int kSourceIsCpu = 0x0400;
constexpr int kWriteSelect = 0x1800;
constexpr int kWriteRaster = 0x0800;
constexpr int kWritePattern = 0x1000;
constexpr int kReadCompare = 0x2000;
constexpr int kColourBackground = 0x2000;
constexpr int kColourForeground = 0x4000;
constexpr int kColour = 0x6000;
constexpr int kDescending = 0x1000;

std::uint8_t reverse8(int value) {
  value = (value & 0xF0) >> 4 | (value & 0x0F) << 4;
  value = (value & 0xCC) >> 2 | (value & 0x33) << 2;
  return static_cast<std::uint8_t>((value & 0xAA) >> 1 | (value & 0x55) << 1);
}

std::uint16_t reverse_each_byte(std::uint16_t value) {
  return static_cast<std::uint16_t>(reverse8(value & 0xFF) | reverse8(value >> 8) << 8);
}

// A word between the CPU's order and the order a blit goes: its first dot in the top bit. The first dot of a word going
// right is bit 7 of its low byte; going left it is bit 0 of its high byte.
std::uint16_t blit_order(std::uint16_t value, bool descending) {
  const auto swapped = static_cast<std::uint16_t>(value << 8 | value >> 8);
  return descending ? static_cast<std::uint16_t>(reverse8(swapped & 0xFF) << 8 | reverse8(swapped >> 8)) : swapped;
}

} // namespace

void GraphicsMemory::reset() {
  access_bank_ = 0;
  grcg_mode_ = 0;
  tiles_.fill(0);
  tile_at_ = 0;
  egc_enabled_ = false;
  egc_registers_ = {0xFFF0, 0x00FF, 0, 0, 0xFFFF, 0, 0, 0x000F};
  pattern_.fill(0);
  source_.fill(0);
  restart_shifter();
  source_mask_ = 0xFFFF;
}

// ---- the CPU ----

std::uint8_t GraphicsMemory::read8(int plane, std::uint32_t offset) {
  if (egc_active()) {
    const bool high = (offset & 1) != 0;
    const std::uint16_t word = egc_read(offset & ~1U, high ? Lane::High : Lane::Low);
    return static_cast<std::uint8_t>(high ? word >> 8 : word);
  }
  if (grcg_enabled() && !read_modify_write()) {
    return grcg_compare(offset);
  }
  return plane_data(access_bank_, plane)[offset];
}

std::uint16_t GraphicsMemory::read16(int plane, std::uint32_t offset) {
  if (egc_active()) {
    if ((offset & 1) == 0) {
      return egc_read(offset, Lane::Word);
    }
    if ((egc_registers_[kShift] & kDescending) != 0) {
      const int high = read8(plane, (offset + 1) & (kPlaneBytes - 1));
      return static_cast<std::uint16_t>(high << 8 | read8(plane, offset));
    }
  }
  const int low = read8(plane, offset);
  return static_cast<std::uint16_t>(low | read8(plane, (offset + 1) & (kPlaneBytes - 1)) << 8);
}

void GraphicsMemory::write8(int plane, std::uint32_t offset, std::uint8_t value) {
  if (egc_active()) {
    const bool high = (offset & 1) != 0;
    egc_write(offset & ~1U, static_cast<std::uint16_t>(value * 0x101), high ? Lane::High : Lane::Low);
  } else if (grcg_enabled()) {
    grcg_write(offset, value);
  } else {
    plane_data(access_bank_, plane)[offset] = value;
  }
}

void GraphicsMemory::write16(int plane, std::uint32_t offset, std::uint16_t value) {
  const std::uint32_t next = (offset + 1) & (kPlaneBytes - 1);
  if (egc_active()) {
    if ((offset & 1) == 0) {
      egc_write(offset, value, Lane::Word);
      return;
    }
    if ((egc_registers_[kShift] & kDescending) != 0) {
      write8(plane, next, static_cast<std::uint8_t>(value >> 8));
      write8(plane, offset, static_cast<std::uint8_t>(value));
      return;
    }
  }
  write8(plane, offset, static_cast<std::uint8_t>(value));
  write8(plane, next, static_cast<std::uint8_t>(value >> 8));
}

// ---- the GRCG ----

void GraphicsMemory::write_grcg_mode(std::uint8_t value) {
  grcg_mode_ = value;
  tile_at_ = 0;
}

void GraphicsMemory::write_tile(std::uint8_t value) {
  tiles_[static_cast<std::size_t>(tile_at_)] = value;
  tile_at_ = (tile_at_ + 1) & 3;
}

// Tile direct write puts the tile in every plane whatever the data; read-modify-write puts it where the data's bits
// are 1.
void GraphicsMemory::grcg_write(std::uint32_t offset, std::uint8_t value) {
  const int bits = read_modify_write() ? value : 0xFF;
  for (int plane = 0; plane < kPlanes; ++plane) {
    if (!plane_masked(plane)) {
      std::uint8_t& byte = plane_data(access_bank_, plane)[offset];
      byte = static_cast<std::uint8_t>((byte & ~bits) | (tiles_[static_cast<std::size_t>(plane)] & bits));
    }
  }
}

// Tile compare read: ones where every plane that isn't masked matches its tile.
std::uint8_t GraphicsMemory::grcg_compare(std::uint32_t offset) const {
  int different = 0;
  for (int plane = 0; plane < kPlanes; ++plane) {
    if (!plane_masked(plane)) {
      different |= plane_data(access_bank_, plane)[offset] ^ tiles_[static_cast<std::size_t>(plane)];
    }
  }
  return static_cast<std::uint8_t>(~different);
}

// ---- the EGC ----

std::uint16_t GraphicsMemory::word_at(int plane, std::uint32_t offset) const {
  const std::uint8_t* data = plane_data(access_bank_, plane) + offset;
  return static_cast<std::uint16_t>(data[0] | data[1] << 8);
}

GraphicsMemory::Words GraphicsMemory::words_at(std::uint32_t offset) const {
  return {word_at(0, offset), word_at(1, offset), word_at(2, offset), word_at(3, offset)};
}

void GraphicsMemory::write_egc8(int port, std::uint8_t value) {
  const std::uint16_t old = egc_registers_[static_cast<std::size_t>(port >> 1 & 7)];
  write_egc16(port & ~1,
              static_cast<std::uint16_t>((port & 1) != 0 ? (old & 0x00FF) | value << 8 : (old & 0xFF00) | value));
}

void GraphicsMemory::write_egc16(int port, std::uint16_t value) {
  if (!egc_enabled_) {
    return;
  }
  const int index = port >> 1 & 7;
  // The mask can't be set while a colour is chosen in place of the pattern.
  if (index == kMask && (egc_registers_[kColourSelect] & kColour) != 0) {
    return;
  }
  egc_registers_[static_cast<std::size_t>(index)] = value;
  if (index == kShift || index == kLength) {
    restart_shifter();
    source_mask_ = 0xFFFF;
  }
}

void GraphicsMemory::restart_shifter() {
  waiting_.fill(0);
  waiting_bits_ = 0;
  source_skip_ = egc_registers_[kShift] & 15;
  destination_skip_ = egc_registers_[kShift] >> 4 & 15;
  remaining_ = (egc_registers_[kLength] & 0xFFF) + 1;
}

// Queues an access's dots, but those before the blit's first.
void GraphicsMemory::shift_in(const Words& words, Lane lane) {
  const int width = lane == Lane::Word ? 16 : 8;
  if (waiting_bits_ <= 16) {
    const int skip = std::min(source_skip_, width);
    source_skip_ -= skip;
    const int count = width - skip;
    const bool descending = (egc_registers_[kShift] & kDescending) != 0;
    // A byte's dots are at the top of the word in the blit's order if it is the byte the blit comes to first.
    const bool first = lane == Lane::Word || (lane == Lane::Low) != descending;
    for (std::size_t plane = 0; plane < words.size(); ++plane) {
      int dots = blit_order(words[plane], descending);
      if (lane != Lane::Word) {
        dots = first ? dots >> 8 : dots & 0xFF;
      }
      waiting_[plane] = waiting_[plane] << count | static_cast<std::uint64_t>(dots & ((1 << count) - 1));
    }
    waiting_bits_ += count;
  }
  take_shifted(lane);
}

// Lines the queued dots up with the destination, and masks those outside the blit. An access that hasn't the dots it
// needs yet writes nothing.
void GraphicsMemory::take_shifted(Lane lane) {
  const int width = lane == Lane::Word ? 16 : 8;
  const bool descending = (egc_registers_[kShift] & kDescending) != 0;
  if (destination_skip_ >= width) {
    destination_skip_ -= width;
    source_mask_ = 0;
    return;
  }
  const int needed = width - destination_skip_;
  if (waiting_bits_ < needed) {
    source_mask_ = 0;
    return;
  }
  const bool first = lane == Lane::Word || (lane == Lane::Low) != descending;
  const int lift = lane == Lane::Word || !first ? 0 : 8;
  waiting_bits_ -= needed;
  for (std::size_t plane = 0; plane < waiting_.size(); ++plane) {
    const auto dots = static_cast<int>(waiting_[plane] >> waiting_bits_ & ((1U << needed) - 1));
    source_[plane] = blit_order(static_cast<std::uint16_t>(dots << lift), descending);
  }
  int mask = (1 << needed) - 1;
  if (remaining_ < needed) {
    mask &= ~((1 << (needed - remaining_)) - 1);
  }
  source_mask_ = blit_order(static_cast<std::uint16_t>(mask << lift), descending);
  destination_skip_ = 0;
  remaining_ -= needed;
  if (remaining_ <= 0) {
    restart_shifter();
  }
}

GraphicsMemory::Words GraphicsMemory::spread(int colour) {
  Words words{};
  for (std::size_t plane = 0; plane < words.size(); ++plane) {
    words[plane] = (colour >> plane & 1) != 0 ? std::uint16_t{0xFFFF} : std::uint16_t{0};
  }
  return words;
}

GraphicsMemory::Words GraphicsMemory::colour_or_pattern() const {
  switch (egc_registers_[kColourSelect] & kColour) {
  case kColourBackground:
    return spread(egc_registers_[kBackground]);
  case kColourForeground:
    return spread(egc_registers_[kForeground]);
  default:
    return pattern_;
  }
}

std::uint16_t GraphicsMemory::egc_read(std::uint32_t offset, Lane lane) {
  const int operation = egc_registers_[kOperation];
  const Words words = words_at(offset);
  if ((operation & kSourceIsCpu) == 0) {
    shift_in(words, lane);
  }
  if ((operation & kPatternLoad) == kLoadPatternOnRead) {
    for (std::size_t plane = 0; plane < words.size(); ++plane) {
      const int kept = lane == Lane::Word ? 0 : lane == Lane::Low ? 0xFF00 : 0x00FF;
      pattern_[plane] = static_cast<std::uint16_t>((pattern_[plane] & kept) | (words[plane] & ~kept));
    }
  }
  if ((operation & kReadCompare) != 0) {
    const Words colour = spread(egc_registers_[kForeground]);
    int different = 0;
    for (std::size_t plane = 0; plane < words.size(); ++plane) {
      if ((egc_registers_[kAccess] >> plane & 1) == 0) {
        different |= words[plane] ^ colour[plane];
      }
    }
    return static_cast<std::uint16_t>(~different);
  }
  const auto plane = static_cast<std::size_t>(egc_registers_[kColourSelect] >> 8 & 3);
  return (operation & kSourceIsCpu) == 0 ? source_[plane] : words[plane];
}

void GraphicsMemory::egc_write(std::uint32_t offset, std::uint16_t value, Lane lane) {
  const int operation = egc_registers_[kOperation];
  const Words destination = words_at(offset);
  const int lanes = lane == Lane::Word ? 0xFFFF : lane == Lane::Low ? 0x00FF : 0xFF00;
  if ((operation & kPatternLoad) == kLoadPatternOnWrite) {
    for (std::size_t plane = 0; plane < destination.size(); ++plane) {
      pattern_[plane] = static_cast<std::uint16_t>((pattern_[plane] & ~lanes) | (destination[plane] & lanes));
    }
  }
  const int select = operation & kWriteSelect;
  // With the raster operations off, the CPU's data still goes through the shifter for the sake of its mask.
  if ((operation & kSourceIsCpu) != 0 || select != kWriteRaster) {
    shift_in({value, value, value, value}, lane);
  }
  const int mask = egc_registers_[kMask] & source_mask_ & lanes;
  if (mask == 0) {
    return;
  }
  Words result{value, value, value, value};
  if (select == kWritePattern) {
    result = colour_or_pattern();
  } else if (select == kWriteRaster) {
    const bool source_is_pattern =
        (operation & kPatternLoad) == kLoadPatternOnRead && (egc_registers_[kColourSelect] & kColour) == 0;
    const Words pattern = source_is_pattern ? source_ : colour_or_pattern();
    for (std::size_t plane = 0; plane < result.size(); ++plane) {
      const int s = source_[plane];
      const int p = pattern[plane];
      const int d = destination[plane];
      int out = 0;
      // Bits 7 to 0 are the eight products of source, destination and pattern, from all true to all false.
      for (int term = 0; term < 8; ++term) {
        if ((operation >> term & 1) != 0) {
          out |= ((term & 4) != 0 ? s : ~s) & ((term & 2) != 0 ? d : ~d) & ((term & 1) != 0 ? p : ~p);
        }
      }
      result[plane] = static_cast<std::uint16_t>(out);
    }
  }
  for (int plane = 0; plane < kPlanes; ++plane) {
    if ((egc_registers_[kAccess] >> plane & 1) == 0) {
      const auto index = static_cast<std::size_t>(plane);
      const int word = (destination[index] & ~mask) | (result[index] & mask);
      std::uint8_t* data = plane_data(access_bank_, plane) + offset;
      data[0] = static_cast<std::uint8_t>(word);
      data[1] = static_cast<std::uint8_t>(word >> 8);
    }
  }
}

// ---- the GDC ----

// Its 256 KB are the planes in the order intensity, blue, red, green.
std::uint16_t GraphicsMemory::gdc_read(std::uint32_t address) const {
  const int plane = static_cast<int>((address >> 14) + 3) & 3;
  return reverse_each_byte(word_at(plane, (address & 0x3FFF) * 2));
}

void GraphicsMemory::gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  using Gdc = devices::Upd7220<GraphicsMemory>;
  const std::uint32_t offset = (address & 0x3FFF) * 2;
  const std::uint16_t bits = reverse_each_byte(data);
  if (grcg_enabled()) {
    // Only the GDC's ones reach the GRCG and EGC, which do as they would for the CPU.
    if (bits != 0) {
      write16(0, offset, bits);
    }
    return;
  }
  const int plane = static_cast<int>((address >> 14) + 3) & 3;
  int word = word_at(plane, offset);
  switch (operation) {
  case Gdc::kReplace:
    word = (word & ~reverse_each_byte(mask)) | bits;
    break;
  case Gdc::kComplement:
    word ^= bits;
    break;
  case Gdc::kReset:
    word &= ~bits;
    break;
  default:
    word |= bits;
    break;
  }
  std::uint8_t* target = plane_data(access_bank_, plane) + offset;
  target[0] = static_cast<std::uint8_t>(word);
  target[1] = static_cast<std::uint8_t>(word >> 8);
}

void GraphicsMemory::sync_state(emu::StateArchive& archive) {
  archive.section("graphics_memory", 1, [&] {
    archive.sync_array("bytes", std::span(bytes_));
    archive.sync("access_bank", access_bank_);
    archive.sync("grcg_mode", grcg_mode_);
    archive.sync_array("tiles", std::span(tiles_));
    archive.sync("tile_at", tile_at_);
    archive.sync("egc_enabled", egc_enabled_);
    archive.sync_array("egc_registers", std::span(egc_registers_));
    archive.sync_array("pattern", std::span(pattern_));
    archive.sync_array("waiting", std::span(waiting_));
    archive.sync("waiting_bits", waiting_bits_);
    archive.sync("source_skip", source_skip_);
    archive.sync("destination_skip", destination_skip_);
    archive.sync("remaining", remaining_);
    archive.sync_array("source", std::span(source_));
    archive.sync("source_mask", source_mask_);
  });
}

} // namespace vitrine::cores::pc98
