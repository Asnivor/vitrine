// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019 Michael Steil
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/video.c and src/vera_spi.c,
//               2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/vera/vera.h"

#include "devices/storage/sd_card/sd_card.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {
namespace {

// The registers, from $9F20.
enum Register : int {
  kAddressLow = 0x00,
  kAddressMiddle = 0x01,
  kAddressHigh = 0x02,
  kData0 = 0x03,
  kData1 = 0x04,
  kControl = 0x05,
  kInterruptEnable = 0x06,
  kInterruptStatus = 0x07,
  kLine = 0x08,
  kComposer = 0x09,
  kLayer0 = 0x0D,
  kLayer1 = 0x14,
  kSampleControl = 0x1B,
  kSampleRate = 0x1C,
  kSampleData = 0x1D,
  kSpiData = 0x1E,
  kSpiControl = 0x1F
};

enum Interrupt : std::uint8_t { kVsync = 1, kLineMatch = 2, kCollision = 4, kQueueLow = 8 };

// What VERA's memory holds besides pictures.
constexpr std::uint32_t kVoices = 0x1F9C0;
constexpr std::uint32_t kPalette = 0x1FA00;
constexpr std::uint32_t kSprites = 0x1FC00;

// "V", and the version of VERA's firmware, as release 49 of the emulator has it.
constexpr std::array<std::uint8_t, 4> kVersion{'V', 47, 0, 2};

// A television's line is 63.5 us, 1588 dots; its fields are 262.5 lines, so the beam is counted in half lines. The
// picture starts this far into a line, two dots a pixel, and at these half lines of the first field and the second.
constexpr int kHalfLineDots = 794;
constexpr int kTelevisionLeft = 270;
constexpr int kFieldHalfLines = 525;
constexpr int kFirstFieldTop = 42;
constexpr int kSecondFieldTop = 568;

// The card's port shifts at half the dot clock. A byte takes a little longer than its eight bits: 10 clocks in all.
constexpr int kSpiDots = 20;
// The slow clock, about 390 kHz, is for starting a card up.
constexpr int kSlowSpiDots = 8 * 64;

constexpr std::array<std::uint16_t, 256> kDefaultPalette{
    0x000, 0xfff, 0x800, 0xafe, 0xc4c, 0x0c5, 0x00a, 0xee7, 0xd85, 0x640, 0xf77, 0x333, 0x777, 0xaf6, 0x08f, 0xbbb,
    0x000, 0x111, 0x222, 0x333, 0x444, 0x555, 0x666, 0x777, 0x888, 0x999, 0xaaa, 0xbbb, 0xccc, 0xddd, 0xeee, 0xfff,
    0x211, 0x433, 0x644, 0x866, 0xa88, 0xc99, 0xfbb, 0x211, 0x422, 0x633, 0x844, 0xa55, 0xc66, 0xf77, 0x200, 0x411,
    0x611, 0x822, 0xa22, 0xc33, 0xf33, 0x200, 0x400, 0x600, 0x800, 0xa00, 0xc00, 0xf00, 0x221, 0x443, 0x664, 0x886,
    0xaa8, 0xcc9, 0xfeb, 0x211, 0x432, 0x653, 0x874, 0xa95, 0xcb6, 0xfd7, 0x210, 0x431, 0x651, 0x862, 0xa82, 0xca3,
    0xfc3, 0x210, 0x430, 0x640, 0x860, 0xa80, 0xc90, 0xfb0, 0x121, 0x343, 0x564, 0x786, 0x9a8, 0xbc9, 0xdfb, 0x121,
    0x342, 0x463, 0x684, 0x8a5, 0x9c6, 0xbf7, 0x120, 0x241, 0x461, 0x582, 0x6a2, 0x8c3, 0x9f3, 0x120, 0x240, 0x360,
    0x480, 0x5a0, 0x6c0, 0x7f0, 0x121, 0x343, 0x465, 0x686, 0x8a8, 0x9ca, 0xbfc, 0x121, 0x242, 0x364, 0x485, 0x5a6,
    0x6c8, 0x7f9, 0x020, 0x141, 0x162, 0x283, 0x2a4, 0x3c5, 0x3f6, 0x020, 0x041, 0x061, 0x082, 0x0a2, 0x0c3, 0x0f3,
    0x122, 0x344, 0x466, 0x688, 0x8aa, 0x9cc, 0xbff, 0x122, 0x244, 0x366, 0x488, 0x5aa, 0x6cc, 0x7ff, 0x022, 0x144,
    0x166, 0x288, 0x2aa, 0x3cc, 0x3ff, 0x022, 0x044, 0x066, 0x088, 0x0aa, 0x0cc, 0x0ff, 0x112, 0x334, 0x456, 0x668,
    0x88a, 0x9ac, 0xbcf, 0x112, 0x224, 0x346, 0x458, 0x56a, 0x68c, 0x79f, 0x002, 0x114, 0x126, 0x238, 0x24a, 0x35c,
    0x36f, 0x002, 0x014, 0x016, 0x028, 0x02a, 0x03c, 0x03f, 0x112, 0x334, 0x546, 0x768, 0x98a, 0xb9c, 0xdbf, 0x112,
    0x324, 0x436, 0x648, 0x85a, 0x96c, 0xb7f, 0x102, 0x214, 0x416, 0x528, 0x62a, 0x83c, 0x93f, 0x102, 0x204, 0x306,
    0x408, 0x50a, 0x60c, 0x70f, 0x212, 0x434, 0x646, 0x868, 0xa8a, 0xc9c, 0xfbe, 0x211, 0x423, 0x635, 0x847, 0xa59,
    0xc6b, 0xf7d, 0x201, 0x413, 0x615, 0x826, 0xa28, 0xc3a, 0xf3c, 0x201, 0x403, 0x604, 0x806, 0xa08, 0xc09, 0xf0b};

} // namespace

Vera::Vera(SdCard& card)
    : card_(card), memory_(kMemoryBytes), picture_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000u) {
  reset(0);
}

void Vera::clear_memory() { std::fill(memory_.begin(), memory_.end(), std::uint8_t{0}); }

void Vera::reset(std::int64_t dot) {
  sound_.run_to(dot);
  sound_.reset();
  address_ = {};
  data_ = {};
  increment_ = {};
  port_select_ = 0;
  bank_select_ = 0;
  interrupt_enable_ = 0;
  interrupt_status_ = 0;
  compare_line_ = 0;
  layer_registers_ = {};
  composer_ = {};
  composer_[1] = 128; // the scales: 1.0
  composer_[2] = 128;
  composer_[5] = kWidth / 4;
  composer_[7] = kHeight / 2;
  fx_ = Fx{};
  fx_.x = 0x8000; // half a pixel
  fx_.y = 0x8000;

  spi_select_ = false;
  spi_auto_ = false;
  spi_slow_ = false;
  spi_done_ = dot;
  card_.select(false);

  // Voices, sprites and palette are memory of their own inside the chip, written through the video memory's addresses
  std::fill(memory_.begin() + kVoices, memory_.end(), std::uint8_t{0});
  sprites_ = {};
  for (std::size_t index = 0; index < kDefaultPalette.size(); ++index) {
    memory_[kPalette + index * 2] = static_cast<std::uint8_t>(kDefaultPalette[index] & 0xFF);
    memory_[kPalette + index * 2 + 1] = static_cast<std::uint8_t>(kDefaultPalette[index] >> 8);
  }
  update_palette();
  update_layer(0);
  update_layer(1);

  time_ = dot;
  vga_line_start_ = dot;
  vga_line_ = 0;
  half_line_start_ = dot;
  half_line_ = 0;
  frame_ended_ = false;
  collisions_ = 0;
  line_layers_ = {layers_, layers_};
  line_vscale_ = {composer_[2], composer_[2]};
  start_line(0);
  schedule();
}

void Vera::update_layer(std::size_t index) {
  const auto& registers = layer_registers_[index];
  Layer& layer = layers_[index];
  layer.depth_log2 = registers[0] & 3;
  layer.map_base = static_cast<std::uint32_t>(registers[1]) << 9;
  layer.tile_base = static_cast<std::uint32_t>(registers[2] & 0xFC) << 9;
  layer.bitmap = (registers[0] & 4) != 0;
  layer.text = layer.depth_log2 == 0 && !layer.bitmap;
  layer.text_256 = (registers[0] & 8) != 0;
  layer.hscroll = registers[3] | ((registers[4] & 0x0F) << 8);
  layer.vscroll = registers[5] | ((registers[6] & 0x0F) << 8);
  layer.map_width_log2 = 5 + ((registers[0] >> 4) & 3);
  layer.map_height_log2 = 5 + ((registers[0] >> 6) & 3);
  layer.tile_width_log2 = 3 + (registers[2] & 1);
  layer.tile_height_log2 = 3 + ((registers[2] >> 1) & 1);
  layer.bitmap_width = (registers[2] & 1) != 0 ? 640 : 320;
  layer.palette_offset = registers[4] & 0x0F;
}

void Vera::update_sprite(std::size_t index) {
  const std::uint8_t* data = &memory_[kSprites + index * 8];
  Sprite& sprite = sprites_[index];
  sprite.depth = (data[6] >> 2) & 3;
  sprite.collision_mask = data[6] & 0xF0;
  sprite.width_log2 = 3 + ((data[7] >> 4) & 3);
  sprite.height_log2 = 3 + (data[7] >> 6);
  constexpr int kRange = 0x400;
  sprite.x = data[2] | ((data[3] & 3) << 8);
  sprite.y = data[4] | ((data[5] & 3) << 8);
  // The last places before the coordinates wrap are to the left of the picture, or above it
  if (sprite.x >= kRange - (1 << sprite.width_log2)) {
    sprite.x -= kRange;
  }
  if (sprite.y >= kRange - (1 << sprite.height_log2)) {
    sprite.y -= kRange;
  }
  sprite.flip_x = (data[6] & 1) != 0;
  sprite.flip_y = (data[6] & 2) != 0;
  sprite.deep = (data[1] & 0x80) != 0;
  sprite.address = static_cast<std::uint32_t>(data[0] << 5) | (static_cast<std::uint32_t>(data[1] & 0x0F) << 13);
  sprite.palette_offset = static_cast<std::uint8_t>((data[7] & 0x0F) << 4);
}

void Vera::update_colour(std::size_t index) {
  const int low = memory_[kPalette + index * 2];
  int red = (memory_[kPalette + index * 2 + 1] & 0x0F) * 0x11;
  int green = (low >> 4) * 0x11;
  int blue = (low & 0x0F) * 0x11;
  // Composite with its colour turned off
  if ((composer_[0] & 7) == 6) {
    red = (red + green + blue) / 3;
    green = red;
    blue = red;
  }
  colours_[index] = 0xFF000000u | static_cast<std::uint32_t>((red << 16) | (green << 8) | blue);
}

void Vera::update_palette() {
  for (std::size_t index = 0; index < colours_.size(); ++index) {
    update_colour(index);
  }
}

void Vera::store(std::uint32_t address, std::uint8_t value) {
  address &= kMemoryBytes - 1;
  if (address >= kPalette && address < kSprites && memory_[address] != value) {
    draw_to_beam();
  }
  memory_[address] = value;
  update_registers(address, value);
}

void Vera::update_registers(std::uint32_t address, std::uint8_t value) {
  if (address < kVoices) {
    return;
  }
  if (address < kPalette) {
    sound_.run_to(time_);
    sound_.write_voice(static_cast<int>(address - kVoices), value);
  } else if (address < kSprites) {
    update_colour((address - kPalette) / 2);
  } else {
    update_sprite((address - kSprites) / 8);
  }
}

// ---- the registers ----

int Vera::scan_line() const {
  const int line = television() ? half_line_ % kFieldHalfLines : vga_line_;
  return std::min(line, 511); // the register has nine bits
}

bool Vera::interrupt() const {
  const int status = interrupt_status_ | (sound_.almost_empty() ? kQueueLow : 0);
  return (status & interrupt_enable_) != 0;
}

bool Vera::take_frame_end() {
  const bool ended = frame_ended_;
  frame_ended_ = false;
  return ended;
}

void Vera::begin_frame(std::int64_t start, bool draw) {
  sound_.set_frame_start(start);
  draw_ = draw;
}

std::uint8_t Vera::peek(int reg) const {
  reg &= 0x1F;
  switch (reg) {
  case kAddressLow:
    return static_cast<std::uint8_t>(address_[port_select_]);
  case kAddressMiddle:
    return static_cast<std::uint8_t>(address_[port_select_] >> 8);
  case kAddressHigh:
    return static_cast<std::uint8_t>(((address_[port_select_] >> 16) & 1) | (fx_.nibble[port_select_] ? 2u : 0u) |
                                     (fx_.nibble_increment[port_select_] ? 4u : 0u) |
                                     (static_cast<std::uint32_t>(increment_[port_select_]) << 3));
  case kData0:
  case kData1:
    return data_[static_cast<std::size_t>(reg - kData0)];
  case kControl:
    return static_cast<std::uint8_t>((bank_select_ << 1) | port_select_);
  case kInterruptEnable:
    return static_cast<std::uint8_t>(((compare_line_ & 0x100) >> 1) | ((scan_line() & 0x100) >> 2) | interrupt_enable_);
  case kInterruptStatus:
    return static_cast<std::uint8_t>(interrupt_status_ | (sound_.almost_empty() ? kQueueLow : 0));
  case kLine:
    return static_cast<std::uint8_t>(scan_line());
  case kSampleControl:
    return sound_.read_control();
  case kSampleRate:
    return sound_.rate();
  case kSampleData:
    return 0;
  case kSpiData:
    return spi_value();
  case kSpiControl:
    return static_cast<std::uint8_t>((spi_busy() ? 0x80 : 0) | (spi_auto_ ? 4 : 0) | (spi_slow_ ? 2 : 0) |
                                     (spi_select_ ? 1 : 0));
  default:
    break;
  }
  if (reg >= kLayer1) {
    return layer_registers_[1][static_cast<std::size_t>(reg - kLayer1)];
  }
  if (reg >= kLayer0) {
    return layer_registers_[0][static_cast<std::size_t>(reg - kLayer0)];
  }
  const int index = reg - kComposer + bank_select_ * 4;
  if (index <= 8) {
    return composer_[static_cast<std::size_t>(index)];
  }
  if (index == 0x16) {
    return fill_length_low();
  }
  if (index == 0x17) {
    return static_cast<std::uint8_t>((fx_.fill_length & 0x3F8) >> 2);
  }
  // The rest can't be read: the version shows instead
  return kVersion[static_cast<std::size_t>(index % 4)];
}

std::uint8_t Vera::read(int reg) {
  reg &= 0x1F;
  if (reg == kData0 || reg == kData1) {
    return read_data(static_cast<std::size_t>(reg - kData0));
  }
  if (reg >= kSampleControl && reg <= kSampleData) {
    sound_.run_to(time_);
  }
  const std::uint8_t value = peek(reg);
  if (reg == kSpiData && spi_auto_ && spi_select_ && !spi_busy()) {
    spi_send(0xFF);
  } else if (reg >= kComposer && reg < kLayer0 && bank_select_ == 6) {
    // Reading the first of the cache's bytes clears the accumulator, and the second adds to it
    if (reg == kComposer) {
      fx_.accumulator = 0;
    } else if (reg == kComposer + 1) {
      fx_.accumulator = accumulated();
    }
  }
  return value;
}

void Vera::write(int reg, std::uint8_t value) {
  reg &= 0x1F;
  std::uint32_t& address = address_[port_select_];
  switch (reg) {
  case kAddressLow:
    if (fx_.two_bit_polygon && fx_.nibbles && fx_.address_mode == 2 && port_select_ == 1) {
      fx_.two_bit_poke = true;
      address = (address & 0x1FFFC) | (value & 3u);
    } else {
      address = (address & 0x1FF00) | value;
      if (fx_.hop && port_select_ == 1) {
        fx_.hop_alignment = value & 3;
      }
    }
    data_[port_select_] = byte_at(address);
    return;
  case kAddressMiddle:
    address = (address & 0x100FF) | (static_cast<std::uint32_t>(value) << 8);
    data_[port_select_] = byte_at(address);
    return;
  case kAddressHigh:
    address = (address & 0x0FFFF) | (static_cast<std::uint32_t>(value & 1) << 16);
    fx_.nibble[port_select_] = (value & 2) != 0;
    fx_.nibble_increment[port_select_] = (value & 4) != 0;
    increment_[port_select_] = static_cast<std::uint8_t>(value >> 3);
    data_[port_select_] = byte_at(address);
    return;
  case kData0:
  case kData1:
    write_data(static_cast<std::size_t>(reg - kData0), value);
    return;
  case kControl:
    if ((value & 0x80) != 0) {
      reset(time_);
    }
    bank_select_ = (value >> 1) & 0x3F;
    port_select_ = value & 1;
    return;
  case kInterruptEnable:
    compare_line_ = (compare_line_ & 0xFF) | ((value & 0x80) << 1);
    interrupt_enable_ = value & 0x0F;
    sound_.run_to(time_);
    schedule();
    return;
  case kInterruptStatus:
    interrupt_status_ &= static_cast<std::uint8_t>(~value);
    return;
  case kLine:
    compare_line_ = (compare_line_ & 0x100) | value;
    return;
  case kSampleControl:
    sound_.run_to(time_);
    sound_.write_control(value);
    return;
  case kSampleRate:
    sound_.run_to(time_);
    sound_.write_rate(value);
    schedule();
    return;
  case kSampleData:
    sound_.run_to(time_);
    sound_.write_sample(value);
    return;
  case kSpiData:
    if (spi_select_ && !spi_busy()) {
      spi_send(value);
    }
    return;
  case kSpiControl:
    if (spi_select_ != ((value & 1) != 0)) {
      spi_select_ = !spi_select_;
      card_.select(spi_select_);
    }
    spi_slow_ = (value & 2) != 0;
    spi_auto_ = (value & 4) != 0;
    return;
  default:
    break;
  }
  if (reg < kLayer0) {
    write_composer(reg - kComposer + bank_select_ * 4, value);
    return;
  }
  const std::size_t layer = reg >= kLayer1 ? 1 : 0;
  const auto index = static_cast<std::size_t>(reg - (layer == 1 ? kLayer1 : kLayer0));
  if (layer_registers_[layer][index] == value) {
    return;
  }
  draw_to_beam();
  layer_registers_[layer][index] = value;
  update_layer(layer);
  // A bitmap's palette offset counts at once; the rest from the line after next
  if (index == 4) {
    layer_drawn_[layer] = false;
  }
}

void Vera::write_composer(int index, std::uint8_t value) {
  std::uint8_t& stored = composer_[static_cast<std::size_t>(index)];
  constexpr int kPictureRegisters = 8;
  if (index >= kPictureRegisters) {
    stored = value;
    write_fx(index, value);
    return;
  }
  if (index == 0) {
    value = static_cast<std::uint8_t>((value & 0x7F) | (stored & 0x80)); // the field can't be written
  }
  if (stored == value) {
    return;
  }
  draw_to_beam();
  const std::uint8_t changed = stored ^ value;
  stored = value;
  if (index != 0) {
    return;
  }
  for (std::size_t layer = 0; layer < 2; ++layer) {
    if ((changed & (0x10 << layer)) != 0) {
      layer_drawn_[layer] = false;
    }
  }
  if ((changed & 0x40) != 0) {
    sprites_drawn_ = false;
  }
  if ((changed & 7) != 0) {
    update_palette();
  }
  if ((changed & 0x0B) != 0) {
    // Another kind of output: nothing of the picture before it stays
    std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    line_ = -1;
  }
}

void Vera::spi_send(std::uint8_t value) {
  spi_received_ = spi_next_;
  spi_next_ = card_.exchange(value);
  spi_done_ = time_ + (spi_slow_ ? kSlowSpiDots : kSpiDots);
}

// ---- the beam ----

void Vera::schedule() {
  next_event_ = std::min(vga_line_start_ + kLineDots, half_line_start_ + kHalfLineDots);
  if ((interrupt_enable_ & kQueueLow) != 0 && sound_.rate() != 0) {
    next_event_ = std::min(next_event_, sound_.next_sample());
  }
}

void Vera::run_to(std::int64_t dot) {
  while (next_event_ <= dot) {
    time_ = next_event_;
    if (time_ == vga_line_start_ + kLineDots) {
      vga_line_end();
    }
    if (time_ == half_line_start_ + kHalfLineDots) {
      television_half_line_end();
    }
    if ((interrupt_enable_ & kQueueLow) != 0) {
      sound_.run_to(time_);
    }
    schedule();
  }
  time_ = dot;
}

void Vera::vga_line_end() {
  if (!television()) {
    draw_to(kWidth);
  }
  vga_line_start_ += kLineDots;
  vga_line_ = (vga_line_ + 1) % kLines;
  if (television()) {
    return;
  }
  frame_ended_ = frame_ended_ || vga_line_ == 0;
  start_line(vga_line_);
  raise_interrupts(vga_line_, compare_line_);
}

void Vera::television_half_line_end() {
  const auto picture_line = [this] {
    return half_line_ < kFieldHalfLines ? half_line_ - kFirstFieldTop : half_line_ - kSecondFieldTop;
  };
  const bool second_half = (picture_line() & 1) != 0;
  if (television() && second_half) {
    draw_to(kWidth);
  }
  half_line_start_ += kHalfLineDots;
  ++half_line_;
  if (half_line_ == kFieldHalfLines) {
    composer_[0] |= 0x80;
    frame_ended_ = frame_ended_ || television();
  } else if (half_line_ == 2 * kFieldHalfLines) {
    composer_[0] &= 0x7F;
    half_line_ = 0;
    frame_ended_ = frame_ended_ || television();
  }
  if (!television()) {
    return;
  }
  const int line = picture_line();
  if ((line & 1) == 0) {
    start_line(half_line_ < kFieldHalfLines ? line : line | 1);
  }
  raise_interrupts(line, compare_line_ & ~1);
}

void Vera::raise_interrupts(int line, int compare) {
  if (line == kHeight) {
    interrupt_status_ = static_cast<std::uint8_t>((interrupt_status_ & 0x0F) | collisions_ | kVsync);
    if (collisions_ != 0) {
      interrupt_status_ |= kCollision;
    }
    collisions_ = 0;
  }
  if (line == compare) {
    interrupt_status_ |= kLineMatch;
  }
}

void Vera::start_line(int line) {
  // The next line is drawn into a buffer while this one is shown, so what is written to most registers takes a line or
  // two to be seen
  line_layers_[1] = line_layers_[0];
  line_layers_[0] = layers_;
  line_vscale_[1] = line_vscale_[0];
  line_vscale_[0] = composer_[2];

  const int top = composer_[6] * 2;
  const int bottom = composer_[7] * 2;
  const std::uint32_t scale = line_vscale_[1];
  if (television()) {
    const int even = line & ~1;
    if (even == 0) {
      source_y_ = static_cast<std::uint32_t>(line) * (scale << 9);
    } else if (even >= top && even < bottom) {
      source_y_ += scale << 10;
    }
  } else if (line == 0) {
    source_y_ = 0;
  } else if (line >= top && line < bottom) {
    source_y_ += scale << 9;
  }

  line_ = line >= 0 && line < kHeight ? line : -1;
  line_start_ = time_;
  drawn_to_ = 0;
  source_x_ = 0;
  layer_drawn_ = {};
  sprites_drawn_ = false;
}

void Vera::draw_to_beam() {
  if (line_ < 0) {
    return;
  }
  const std::int64_t dots = time_ - line_start_;
  const std::int64_t x = television() ? (dots - kTelevisionLeft) / 2 : dots;
  draw_to(static_cast<int>(std::clamp<std::int64_t>(x, 0, kWidth)));
}

void Vera::sync_state(emu::StateArchive& archive) {
  archive.section("Vera", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("address", std::span(address_));
    archive.sync_array("data", std::span(data_));
    archive.sync_array("increment", std::span(increment_));
    archive.sync("port_select", port_select_);
    archive.sync("bank_select", bank_select_);
    archive.sync("interrupt_enable", interrupt_enable_);
    archive.sync("interrupt_status", interrupt_status_);
    archive.sync("compare_line", compare_line_);
    archive.sync_array("composer", std::span(composer_));
    archive.sync_array("layer_0", std::span(layer_registers_[0]));
    archive.sync_array("layer_1", std::span(layer_registers_[1]));

    archive.sync("fx_address_mode", fx_.address_mode);
    archive.sync("fx_nibbles", fx_.nibbles);
    archive.sync("fx_hop", fx_.hop);
    archive.sync("fx_cache_cycling", fx_.cache_cycling);
    archive.sync("fx_cache_fill", fx_.cache_fill);
    archive.sync("fx_cache_write", fx_.cache_write);
    archive.sync("fx_transparent", fx_.transparent);
    archive.sync("fx_two_bit_polygon", fx_.two_bit_polygon);
    archive.sync("fx_two_bit_poke", fx_.two_bit_poke);
    archive.sync("fx_affine_clip", fx_.affine_clip);
    archive.sync("fx_cache_increment", fx_.cache_increment);
    archive.sync("fx_cache_nibble", fx_.cache_nibble);
    archive.sync("fx_cache_index", fx_.cache_index);
    archive.sync("fx_multiplier", fx_.multiplier);
    archive.sync("fx_subtract", fx_.subtract);
    archive.sync("fx_hop_alignment", fx_.hop_alignment);
    archive.sync("fx_x_increment", fx_.x_increment);
    archive.sync("fx_y_increment", fx_.y_increment);
    archive.sync("fx_x", fx_.x);
    archive.sync("fx_y", fx_.y);
    archive.sync("fx_fill_length", fx_.fill_length);
    archive.sync("fx_tile_base", fx_.tile_base);
    archive.sync("fx_map_base", fx_.map_base);
    archive.sync("fx_map_size", fx_.map_size);
    archive.sync_array("fx_cache", std::span(fx_.cache));
    archive.sync("fx_accumulator", fx_.accumulator);
    archive.sync_array("fx_nibble", std::span(fx_.nibble));
    archive.sync_array("fx_nibble_increment", std::span(fx_.nibble_increment));

    archive.sync("spi_select", spi_select_);
    archive.sync("spi_auto", spi_auto_);
    archive.sync("spi_slow", spi_slow_);
    archive.sync("spi_received", spi_received_);
    archive.sync("spi_next", spi_next_);
    archive.sync("spi_done", spi_done_);

    archive.sync("time", time_);
    archive.sync("vga_line_start", vga_line_start_);
    archive.sync("vga_line", vga_line_);
    archive.sync("half_line_start", half_line_start_);
    archive.sync("half_line", half_line_);
    archive.sync("frame_ended", frame_ended_);

    for (auto& line : line_layers_) {
      for (Layer& layer : line) {
        archive.sync("depth", layer.depth_log2);
        archive.sync("map_base", layer.map_base);
        archive.sync("tile_base", layer.tile_base);
        archive.sync("bitmap", layer.bitmap);
        archive.sync("text", layer.text);
        archive.sync("text_256", layer.text_256);
        archive.sync("hscroll", layer.hscroll);
        archive.sync("vscroll", layer.vscroll);
        archive.sync("map_width", layer.map_width_log2);
        archive.sync("map_height", layer.map_height_log2);
        archive.sync("tile_width", layer.tile_width_log2);
        archive.sync("tile_height", layer.tile_height_log2);
        archive.sync("bitmap_width", layer.bitmap_width);
        archive.sync("palette_offset", layer.palette_offset);
      }
    }
    archive.sync_array("line_vscale", std::span(line_vscale_));
    archive.sync_array("layer_pixels_0", std::span(layer_pixels_[0]));
    archive.sync_array("layer_pixels_1", std::span(layer_pixels_[1]));
    archive.sync_array("sprite_pixels", std::span(sprite_pixels_));
    archive.sync_array("sprite_depths", std::span(sprite_depths_));
    archive.sync_array("sprite_masks", std::span(sprite_masks_));
    archive.sync_array("layer_drawn", std::span(layer_drawn_));
    archive.sync("sprites_drawn", sprites_drawn_);
    archive.sync("collisions", collisions_);
    archive.sync("line", line_);
    archive.sync("line_start", line_start_);
    archive.sync("drawn_to", drawn_to_);
    archive.sync("source_x", source_x_);
    archive.sync("source_y", source_y_);

    sound_.sync_state(archive);
    // An interlaced picture keeps half its lines from the field before, and one cut short has some of its own
    bool picture = television() || line_ > 0;
    archive.sync("picture_kept", picture);
    if (picture) {
      archive.sync_array("picture", std::span(picture_));
    }
  });
  if (archive.is_reading()) {
    update_layer(0);
    update_layer(1);
    update_palette();
    for (std::size_t sprite = 0; sprite < sprites_.size(); ++sprite) {
      update_sprite(sprite);
    }
    schedule();
  }
}

} // namespace vitrine::devices
