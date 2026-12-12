// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/tms9918/tms9918.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// ---- the VRAM access slots ----
//
// Where in a line the chip can serve a CPU access, measured on a real TMS9918 by the openMSX team (published
// in openMSX's VDPAccessSlots.cc as V99x8 cycles, four to a TMS9918 dot). The positions are in the chip's own
// cycle within the line, whose active display starts at 55; kSlotOrigin moves them to this device's line
// origin (the start of the left border, 13 dots before the display). Text mode has a slot every 6 dots in
// the display (one per character), multicolour a few more than the graphics modes, and with the screen
// blanked (or in the vertical border) there is one every 2-4 dots.
constexpr int kSlotOrigin = 55 - Tms9918::kLeftBorder;

struct SlotList {
  std::array<std::int16_t, 128> at{};
  int count = 0;
};

constexpr SlotList make_slots(std::initializer_list<int> runs) {
  // `runs`: (first, last, step) triples in the chip's cycles
  SlotList s;
  const int* p = runs.begin();
  for (std::size_t i = 0; i + 2 < runs.size(); i += 3) {
    for (int c = p[i]; c <= p[i + 1]; c += p[i + 2]) {
      s.at[static_cast<std::size_t>(s.count++)] = static_cast<std::int16_t>(((c - kSlotOrigin) % 342 + 342) % 342);
    }
  }
  // sorted in this device's line
  for (int i = 1; i < s.count; ++i) {
    for (int j = i; j > 0 && s.at[static_cast<std::size_t>(j - 1)] > s.at[static_cast<std::size_t>(j)]; --j) {
      std::swap(s.at[static_cast<std::size_t>(j - 1)], s.at[static_cast<std::size_t>(j)]);
    }
  }
  return s;
}

constexpr SlotList kSlotsOff = make_slots({1, 51, 2, 55, 307, 4, 309, 341, 2});
constexpr SlotList kSlotsGraphics = make_slots({1, 7, 2, 29, 35, 2, 55, 279, 32, 309, 311, 2, 341, 341, 1});
constexpr SlotList kSlotsMulticolour =
    make_slots({1, 7, 2, 29, 35, 2, 55, 57, 2, 65, 81, 8, 87, 89, 2, 97, 113, 8, 119, 121, 2, 129, 145, 8, 151, 153, 2,
                161, 177, 8, 183, 185, 2, 193, 209, 8, 215, 217, 2, 225, 241, 8, 247, 249, 2, 257, 273, 8, 279, 281, 2,
                289, 305, 8, 309, 311, 2, 341, 341, 1});
constexpr SlotList kSlotsText = make_slots({1, 57, 2, 61, 61, 1, 67, 295, 6, 299, 341, 2});

// The palettes. The data manual gives each colour as a luminance and two colour-difference levels (Y, R-Y,
// B-Y, in volts, the differences about 0.47 V): taken at unit gain to RGB (R = Y + (R-Y), B = Y + (B-Y), G from
// Y = .299 R + .587 G + .114 B), clamped. MEMU's is Andy Key's, from memory of the machine (public domain).
constexpr std::array<std::uint32_t, 16> kDatasheet = {0x000000, 0x000000, 0x21C842, 0x5EDC78, 0x5455ED, 0x7D76FC,
                                                       0xD4524C, 0x42ECF5, 0xFC5554, 0xFF7978, 0xD4C154, 0xE6CE80,
                                                       0x21B03B, 0xC95BBA, 0xCCCCCC, 0xFFFFFF};
constexpr std::array<std::uint32_t, 16> kMemu = {0x000000, 0x000000, 0x47B73B, 0x7CCF6F, 0x5D4EFF, 0x8072FF,
                                                  0xB66247, 0x5DC8ED, 0xD76B48, 0xFB8F6C, 0xC3CD41, 0xD3DA76,
                                                  0x3E9F2F, 0xB664C7, 0xCCCCCC, 0xFFFFFF};
// the luminance alone (a black and white set)
constexpr std::array<std::uint8_t, 16> kLuma = {0x00, 0x00, 0x87, 0xAB, 0x66, 0x87, 0x78, 0xBA,
                                                0x87, 0xAB, 0xBA, 0xCC, 0x78, 0x87, 0xCC, 0xFF};

} // namespace

std::array<std::uint32_t, 16> Tms9918::palette(Palette p) {
  std::array<std::uint32_t, 16> out{};
  for (std::size_t i = 0; i < out.size(); ++i) {
    std::uint32_t rgb = 0;
    switch (p) {
    case Palette::Datasheet: rgb = kDatasheet[i]; break;
    case Palette::Memu: rgb = kMemu[i]; break;
    case Palette::Monochrome: rgb = kLuma[i] * 0x010101u; break;
    }
    out[i] = 0xFF000000u | rgb;
  }
  return out;
}

Tms9918::Tms9918(Model model, int vram_size) : model_(model) {
  const int size = vram_size <= 4096 ? 4096 : 16384;
  vram_.assign(static_cast<std::size_t>(size), 0);
  vram_mask_ = static_cast<std::uint16_t>(size - 1);
  frame_.assign(static_cast<std::size_t>(kVisibleWidth) * static_cast<std::size_t>(visible_lines()), 0xFF000000u);
  index_.assign(frame_.size(), 1);
  set_palette(Palette::Datasheet);
  power_on();
}

void Tms9918::set_palette(Palette p) {
  palette_ = palette(p);
  dirty_ = true;
}

const std::uint32_t* Tms9918::pixels() const {
  if (dirty_) {
    for (std::size_t i = 0; i < index_.size(); ++i) {
      frame_[i] = palette_[index_[i] & 0x0F];
    }
    dirty_ = false;
  }
  return frame_.data();
}

void Tms9918::power_on() {
  std::fill(vram_.begin(), vram_.end(), std::uint8_t{0});
  addr_ = 0;
  buffer_ = 0;
  reset();
}

void Tms9918::reset() {
  regs_ = {};
  status_ = 0;
  second_ = false;
  latch_ = 0;
  pending_ = Access::None;
  pending_at_ = kNever;
  update_tables();
}

int Tms9918::mode() const {
  const bool m3 = model_ != Model::Tms9918 && (regs_[0] & 0x02) != 0;
  return ((regs_[1] & 0x10) >> 4) | (m3 ? 2 : 0) | ((regs_[1] & 0x08) >> 1);
}

void Tms9918::update_tables() {
  name_ = static_cast<std::uint16_t>(((regs_[2] & 0x0F) << 10) & vram_mask_);
  if ((mode() & 2) != 0) {
    colour_ = static_cast<std::uint16_t>(((regs_[3] & 0x80) << 6) & vram_mask_);
    pattern_ = static_cast<std::uint16_t>(((regs_[4] & 0x04) << 11) & vram_mask_);
    colour_mask_ = static_cast<std::uint16_t>(((regs_[3] & 0x7F) << 3) | 7);
    // on the 99xx parts the colour table's mask also masks the pattern table (not on the 91xx)
    pattern_mask_ = static_cast<std::uint16_t>(((regs_[4] & 0x03) << 8) | (colour_mask_ & 0xFF));
  } else {
    colour_ = static_cast<std::uint16_t>((regs_[3] << 6) & vram_mask_);
    pattern_ = static_cast<std::uint16_t>(((regs_[4] & 0x07) << 11) & vram_mask_);
    colour_mask_ = pattern_mask_ = 0x3FF;
  }
  sat_ = static_cast<std::uint16_t>(((regs_[5] & 0x7F) << 7) & vram_mask_);
  spg_ = static_cast<std::uint16_t>(((regs_[6] & 0x07) << 11) & vram_mask_);
}

void Tms9918::set_register(int r, std::uint8_t v) {
  static constexpr std::array<std::uint8_t, 8> kMask = {0x03, 0xFB, 0x0F, 0xFF, 0x07, 0x7F, 0x07, 0xFF};
  const auto i = static_cast<std::size_t>(r & 7);
  regs_[i] = static_cast<std::uint8_t>(v & kMask[i]);
  update_tables();
}

// ---- the CPU's accesses ----

Tms9918::SlotTable Tms9918::slot_table(int line) const {
  if (!display_on() || !sprite_line(line)) {
    return SlotTable::Off;  // (the grid switches a line before the display, and back a line before its end)
  }
  const int m = mode();
  if ((m & 1) != 0) {
    return SlotTable::Text;
  }
  return (m & 4) != 0 ? SlotTable::Multicolour : SlotTable::Graphics;
}

std::int64_t Tms9918::next_slot(std::int64_t dot) const {
  const auto rel = dot - frame_base_;
  auto line = static_cast<int>((rel / kLineDots) % lines());
  auto line_start = dot - rel % kLineDots;
  int from = static_cast<int>(rel % kLineDots);
  for (int tries = 0; tries < 3; ++tries) {
    const SlotList* list = &kSlotsOff;
    switch (slot_table(line)) {
    case SlotTable::Off: list = &kSlotsOff; break;
    case SlotTable::Graphics: list = &kSlotsGraphics; break;
    case SlotTable::Multicolour: list = &kSlotsMulticolour; break;
    case SlotTable::Text: list = &kSlotsText; break;
    }
    for (int i = 0; i < list->count; ++i) {
      if (list->at[static_cast<std::size_t>(i)] >= from) {
        return line_start + list->at[static_cast<std::size_t>(i)];
      }
    }
    line = (line + 1) % lines();
    line_start += kLineDots;
    from = 0;
  }
  return dot;  // (unreachable: every line has slots)
}

void Tms9918::serve_access() {
  if (pending_ == Access::Write) {
    vram_[addr_ & vram_mask_] = buffer_;
  } else {
    buffer_ = vram_[addr_ & vram_mask_];
  }
  addr_ = static_cast<std::uint16_t>((addr_ + 1) & 0x3FFF);
  pending_ = Access::None;
  pending_at_ = kNever;
}

void Tms9918::schedule(Access a, std::int64_t dot) {
  if (ideal_) {
    pending_ = a;
    serve_access();
    return;
  }
  if (pending_ != Access::None) {
    ++lost_;  // the access still waiting is lost: one access is served, with the latest data
  } else {
    pending_at_ = next_slot(dot + kAccessLead);
  }
  pending_ = a;
}

void Tms9918::write_data(std::uint8_t value, std::int64_t dot) {
  run_to(dot);
  second_ = false;
  buffer_ = value;
  schedule(Access::Write, dot);
}

std::uint8_t Tms9918::read_data(std::int64_t dot) {
  run_to(dot);
  second_ = false;
  const auto v = buffer_;
  schedule(Access::Read, dot);
  return v;
}

void Tms9918::write_control(std::uint8_t value, std::int64_t dot) {
  run_to(dot);
  if (!second_) {
    latch_ = value;
    addr_ = static_cast<std::uint16_t>((addr_ & 0x3F00) | value);  // (the low byte goes in at once)
    second_ = true;
    return;
  }
  second_ = false;
  addr_ = static_cast<std::uint16_t>(((value & 0x3F) << 8) | latch_);
  if ((value & 0x80) != 0) {
    set_register(value & 7, latch_);
  } else if ((value & 0x40) == 0) {
    schedule(Access::Read, dot);  // set up for reading: the chip reads ahead
  }
}

std::uint8_t Tms9918::read_status(std::int64_t dot) {
  run_to(dot);
  second_ = false;
  if (!flag_done_ && line_ == top_border() + kActiveLines - 1 && dot_ == kFrameFlagDot) {
    flag_done_ = true;  // read just as F is raised: it reads 0 and is lost (the chip's race)
    frame_flag_at_ = pos_;
  }
  const auto s = status_;
  status_ = static_cast<std::uint8_t>(status_ & 0x1F);
  return s;
}

// ---- the raster ----

std::int64_t Tms9918::next_internal_event() const {
  const auto line_start = pos_ - dot_;
  auto e = line_start + kLineDots;
  if (!sprite_done_ && sprite_line(line_)) {
    e = std::min(e, line_start + kSpriteDot);
  }
  if (!flag_done_ && line_ == top_border() + kActiveLines - 1) {
    e = std::min(e, line_start + kFrameFlagDot);
  }
  if (pending_ != Access::None) {
    e = std::min(e, pending_at_);
  }
  return std::max(e, pos_);
}

std::int64_t Tms9918::next_event() const {
  const int flag_line = top_border() + kActiveLines - 1;
  auto flag = frame_base_ + static_cast<std::int64_t>(flag_line) * kLineDots + kFrameFlagDot;
  if (line_ > flag_line || (line_ == flag_line && flag_done_)) {
    flag += frame_dots();
  }
  return pending_ != Access::None ? std::min(flag, pending_at_) : flag;
}

void Tms9918::run_to(std::int64_t dot) {
  while (pos_ < dot) {
    const auto e = next_internal_event();
    if (e == pos_) {
      if (pending_ != Access::None && pending_at_ <= pos_) {
        serve_access();
      }
      if (!sprite_done_ && sprite_line(line_) && dot_ >= kSpriteDot) {
        sprite_done_ = true;
        evaluate_sprites(line_ + 1 - top_border());
      }
      if (!flag_done_ && line_ == top_border() + kActiveLines - 1 && dot_ >= kFrameFlagDot) {
        flag_done_ = true;
        status_ = static_cast<std::uint8_t>(status_ | 0x80);
        frame_flag_at_ = pos_;
      }
      continue;
    }
    const auto to = std::min(e, dot);
    const int to_dot = dot_ + static_cast<int>(to - pos_);
    draw(dot_, to_dot);
    dot_ = to_dot;
    pos_ = to;
    if (dot_ >= kLineDots) {
      // the next line (at once, even at the target: where the raster is never reads as a line's end)
      dot_ = 0;
      sprite_done_ = flag_done_ = false;
      column_ = -1;
      if (++line_ == lines()) {
        line_ = 0;
        frame_base_ += frame_dots();
      }
    }
  }
}

void Tms9918::fetch_column(int y, int column) {
  column_ = column;
  const auto at = [&](int a) { return vram_[static_cast<std::size_t>(a & vram_mask_)]; };
  const int m = mode();
  std::uint8_t colour = 0;
  switch (m) {
  case 0: {  // Graphics I
    const int code = at(name_ + ((y >> 3) << 5) + column);
    col_pattern_ = at(pattern_ + (code << 3) + (y & 7));
    colour = at(colour_ + (code >> 3));
    break;
  }
  case 2: {  // Graphics II: a pattern and a colour byte for each line of each character, in thirds
    const int code = at(name_ + ((y >> 3) << 5) + column) + ((y >> 6) << 8);
    col_pattern_ = at(pattern_ + ((code & pattern_mask_) << 3) + (y & 7));
    colour = at(colour_ + ((code & colour_mask_) << 3) + (y & 7));
    break;
  }
  case 4: {  // multicolour: 4x4 blocks, two colours a pattern byte
    const int code = at(name_ + ((y >> 3) << 5) + column);
    colour = at(pattern_ + (code << 3) + ((y >> 2) & 7));
    col_pattern_ = 0xF0;
    break;
  }
  case 6: {  // multicolour with M3 (undocumented)
    const int code = at(name_ + ((y >> 3) << 5) + column);
    colour = at(pattern_ + (((code + ((y >> 2) & 7) + ((y >> 6) << 8)) & pattern_mask_) << 3));
    col_pattern_ = 0xF0;
    break;
  }
  case 1: {  // text: 40 characters of 6 pixels, in register 7's colours
    const int code = at(name_ + (y >> 3) * 40 + column);
    col_pattern_ = at(pattern_ + (code << 3) + (y & 7));
    colour = regs_[7];
    break;
  }
  case 3: {  // text with M3 (undocumented): the pattern table in thirds, as Graphics II's
    const int code = (at(name_ + (y >> 3) * 40 + column) + ((y >> 6) << 8)) & pattern_mask_;
    col_pattern_ = at(pattern_ + (code << 3) + (y & 7));
    colour = regs_[7];
    break;
  }
  default:  // M1 with M2 (undocumented): four foreground pixels and two background in each column
    col_pattern_ = 0xF0;
    colour = regs_[7];
    break;
  }
  col_fg_ = static_cast<std::uint8_t>(colour >> 4);
  col_bg_ = static_cast<std::uint8_t>(colour & 0x0F);
}

void Tms9918::draw(int from, int to) {
  if (line_ >= visible_lines()) {
    return;
  }
  to = std::min(to, kVisibleWidth);
  if (from >= to) {
    return;
  }
  auto* row = index_.data() + static_cast<std::size_t>(line_) * kVisibleWidth;
  dirty_ = true;
  const int backdrop = regs_[7] & 0x0F;
  const auto backdrop_px = static_cast<std::uint8_t>(backdrop);
  const int y = line_ - top_border();
  if (y < 0 || y >= kActiveLines || !display_on()) {
    std::fill(row + from, row + to, backdrop_px);
    return;
  }
  const int m = mode();
  const bool text = (m & 1) != 0;
  const auto pick = [&](int c) { return static_cast<std::uint8_t>(c != 0 ? c : backdrop); };
  for (int x = from; x < to; ++x) {
    if (x < kLeftBorder || x >= kLeftBorder + kActiveWidth) {
      row[x] = backdrop_px;
      continue;
    }
    if (text) {
      const int tx = x - kLeftBorder - 6;
      if (tx < 0 || tx >= 240) {
        row[x] = backdrop_px;
        continue;
      }
      const int column = tx / 6;
      if (column != column_) {
        fetch_column(y, column);
      }
      row[x] = pick(((col_pattern_ << (tx % 6)) & 0x80) != 0 ? col_fg_ : col_bg_);
      continue;
    }
    const int ax = x - kLeftBorder;
    const int column = ax >> 3;
    if (column != column_) {
      fetch_column(y, column);
    }
    const int sprite = sprite_line_[static_cast<std::size_t>(ax)];
    if (sprite != 0) {
      row[x] = static_cast<std::uint8_t>(sprite);
    } else {
      row[x] = pick(((col_pattern_ << (ax & 7)) & 0x80) != 0 ? col_fg_ : col_bg_);
    }
  }
  if (collision_x_ >= 0 && !text) {
    const int cx = collision_x_ + kLeftBorder;
    if (cx >= from && cx < to) {
      status_ = static_cast<std::uint8_t>(status_ | 0x20);
      collision_x_ = -1;
    }
  }
}

// The sprites for display line y, looked up during the line before: the attribute table is scanned in order
// until Y = 208 ends it; the first four sprites on the line are shown, a fifth sets 5S with its number. Each
// shown sprite's pixels are laid into the line (the lower-numbered sprite in front); two sprites' pixels on
// the same spot, even transparent ones, are a collision, flagged when the raster gets there.
void Tms9918::evaluate_sprites(int y) {
  sprite_line_.fill(0);
  collision_x_ = -1;
  if (!display_on() || (mode() & 1) != 0) {
    return;  // no sprites in the text modes, nor with the display blanked
  }
  const int size = (regs_[1] & 0x02) != 0 ? 16 : 8;
  const int mag = regs_[1] & 0x01;
  const int height = size << mag;
  std::array<std::uint8_t, kActiveWidth> used{};
  int shown = 0;
  int number = 31;
  bool fifth = false;
  for (int i = 0; i < 32; ++i) {
    const int base = sat_ + i * 4;
    int sy = vram_[static_cast<std::size_t>(base & vram_mask_)];
    number = i;
    if (sy == 208) {
      break;
    }
    if (sy > 0xE0) {
      sy -= 256;
    }
    ++sy;  // (a sprite at Y appears from line Y + 1)
    if (y < sy || y >= sy + height) {
      continue;
    }
    if (++shown == 5) {
      fifth = true;
      break;
    }
    int sx = vram_[static_cast<std::size_t>((base + 1) & vram_mask_)];
    const int code = vram_[static_cast<std::size_t>((base + 2) & vram_mask_)];
    const int attr = vram_[static_cast<std::size_t>((base + 3) & vram_mask_)];
    if ((attr & 0x80) != 0) {
      sx -= 32;  // the early clock
    }
    const int colour = attr & 0x0F;
    const int row = ((y - sy) >> mag) & 0x0F;
    const int pat = spg_ + ((size == 16 ? code & 0xFC : code) << 3) + row;
    for (int half = 0; half < size / 8; ++half) {
      const int bits = vram_[static_cast<std::size_t>((pat + half * 16) & vram_mask_)];
      for (int b = 0; b < 8; ++b) {
        if (((bits << b) & 0x80) == 0) {
          continue;
        }
        for (int z = 0; z <= mag; ++z) {
          const int x = sx + ((half * 8 + b) << mag) + z;
          if (x < 0 || x >= kActiveWidth) {
            continue;
          }
          const auto ux = static_cast<std::size_t>(x);
          if (used[ux] != 0) {
            if (collision_x_ < 0 || x < collision_x_) {
              collision_x_ = x;
            }
          } else {
            used[ux] = 1;
            sprite_line_[ux] = static_cast<std::uint8_t>(colour);
          }
        }
      }
    }
  }
  if ((status_ & 0x40) == 0) {
    status_ = static_cast<std::uint8_t>((status_ & 0xE0) | number | (fifth ? 0x40 : 0));
  }
}

void Tms9918::sync_state(emu::StateArchive& ar) {
  ar.section("tms9918", 1, [&] {
    ar.sync_array("vram", std::span(vram_));
    ar.sync_array("regs", std::span(regs_));
    ar.sync("status", status_);
    ar.sync("addr", addr_);
    ar.sync("latch", latch_);
    ar.sync("second", second_);
    ar.sync("buffer", buffer_);
    ar.sync("pending", pending_);
    ar.sync("pending_at", pending_at_);
    ar.sync("pos", pos_);
    ar.sync("frame_base", frame_base_);
    ar.sync("line", line_);
    ar.sync("dot", dot_);
    ar.sync("sprite_done", sprite_done_);
    ar.sync("flag_done", flag_done_);
    ar.sync("frame_flag_at", frame_flag_at_);
    ar.sync("column", column_);
    ar.sync("col_pattern", col_pattern_);
    ar.sync("col_fg", col_fg_);
    ar.sync("col_bg", col_bg_);
    ar.sync_array("sprite_line", std::span(sprite_line_));
    ar.sync("collision_x", collision_x_);
    if (ar.is_reading()) {
      update_tables();
    }
  });
}

} // namespace vitrine::devices
