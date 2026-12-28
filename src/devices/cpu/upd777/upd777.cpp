// SPDX-License-Identifier: BSD-3-Clause AND MIT AND GPL-3.0-or-later
// copyright-holders:Vas Crabb
// Copyright (c) 2024 猫大名ねこ猫
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd777/upd777.cpp and upd777dasm.cpp (the instructions)
// Derived from: PD777 @ 27a1daa839 source/core/PD777.cpp, PD777Graphics.cpp, GraphCommandBuffer.h, PD777Config.cpp (the
// picture, the colours, the inputs) and its CassetteVisionAudioDecoder (the tones, their echo)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#include "devices/cpu/upd777/upd777.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr unsigned kSeven = 0x7F;
constexpr std::size_t kSprites = 25;
constexpr int kFirstDot = 10; // the first that the picture shows
constexpr int kDots = 91;
constexpr std::uint8_t kFirstSpriteColour = 64;
constexpr std::uint32_t kFull = 65'536;

// The mode register
constexpr unsigned kBlack = 0x08;
constexpr unsigned kEcho = 0x40;

} // namespace

// ---- the processor ----

void Upd777::power_on() {
  ram_.fill(0);
  a_.fill(0);
  stack_.fill(0);
  pc_ = 0;
  depth_ = h_ = l_ = other_h_ = other_l_ = strobes_ = mode_ = 0;
  skip_ = gun_on_ = gun_saw_ = keys_in_ = count_in_ = polled_ = false;
  line_ = 0;
  step_ = listed_count_ = 0;
  tones_ = {};
  echo_ = kFull;
  echo_waits_ = 0;
  sound_ = 0;
  pixels_.fill(0);
}

void Upd777::set_slanted(std::span<const std::uint8_t> first_of_seven) {
  slanted_.fill(false);
  for (const std::uint8_t first : first_of_seven)
    std::fill_n(slanted_.begin() + (first & 0x78), 7, true);
}

void Upd777::step() {
  if (step_ == 0) {
    if ((line_ & 3) == 0)
      take_down_sprites();
    half_line();
  } else if (step_ == kLineSteps / 2) {
    half_line();
  }
  const unsigned word = program_[pc_];
  pc_ = after(pc_);
  if (skip_) {
    skip_ = false;
  } else {
    execute(word);
  }
  if (++step_ == kLineSteps)
    end_line();
}

// Each of the first 25 places of the memory has a sprite, and in its first bit whether it is on this row yet.
void Upd777::take_down_sprites() {
  for (std::size_t sprite = 0; sprite < kSprites; ++sprite)
    ram_[sprite * 4 + 3] &= 0x7E;
}

void Upd777::execute(unsigned word) {
  const auto low = static_cast<std::uint8_t>(word & 31);
  const auto seven = static_cast<std::uint8_t>(word & kSeven);
  const auto new_l = static_cast<std::uint8_t>(word >> 5 & 3);
  if (word >= 0xC00) { // JS
    if (depth_ == stack_.size()) {
      std::ranges::rotate(stack_, stack_.begin() + 1);
      --depth_;
    }
    stack_[depth_++] = pc_;
    pc_ = word & 0x3FF;
  } else if (word >= 0x800) { // JP
    pc_ = static_cast<std::uint16_t>((pc_ & 0x400) | (word & 0x3FF));
  } else if (word >= 0x600) {
    a_[word >> 7 & 3] = seven;
  } else if (word >= 0x580) {
    l_ = new_l;
    h_ = low;
  } else if (word >= 0x500) {
    memory() = count_in_ && !keys_in_ ? step_ : keys_in_ ? keys_[strobes_] : seven;
    polled_ = polled_ || keys_in_;
  } else if (word >= 0x4C0) {
    h_ = (h_ + low) & 31;
  } else if (word >= 0x480) {
    skip_ = h_ < low;
    h_ = (h_ - low) & 31;
  } else if (word >= 0x440) {
    const bool gun = (word & 0x10) != 0;
    gun_saw_ = gun_saw_ && (gun_on_ || !gun);
    gun_on_ = gun;
    keys_in_ = (word & 8) != 0;
    count_in_ = (word & 4) != 0;
    pc_ = static_cast<std::uint16_t>((pc_ & 0x3FF) | (word & 1) << 10);
  } else if (word >= 0x400) {
    const unsigned page = (word & 1) << 10;
    if ((word & 2) != 0) { // JPM: to one of 32 places by what is in the memory
      pc_ = static_cast<std::uint16_t>(page | (memory() & 31U) << 2 | 2 | (word & 1));
      l_ = 0;
    } else {
      pc_ = static_cast<std::uint16_t>((pc_ & 0x3FF) | page);
    }
  } else if (word >= 0x300) {
    if ((word & 0x20) != 0) {
      calculate(word);
    } else {
      move(word);
    }
    l_ = word & 3;
  } else if (word >= 0x200) {
    compare(word);
    l_ = word & 3;
  } else if (word >= 0x180) {
    std::uint8_t& to = memory();
    skip_ = to < low;
    to = (to - low) & kSeven;
    l_ = new_l;
  } else if (word >= 0x100) {
    std::uint8_t& to = memory();
    skip_ = to + low > static_cast<int>(kSeven);
    to = (to + low) & kSeven;
    l_ = new_l;
  } else if (word >= 0x80) {
    skip_ = memory() < seven;
  } else {
    control(word);
  }
}

void Upd777::control(unsigned word) {
  if ((word & 0xB3) == 0x30) {
    const std::size_t dial = word >> 2 & 3;
    const bool high = line_ < kBlankLines || (line_ - kBlankLines) / 4 < dials_[dial];
    skip_ = high != ((word & 0x40) != 0);
    return;
  }
  switch (word) {
  case 0x04:
    skip_ = gun_saw_;
    break;
  case 0x08:
    list_sprite();
    break;
  case 0x18: {
    const std::uint8_t h = h_;
    h_ = other_h_ & 31;
    other_h_ = h;
    std::swap(l_, other_l_);
    break;
  }
  case 0x20:
  case 0x60:
    pc_ = depth_ != 0 ? stack_[--depth_] : std::uint16_t{0};
    skip_ = word == 0x60;
    break;
  case 0x28:
  case 0x29:
    strobes_ = (strobes_ << 1 | (word & 1)) & 15;
    break;
  case 0x49:
    skip_ = (line_ & 3) == 0;
    break;
  case 0x4A:
    skip_ = line_ < kBlankLines;
    take_down_sprites();
    break;
  case 0x4C:
    skip_ = !trigger_;
    break;
  case 0x54:
    std::ranges::copy(a_, ram_.begin() + h_ * 4);
    break;
  case 0x58:
    std::copy_n(ram_.begin() + h_ * 4, a_.size(), a_.begin());
    break;
  case 0x5C:
    std::ranges::swap_ranges(a_, std::span(ram_).subspan(h_ * std::size_t{4}, a_.size()));
    break;
  default:
    break;
  }
}

void Upd777::compare(unsigned word) {
  const unsigned with = a_[word >> 4 & 1];
  const std::array<unsigned, 4> first{a_[0], a_[1], memory(), h_};
  const unsigned value = first[word >> 6 & 3];
  bool holds = false;
  switch (word >> 2 & 3) {
  case 0:
    holds = (value & with) == 0;
    break;
  case 2:
    // One of the forms leaves the first bit out: programs find a sprite's pattern with it whether it is mirrored in
    // that bit or not.
    holds = ((value ^ with) & ((word & 0xF3) == 0xA0 ? 0x7EU : kSeven)) == 0;
    break;
  default:
    holds = value < with;
    break;
  }
  skip_ = holds != ((word & 0x20) != 0);
}

// Two values into the first one's place: and, plus, or, minus. A difference below nought skips, and in the memory a
// sum above 127 does.
void Upd777::calculate(unsigned word) {
  const unsigned kind = word >> 2 & 3;
  const unsigned place = word >> 6 & 3;
  int with = a_[word >> 4 & 1];
  if (place == 3) {
    with &= 31;
    const int h = h_;
    skip_ = kind == 3 && h < with;
    h_ = static_cast<std::uint8_t>((kind == 0   ? h & with
                                    : kind == 1 ? h + with
                                    : kind == 2 ? h | with
                                                : h - with) &
                                   31);
    return;
  }
  std::uint8_t& to = place == 2 ? memory() : a_[place];
  const int value = to;
  const int result = kind == 0 ? value & with : kind == 1 ? value + with : kind == 2 ? value | with : value - with;
  skip_ = kind == 3 ? result < 0 : kind == 1 && place == 2 && result > static_cast<int>(kSeven);
  to = static_cast<std::uint8_t>(result & static_cast<int>(kSeven));
}

void Upd777::move(unsigned word) {
  std::uint8_t& with = a_[word >> 4 & 1];
  switch (word & 0x3FC) {
  case 0x310:
  case 0x34C: // named "A2 - A1 to A1", but programs that use it need the move (docs/cassvisn.md)
    a_[0] = a_[1];
    break;
  case 0x340:
    a_[1] = a_[0];
    break;
  case 0x31C:
    skip_ = a_[0] < a_[1];
    a_[1] = (a_[0] - a_[1]) & kSeven;
    break;
  case 0x318:
    a_[0] >>= 1;
    break;
  case 0x358:
    a_[1] >>= 1;
    break;
  case 0x398:
    memory() >>= 1;
    break;
  case 0x308:
    write_output(word & 3, a_[0]);
    break;
  case 0x348:
    write_output(word & 3, a_[1]);
    break;
  case 0x388:
    write_output(word & 3, memory());
    break;
  case 0x380:
  case 0x390:
    memory() = with;
    break;
  case 0x384:
  case 0x394:
    std::swap(memory(), with);
    break;
  case 0x38C:
  case 0x39C:
    with = memory();
    break;
  case 0x3C0:
  case 0x3D0:
    h_ = with & 31;
    break;
  case 0x3CC:
  case 0x3DC:
    with = h_;
    break;
  default: // only the new L
    break;
  }
}

// ---- the sound ----

void Upd777::write_output(unsigned which, std::uint8_t value) {
  if (which < tones_.size()) {
    tones_[which].value = value;
    return;
  }
  if ((value & kEcho) != 0 && (mode_ & kEcho) == 0) {
    constexpr std::uint16_t kWaits = 629; // lines: 40 ms
    echo_ = kFull;
    echo_waits_ = kWaits;
  }
  mode_ = value;
}

// Each tone's counter goes down by one a line, and its output changes halfway as well.
void Upd777::half_line() {
  constexpr std::array<int, 2> kLevels{kLoudest * 4 / 5, kLoudest / 5};
  int sum = 0;
  bool sounds = false;
  for (std::size_t index = 0; index < tones_.size(); ++index) {
    Tone& tone = tones_[index];
    if (tone.value < 2) {
      tone.high = tone.count = 0;
      continue;
    }
    sounds = true;
    if (++tone.count >= tone.value - 1) {
      tone.count = 0;
      tone.high ^= 1;
    }
    sum += tone.high != 0 ? kLevels[index] : 0;
  }
  if ((mode_ & kEcho) != 0) {
    if (sounds && step_ == 0) {
      constexpr std::uint32_t kLeft = 65'416; // of 65536, after a line
      if (echo_waits_ != 0) {
        --echo_waits_;
      } else {
        echo_ = echo_ * kLeft / kFull;
      }
    }
    sum = static_cast<int>(static_cast<std::uint32_t>(sum) * echo_ / kFull);
  }
  sound_ = sum;
}

// ---- the picture ----

void Upd777::list_sprite() {
  if (line_ < kBlankLines)
    return;
  if (listed_count_ == kListed) {
    std::ranges::rotate(listed_, listed_.begin() + 1);
    --listed_count_;
  }
  std::copy_n(ram_.begin() + h_ * 4, listed_[listed_count_].size(), listed_[listed_count_].begin());
  ++listed_count_;
}

void Upd777::end_line() {
  step_ = 0;
  if (const int shown = line_ - kBlankLines; shown >= 0 && ((shown & 3) == 3 || shown == kHeight - 1)) {
    draw_row(shown / 4);
    listed_count_ = 0;
  }
  if (++line_ == kLines)
    line_ = 0;
}

// A sprite's line of dots.
//   first byte   6-1 row, 0 whether it is under the others
//   second       column
//   third        character; from 70h on they are eight dots wide, and go on to one of four columns
//   fourth       6-4 the first line, 3-1 colour, 0 whether the line before it is wanted
struct Upd777::Shape {
  int from = 0;
  int to = 0;
  int width = 7;
  std::uint8_t dots = 0; // the first is bit 7
  std::uint8_t colour = 0;
  std::uint8_t edge = 0; // which way its edges slant, 1 or 2; 0: they don't

  [[nodiscard]] bool covers(int dot) const { return dot >= from && dot < to; }
  [[nodiscard]] bool has(int dot) const { return covers(dot) && (dots << (dot - from) % width & 0x80) != 0; }
};

Upd777::Shape Upd777::shape(const Sprite& sprite, int row) const {
  Shape out;
  const int character = sprite[2];
  if ((character & 7) == 7)
    return out;
  const bool over = (sprite[0] & 1) != 0;
  const int top = sprite[0] >> 1;
  int line = ((sprite[3] >> 4) - (sprite[3] & 1)) & 7;
  line = (line + std::max(0, row - top)) % 7;
  // Seven rows of eleven bits to a character; the first three of each are not there.
  const int bit = character * 77 + line * 11 + 3;
  const auto at = static_cast<std::size_t>(bit / 8);
  const unsigned two = static_cast<unsigned>(patterns_[at]) << 8 | (at + 1 < patterns_.size() ? patterns_[at + 1] : 0U);
  out.dots = static_cast<std::uint8_t>(two >> (8 - bit % 8));
  out.from = sprite[1];
  if (character >= 0x70) {
    constexpr std::array<int, 4> kEnds{69, 77, 85, kDots};
    out.width = 8;
    --out.from;
    out.to = kEnds[static_cast<std::size_t>(character & 3)];
  } else {
    out.dots = static_cast<std::uint8_t>(out.dots << 1);
    out.to = out.from + out.width;
  }
  const auto rgb = static_cast<std::uint8_t>(sprite[3] >> 1 & 7);
  out.colour =
      !over && rgb == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(kFirstSpriteColour | (over ? 8 : 0) | rgb);
  if (slanted_[static_cast<std::size_t>(character)])
    out.edge = static_cast<std::uint8_t>(1 + (character & 1));
  return out;
}

void Upd777::draw_row(int row) {
  const auto first = pixels_.begin() + static_cast<std::ptrdiff_t>(row) * 4 * kWidth;
  std::fill_n(first, std::min(4, kHeight - row * 4) * kWidth, static_cast<std::uint8_t>(mode_ & 0x3F));
  std::array<Shape, kListed> shapes;
  std::size_t count = 0;
  for (std::size_t index = 0; index < listed_count_; ++index) {
    if ((listed_[index][0] & 1) == 0)
      shapes[count++] = shape(listed_[index], row);
  }
  draw_layer(std::span(shapes).first(count), row);
  count = 0;
  for (std::size_t index = listed_count_; index-- > 0;) { // of these the first is in front
    if ((listed_[index][0] & 1) != 0)
      shapes[count++] = shape(listed_[index], row);
  }
  draw_layer(std::span(shapes).first(count), row);
  look_with_gun(row);
}

// Where characters with slanted edges touch, only the edges of the whole slant, so what counts is where the first of
// them begins and the last ends.
void Upd777::draw_layer(std::span<const Shape> shapes, int row) {
  constexpr std::size_t kTogether = 5; // the sprites that a dot can have
  constexpr int kStraight = 3;
  int edges = 0;
  int edges_before = 0;
  bool slants_before = false;
  std::uint8_t colour_before = 0;
  for (int dot = 0; dot < kDots; ++dot) {
    std::size_t covering = 0;
    std::size_t first = shapes.size();
    while (first > 0 && covering < kTogether)
      covering += shapes[--first].covers(dot) ? 1 : 0;
    bool there = false;
    bool slants = false;
    int ends = 0;
    std::uint8_t colour = 0;
    for (const Shape& each : shapes.subspan(first)) {
      if (!each.has(dot))
        continue;
      there = true;
      colour = each.colour != 0 ? each.colour : static_cast<std::uint8_t>(mode_ & 0x3F);
      if (each.edge == 0)
        continue;
      slants = true;
      edges |= each.has(dot - 1) ? 0 : each.edge;
      ends |= each.has(dot + 1) ? 0 : each.edge;
    }
    if (there) {
      if (slants && edges == 0)
        colour = static_cast<std::uint8_t>(mode_ & 0x3F);
      draw_dot(row, dot, slants && !slants_before ? edges : kStraight, true, colour);
    }
    if (slants_before && !slants && edges_before != 0)
      draw_dot(row, dot, edges_before, false, colour_before);
    edges_before = edges;
    edges &= ~ends;
    slants_before = slants;
    colour_before = colour;
  }
}

// From a slanted edge on, or up to it. The first kind goes to the right on its way down, the second to the left.
void Upd777::draw_dot(int row, int dot, int slant, bool begins, std::uint8_t colour) {
  constexpr std::array<int, 4> kRight{0, 2, 3, 4};
  const int column = (dot - kFirstDot) * kDotPixels;
  if (column < 0 || column >= kWidth)
    return;
  for (int line = 0; line < std::min(4, kHeight - row * 4); ++line) {
    const int edge = slant == 1   ? kRight[static_cast<std::size_t>(line)]
                     : slant == 2 ? kDotPixels - line
                     : begins     ? 0
                                  : kDotPixels;
    const auto to = pixels_.begin() + (static_cast<std::ptrdiff_t>(row) * 4 + line) * kWidth + column;
    if (begins) {
      std::fill(to + edge, to + kDotPixels, colour);
    } else {
      std::fill(to, to + edge, colour);
    }
  }
}

// The gun sees light where the picture has something in front of the background.
void Upd777::look_with_gun(int row) {
  if (!gun_on_ || aim_y_ < 0 || aim_y_ / 4 != row || aim_x_ < 0 || aim_x_ >= kWidth)
    return;
  const std::size_t at = static_cast<std::size_t>(aim_y_) * kWidth + static_cast<std::size_t>(aim_x_);
  gun_saw_ = gun_saw_ || pixels_[at] >= kFirstSpriteColour;
}

std::uint32_t Upd777::colour(std::size_t index) {
  constexpr std::uint32_t kOpaque = 0xFF000000;
  constexpr std::uint32_t kGrey = 0xA6A6A6;
  // Plain, with more colour, lighter, and both
  constexpr std::array<std::uint32_t, 32> kBackgrounds{
      0x67ABF6, 0x282B8A, 0x6BBF6F, 0x60BAC5, 0xB6594F, 0xE691E0, 0xB4AE52, 0xE59F56, //
      0x4CB5FF, 0x1D27DD, 0x30DA38, 0x1CCEE5, 0xFF4831, 0xFF78FF, 0xC0B300, 0xFF9B27, //
      0xCFFFFF, 0x4649A8, 0xCEF6D0, 0xC2F9FF, 0xF5988E, 0xFFE6FF, 0xFFFAB2, 0xFFF8B4, //
      0xB1F7FF, 0x3B45FF, 0x96F099, 0x7EF3FF, 0xFF8370, 0xFFC8FF, 0xFFF55F, 0xFFF187};
  constexpr std::array<std::uint32_t, 16> kSpriteColours{
      0x000000, 0x84C3CC, 0xB0DF0B, 0x62CEAA, 0xFF81C4, 0xD088CB, 0xFFA11F, 0xD0D0D0, //
      0x000000, 0x84C3CC, 0xB0DF0B, 0xA4EA96, 0xFF87BE, 0xC6B1FF, 0xFFA022, 0xD0D0D0};
  if (index >= kFirstSpriteColour)
    return kOpaque | kSpriteColours[index & 15];
  const std::size_t rgb = index & 7;
  if ((index & kBlack) == 0)
    return kOpaque | kBackgrounds[(index >> 4 & 3) * 8 + rgb];
  // With this bit there is black and grey, and the others are never the lighter ones.
  return kOpaque | (rgb == 0 ? 0 : rgb == 7 ? kGrey : kBackgrounds[(index >> 4 & 1) * 8 + rgb]);
}

bool is_upd777_image(std::span<const std::uint8_t> start, std::uint64_t size) {
  constexpr std::size_t kProgram = 2 * Upd777::kWords;
  if (size != kProgram + Upd777::kPatternBytes)
    return false;
  const auto program = start.first(std::min(start.size(), kProgram));
  bool has_words = false;
  for (std::size_t at = 0; at < program.size(); at += 2) {
    if (program[at] > 0x0F && program[at] != 0xFF) // twelve bits, or a word that nobody wrote
      return false;
    has_words = has_words || program[at] != 0;
  }
  return has_words;
}

void Upd777::sync_state(emu::StateArchive& archive) {
  archive.section("upd777", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("a", std::span(a_));
    archive.sync_array("stack", std::span(stack_));
    archive.sync("depth", depth_);
    archive.sync("pc", pc_);
    archive.sync("h", h_);
    archive.sync("l", l_);
    archive.sync("other_h", other_h_);
    archive.sync("other_l", other_l_);
    archive.sync("strobes", strobes_);
    archive.sync("mode", mode_);
    archive.sync("skip", skip_);
    archive.sync("gun_on", gun_on_);
    archive.sync("gun_saw", gun_saw_);
    archive.sync("keys_in", keys_in_);
    archive.sync("count_in", count_in_);
    archive.sync("polled", polled_);
    archive.sync("line", line_);
    archive.sync("step", step_);
    for (Sprite& sprite : listed_)
      archive.sync_array("listed", std::span(sprite));
    archive.sync("listed_count", listed_count_);
    for (Tone& tone : tones_) {
      archive.sync("tone", tone.value);
      archive.sync("count", tone.count);
      archive.sync("high", tone.high);
    }
    archive.sync("echo", echo_);
    archive.sync("echo_waits", echo_waits_);
    archive.sync("sound", sound_);
    archive.sync_array("pixels", std::span(pixels_));
  });
  if (archive.is_reading()) {
    pc_ &= 0x7FF;
    h_ &= 31;
    l_ &= 3;
    strobes_ &= 15;
    depth_ = std::min(depth_, static_cast<std::uint8_t>(stack_.size()));
    listed_count_ = std::min(listed_count_, static_cast<std::uint8_t>(kListed));
    line_ %= kLines;
    step_ %= kLineSteps;
    for (std::uint16_t& address : stack_)
      address &= 0x7FF;
    for (std::uint8_t& value : ram_)
      value &= kSeven;
    for (std::uint8_t& value : a_)
      value &= kSeven;
  }
}

} // namespace vitrine::devices
