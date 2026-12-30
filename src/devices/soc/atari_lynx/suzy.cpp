// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/suzy.cpp, src/suzy_inline.h
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/atari_lynx/suzy.h"

#include "devices/soc/atari_lynx/cartridge.h"
#include "devices/soc/atari_lynx/suzy_ticks.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vitrine::devices {
namespace {

using namespace suzy_ticks;

enum Address : std::uint8_t {
  kWordsEnd = 0x30,
  kMathFirst = 0x40, // the same words again, written with what the arithmetic does
  kMathC = 0x53,
  kMathA = 0x55,
  kMathE = 0x63,
  kMathM = 0x6C,
  kMathEnd = 0x70,
  kSprctl0 = 0x80,
  kSprctl1 = 0x81,
  kSprcoll = 0x82,
  kSprinit = 0x83,
  kSuzyhrev = 0x88,
  kSuzybusen = 0x90,
  kSprgo = 0x91,
  kSprsys = 0x92,
  kJoystick = 0xB0,
  kSwitches = 0xB1,
  kRcart0 = 0xB2,
  kRcart1 = 0xB3
};

enum SpriteType : int {
  kBackground = 0,
  kBackgroundOnly = 1, // which leaves the collision buffer alone
  kBoundaryShadow = 2,
  kBoundary = 3,
  kNormal = 4,
  kNoCollision = 5,
  kXor = 6,
  kShadow = 7
};

constexpr std::uint8_t kNothing = 0xFF;
constexpr std::uint8_t kClear = 0x0; // pens with a meaning of their own
constexpr std::uint8_t kShadowPen = 0xE;
constexpr std::uint8_t kEdgePen = 0xF;

constexpr std::uint8_t kLeftFlip = 0x20; // in SPRCTL0
constexpr std::uint8_t kUpFlip = 0x10;
constexpr std::uint8_t kSkip = 0x04; // in SPRCTL1
constexpr std::uint8_t kKeepPens = 0x08;
constexpr std::uint8_t kEverOnWanted = 0x04; // in SPRGO

[[nodiscard]] constexpr bool ends_list(std::uint16_t next) { return next < 0x100; }
[[nodiscard]] constexpr std::uint8_t with_nibble(std::uint8_t byte, bool left, std::uint8_t nibble) {
  return static_cast<std::uint8_t>(left ? (byte & 0x0F) | nibble << 4 : (byte & 0xF0) | nibble);
}
[[nodiscard]] constexpr std::uint16_t word(int value) { return static_cast<std::uint16_t>(value); }

} // namespace

void Suzy::power_on() {
  *this = Suzy(ram_, *cartridge_);
  for (std::size_t pen = 0; pen < pens_.size(); ++pen) {
    pens_[pen] = static_cast<std::uint8_t>(pen);
  }
}

bool Suzy::take_finished() { return std::exchange(finished_, false); }
bool Suzy::take_polled() { return std::exchange(polled_, false); }

// ---- the registers ----

std::uint8_t Suzy::status() const {
  unsigned value = 0;
  unsigned bit = 1;
  for (const bool flag :
       {busy_, stop_, unsafe_, left_handed_, vertical_stretch_, last_carry_, math_overflow_, math_ticks_ != 0}) {
    value |= flag ? bit : 0;
    bit <<= 1;
  }
  return static_cast<std::uint8_t>(value);
}

std::uint8_t Suzy::peek(std::uint8_t address) const {
  if (address >= kMathFirst && address < kMathEnd) {
    address = static_cast<std::uint8_t>(address - kMathFirst);
  }
  if (address < kWordsEnd) {
    return static_cast<std::uint8_t>(r_[address / 2] >> (address % 2 * 8));
  }
  switch (address) {
  case kSuzyhrev:
    return 1;
  case kSprsys:
    return status();
  case kJoystick:
    return static_cast<std::uint8_t>(buttons_);
  case kSwitches:
    return static_cast<std::uint8_t>(buttons_ >> 8);
  case kRcart0:
    return cartridge_->peek(0);
  case kRcart1:
    return cartridge_->peek(1);
  default:
    return kNothing;
  }
}

std::uint8_t Suzy::read(std::uint8_t address) {
  if (address <= kSprinit && (busy_ || math_ticks_ != 0)) {
    unsafe_ = true;
  }
  if (address == kRcart0 || address == kRcart1) {
    return cartridge_->read(address - kRcart0);
  }
  polled_ = polled_ || address == kJoystick || address == kSwitches;
  return peek(address);
}

void Suzy::write(std::uint8_t address, std::uint8_t value) {
  if (address <= kSprinit && (busy_ || math_ticks_ != 0)) {
    unsafe_ = true;
  }
  const bool math = address >= kMathFirst && address < kMathEnd;
  const unsigned place = math ? address - kMathFirst : address;
  if (place < kWordsEnd) {
    std::uint16_t& reg = r_[place / 2];
    // A lower byte clears the upper one.
    reg = static_cast<std::uint16_t>(place % 2 == 0 ? value : (reg & 0xFF) | value << 8);
    if (math) {
      write_math(address);
    }
    return;
  }
  switch (address) {
  case kSprctl0:
    sprctl0_ = value;
    break;
  case kSprctl1:
    sprctl1_ = value;
    break;
  case kSprcoll:
    sprcoll_ = value;
    break;
  case kSuzybusen:
    bus_enable_ = value;
    break;
  case kSprgo:
    sprgo_ = value;
    stop_ = false;
    if ((value & 1) != 0) {
      start();
    } else if (busy_) {
      finish();
    }
    break;
  case kSprsys:
    stop_ = (value & 0x02) != 0;
    unsafe_ = unsafe_ && (value & 0x04) == 0;
    left_handed_ = (value & 0x08) != 0;
    vertical_stretch_ = (value & 0x10) != 0;
    dont_collide_ = (value & 0x20) != 0;
    accumulate_ = (value & 0x40) != 0;
    signed_math_ = (value & 0x80) != 0;
    break;
  case kRcart0:
  case kRcart1:
    cartridge_->write(address - kRcart0, value);
    break;
  default:
    break;
  }
}

// ---- arithmetic: AB x CD = EFGH, with JKLM added up; EFGH / NP = ABCD, JKLM left over ----

void Suzy::write_math(std::uint8_t address) {
  switch (address) {
  case kMathC:
    if (signed_math_) {
      negative_cd_ = make_positive(kSprdline);
    }
    break;
  case kMathA:
    if (signed_math_) {
      negative_ab_ = make_positive(kHposstrt);
    }
    multiply();
    break;
  case kMathE:
    divide();
    break;
  case kMathM:
    math_overflow_ = false;
    break;
  default:
    break;
  }
}

// She takes 0 for negative and 8000h for positive.
bool Suzy::make_positive(Register reg) {
  constexpr std::uint16_t kLowest = 0x8000;
  const std::uint16_t value = r_[reg];
  const bool negative = value == 0 || value > kLowest;
  if (negative) {
    r_[reg] = word(-value);
  }
  return negative;
}

void Suzy::multiply() {
  constexpr unsigned kTicks = 44;
  constexpr unsigned kMoreTicks = 10;
  last_carry_ = false;
  std::uint32_t result = std::uint32_t{r_[kHposstrt]} * r_[kSprdline];
  if (signed_math_ && negative_ab_ != negative_cd_) {
    last_carry_ = result != 0;
    result = 0U - result;
  }
  r_[kSprvpos] = static_cast<std::uint16_t>(result >> 16);
  r_[kSprdoff] = static_cast<std::uint16_t>(result);
  // The bytes E to H and J to M lie with the highest last.
  if (accumulate_) {
    const std::uint32_t before = std::uint32_t{r_[kProcadr]} << 16 | r_[kScbadr];
    const std::uint32_t sum = before + result;
    last_carry_ = sum < before;
    math_overflow_ = sum < before;
    r_[kProcadr] = static_cast<std::uint16_t>(sum >> 16);
    r_[kScbadr] = static_cast<std::uint16_t>(sum);
  }
  unsafe_ = true;
  math_ticks_ = kTicks + (accumulate_ || signed_math_ ? kMoreTicks : 0);
}

void Suzy::divide() {
  constexpr unsigned kTicks = 176;
  constexpr unsigned kTicksPerZero = 14; // for each nought that the divisor begins with
  const std::uint32_t dividend = std::uint32_t{r_[kSprvpos]} << 16 | r_[kSprdoff];
  const std::uint16_t divisor = r_[kVposstrt];
  const std::uint32_t quotient = divisor != 0 ? dividend / divisor : ~0U;
  const std::uint32_t left_over = divisor != 0 ? dividend % divisor : 0;
  math_overflow_ = divisor == 0;
  last_carry_ = divisor == 0 || left_over != 0;
  r_[kHposstrt] = static_cast<std::uint16_t>(quotient >> 16);
  r_[kSprdline] = static_cast<std::uint16_t>(quotient);
  r_[kProcadr] = 0;
  r_[kScbadr] = static_cast<std::uint16_t>(left_over);
  unsafe_ = true;
  math_ticks_ = kTicks + kTicksPerZero * static_cast<unsigned>(std::countl_zero(divisor));
}

// ---- the sprites ----

void Suzy::start() {
  busy_ = true;
  debt_ = 0;
  phase_ = Phase::kScbFetch;
  row_drawn_ = false;
  next_row_warm_ = false;
  queue_primed_ = false;
  control_line_pending_ = false;
  quadrant_ = 0;
  record_row_ = 0;
  record_height_ = -1;
  row_repeat_ = 0;
  if (ends_list(r_[kScbnext])) {
    finish();
  }
}

void Suzy::finish() {
  debt_ = 0;
  next_row_warm_ = false;
  control_line_pending_ = false;
  busy_ = false;
  sprgo_ &= 0xFE;
  phase_ = Phase::kIdle;
  finished_ = true;
}

bool Suzy::pay_debt(unsigned& ticks) {
  if (debt_ >= ticks) {
    debt_ -= ticks;
    return false;
  }
  ticks -= debt_;
  debt_ = 0;
  return true;
}

void Suzy::run(unsigned ticks, bool processor_sleeps) {
  math_ticks_ -= std::min(math_ticks_, ticks);
  if (phase_ == Phase::kIdle || !processor_sleeps || (bus_enable_ & 1) == 0) {
    return;
  }
  ticks = std::max(ticks, 1U);
  while (phase_ != Phase::kIdle && pay_debt(ticks)) {
    step();
  }
}

void Suzy::step() {
  switch (phase_) {
  case Phase::kScbFetch:
    fetch_block();
    break;
  case Phase::kScbReload:
    reload();
    break;
  case Phase::kPalette:
    load_palette();
    break;
  case Phase::kQuadInit:
    begin_quadrants();
    break;
  case Phase::kLineFetch:
    fetch_line();
    break;
  case Phase::kRowBegin:
    begin_lines();
    break;
  case Phase::kRowPaint:
    paint();
    break;
  case Phase::kRowEnd:
    end_line();
    break;
  case Phase::kQuadEnd:
    end_record();
    break;
  case Phase::kSprEnd:
    end_sprite();
    break;
  case Phase::kScbNext:
    next_block();
    break;
  case Phase::kIdle:
    break;
  }
}

void Suzy::fetch_block() {
  constexpr unsigned kHeadBytes = 5;
  const bool first = record_height_ < 0;
  record_height_ = 0;
  if (ends_list(r_[kScbnext])) {
    finish();
    return;
  }
  r_[kScbadr] = r_[kScbnext];
  r_[kTmpadr] = r_[kScbadr];
  sprctl0_ = take_byte();
  sprctl1_ = take_byte();
  sprcoll_ = take_byte();
  r_[kScbnext] = take_word();
  charge(kHeadBytes * kRamRead);
  deepest_ = 0;
  ever_on_ = false;
  const bool pending = std::exchange(control_line_pending_, false);
  if ((sprctl1_ & kSkip) != 0) {
    charge(pending ? kControlLine : 0);
    next_row_warm_ = false;
    phase_ = Phase::kScbNext;
    return;
  }
  charge(pending ? kControlLine - kLinkedControlOverlap : 0);
  next_row_warm_ = next_row_warm_ && pending;
  charge(first ? 0 : kActiveBlock);
  phase_ = Phase::kScbReload;
}

void Suzy::reload() {
  constexpr unsigned kWord = 2 * kRamRead;
  r_[kSprdline] = take_word();
  r_[kProcadr] = r_[kSprdline];
  r_[kHposstrt] = take_word();
  r_[kVposstrt] = take_word();
  charge(3 * kWord);
  r_[kStretch] = 0;
  r_[kTilt] = 0;
  const int depth = sprctl1_ >> 4 & 3;
  if (depth >= 1) {
    r_[kSprhsiz] = take_word();
    r_[kSprvsiz] = take_word();
    charge(2 * kWord);
  }
  if (depth >= 2) {
    r_[kStretch] = take_word();
    charge(kWord);
  }
  if (depth == 3) {
    r_[kTilt] = take_word();
    charge(kWord);
  }
  phase_ = Phase::kPalette;
}

void Suzy::load_palette() {
  constexpr std::uint8_t kFaultyStart = 0xFA; // from there the last four pens stay as they are
  if ((sprctl1_ & kKeepPens) == 0) {
    const std::size_t pens = (r_[kTmpadr] & 0xFF) == kFaultyStart ? 12 : pens_.size();
    charge(kPalette);
    for (std::size_t pen = 0; pen < pens; pen += 2) {
      const std::uint8_t byte = take_byte();
      pens_[pen] = byte >> 4;
      pens_[pen + 1] = byte & 0x0F;
    }
  }
  phase_ = Phase::kQuadInit;
}

// Where to a sprite's quarter goes from the point where it starts; `flipped` as the sprite's flips have it.
Suzy::Way Suzy::way(unsigned quadrant, bool flipped) const {
  constexpr unsigned kLeftBit = 1;
  constexpr unsigned kUpBit = 2;
  constexpr unsigned kDownRight = 0;
  constexpr unsigned kDownLeft = kLeftBit;
  constexpr unsigned kUpRight = kUpBit;
  constexpr unsigned kUpLeft = kLeftBit | kUpBit;
  constexpr std::array<std::array<unsigned, 4>, 4> kOrders = {{{kDownRight, kUpRight, kUpLeft, kDownLeft},
                                                               {kDownLeft, kDownRight, kUpRight, kUpLeft},
                                                               {kUpRight, kUpLeft, kDownLeft, kDownRight},
                                                               {kUpLeft, kDownLeft, kDownRight, kUpRight}}};
  unsigned result = kOrders[sprctl1_ & 3U][quadrant];
  if (flipped) {
    result ^= ((sprctl0_ & kLeftFlip) != 0 ? kLeftBit : 0) | ((sprctl0_ & kUpFlip) != 0 ? kUpBit : 0);
  }
  return {(result & kLeftBit) != 0, (result & kUpBit) != 0};
}

void Suzy::begin_quadrants() {
  r_[kHposstrt] = word(r_[kHposstrt] - r_[kHoff]);
  r_[kVposstrt] = word(r_[kVposstrt] - r_[kVoff]);
  quadrant_ = 0;
  r_[kTiltacum] = 0;
  r_[kSprvpos] = r_[kVposstrt];
  r_[kVsizacum] = way(false).up ? 0 : r_[kVsizoff];
  row_drawn_ = false;
  phase_ = Phase::kLineFetch;
}

// A line of the sprite's data begins with its length; 1 is the end of a quarter and 0 that of the sprite.
void Suzy::fetch_line() {
  const std::uint16_t line = r_[kSprdline];
  const std::uint8_t length = ram_[line];
  charge(length > 1 && row_drawn_ && is_literal() && bits_per_pixel() == 1 ? kLiteral1Record : kRamRead);
  r_[kSprdoff] = length;
  r_[kTmpadr] = word(line + 1);
  r_[kSprdline] = word(line + length);
  r_[kProcadr] = length > 1 ? r_[kTmpadr] : r_[kSprdline];
  record_row_ = 0;
  if (length <= 1) {
    if (length == 0 && !ends_list(r_[kScbnext])) {
      control_line_pending_ = true;
      next_row_warm_ = row_drawn_;
    } else {
      charge(kControlLine);
    }
    record_height_ = 0;
    phase_ = Phase::kQuadEnd;
    return;
  }
  r_[kVsizacum] = word(r_[kVsizacum] + r_[kSprvsiz]);
  record_height_ = r_[kVsizacum] >> 8;
  r_[kVsizacum] &= 0xFF;
  if (record_height_ > 0) {
    phase_ = Phase::kRowBegin;
  } else {
    charge(kVerticalSkip);
    phase_ = Phase::kQuadEnd;
  }
}

void Suzy::begin_lines() {
  const Way now = way(true);
  const int dx = now.left ? -1 : 1;
  const int dy = now.up ? -1 : 1;
  int x = signed_of(kHposstrt);
  const int y = signed_of(kSprvpos);
  if (now.left != way(0, true).left) {
    x += dx;
  }
  row_x_ = x;
  row_visible_ = y >= 0 && y < kHeight;
  row_fraction_ = way(false).left ? 0 : r_[kHsizoff];
  first_outputs_ = (unsigned{row_fraction_} + r_[kSprhsiz]) >> 8;
  row_repeat_ = 0;
  row_pen_ = 0;
  pack_ = Pack::kHeader;
  pack_count_ = 0;
  pack_pen_ = 0;
  screen_collisions_ = 0;
  screen_collision_reads_ = 0;
  collision_groups_ = 0;
  collision_read_groups_ = 0;
  const bool away_across = (x < 0 && dx < 0) || (x >= kWidth && dx > 0);
  const bool away_upright = (y < 0 && dy < 0) || (y >= kHeight && dy > 0);
  if (away_upright) {
    clear_row();
    while (record_row_ < record_height_) {
      next_row(dy, false);
    }
    phase_ = Phase::kQuadEnd;
    return;
  }
  const bool drawn = row_visible_ && !away_across;
  bool reaches_end = false;
  if (drawn && is_literal() && bits_per_pixel() == 2 && record_row_ > 0) {
    const unsigned pixels = static_cast<std::uint16_t>(r_[kSprdline] - r_[kTmpadr]) * 4U - 1;
    const unsigned outputs = (row_fraction_ + pixels * r_[kSprhsiz]) >> 8;
    reaches_end = outputs <= static_cast<unsigned>(dx > 0 ? kWidth - x : x + 1);
  }
  begin_row(row_visible_, drawn, reaches_end);
  if (!drawn) {
    r_[kProcadr] = r_[kSprdline];
    phase_ = Phase::kRowEnd;
    return;
  }
  load_bits(r_[kTmpadr]);
  phase_ = Phase::kRowPaint;
}

void Suzy::paint() {
  const int dx = way(true).left ? -1 : 1;
  if (is_literal() ? draw_literal(dx) : draw_packed(dx)) {
    r_[kProcadr] = r_[kSprdline];
    phase_ = Phase::kRowEnd;
  }
}

void Suzy::end_line() {
  const Way now = way(true);
  time_line_end(now.left ? -1 : 1);
  row_drawn_ = row_drawn_ || source_pixels_ > 0;
  next_row(now.up ? -1 : 1, true);
  phase_ = record_row_ < record_height_ ? Phase::kRowBegin : Phase::kQuadEnd;
}

void Suzy::time_line_end(int dx) {
  constexpr unsigned kXorEnd = 4;
  const bool warm = is_warm();
  const bool literal = is_literal();
  const int bits = bits_per_pixel();
  const bool collisions_last = literal && bits != 4 && is_enlarged();
  if (!literal && warm && is_full_size()) {
    finish_packed_row();
  }
  if (warm && literal && bits == 4 && is_enlarged()) {
    time_4_bits();
  }
  if (!collisions_last) {
    time_collisions(dx);
  }
  if (warm && output_pixels_ > 0) {
    const int edge = dx > 0 ? kWidth - 1 : 0;
    const int last = row_visible_ ? row_x_ - dx : edge;
    const bool partial_word = (last % 2 == 0) == (dx > 0);
    if (literal && bits == 1) {
      time_literal_1_end(partial_word, dx);
    } else if (literal) {
      time_words_end(partial_word);
    } else {
      time_packed_end(partial_word);
    }
    if (bits == 4 && sprite_type() == kXor && row_visible_ && !partial_word && output_pixels_ > kPixelQueue &&
        row_pen_ != kClear && row_pen_ != kShadowPen) {
      charge(kXorEnd);
    }
  }
  if (collisions_last) {
    time_collisions(dx);
  }
}

void Suzy::time_literal_1_end(bool partial_word, int dx) {
  constexpr unsigned kEnoughBytes = 3;
  const bool odd = std::max(source_pixels_, output_pixels_) % 2 != 0;
  unsigned ticks = odd && (row_visible_ || source_bytes_ >= kEnoughBytes) ? kLiteral1HalfPair : 0;
  if (partial_word) {
    ticks += kEvenEnd;
  } else if (row_visible_ && !odd) {
    ticks += kCompleteEnd;
  }
  if (!row_visible_) { // it ran off the screen
    const int start = row_x_ - dx * static_cast<int>(output_pixels_);
    const int seen = dx > 0 ? kWidth - std::max(start, 0) : std::min(start, kWidth - 1) + 1;
    if (seen % 2 != 0 && (seen - 1) / 16 % 2 != 0) {
      ticks += kRegularClip;
    }
  }
  if (ticks > 0) {
    inner_ticks_ += ticks;
    settle_row();
  }
}

void Suzy::time_words_end(bool partial_word) {
  constexpr unsigned kScreenGroups = 20;
  constexpr unsigned kWordsPerGroup = 4;
  if (partial_word && (video_groups_ | video_read_groups_) != 0) {
    charge_word();
    video_read_groups_ |= 1U << (video_words_ - 1) / kWordsPerGroup % 32;
  }
  for (unsigned group = 0; group < kScreenGroups && group * kWordsPerGroup < video_words_; ++group) {
    if ((video_groups_ & video_read_groups_ & 1U << group) != 0) {
      charge_bus(std::min(kWordsPerGroup, video_words_ - group * kWordsPerGroup) * 2);
    }
  }
}

void Suzy::time_packed_end(bool partial_word) {
  if (partial_word && video_pixels_ > 0) {
    const std::uint32_t last = 1U << (video_pixels_ - 1) / 8 % 32;
    if ((video_groups_ & last) != 0 && (video_read_groups_ & last) == 0) {
      charge(kVideoMerge / 2);
    }
  }
  if (std::popcount(screen_collisions_ | screen_collision_reads_) >
      std::popcount(collision_groups_ | collision_read_groups_)) {
    const int type = sprite_type();
    const bool shadow = row_pen_ == kShadowPen && (type == kBoundaryShadow || type == kXor || type == kShadow);
    charge((type == kBackground || shadow ? kCollisionClear : kCollisionDetect) / 2);
  }
  if (!row_visible_) {
    charge(kRegularClip);
    if (sprite_type() != kBackground && video_pixels_ % 8 != 0 && collision_groups_ != 0) {
      charge(kCollisionGroup);
    }
  }
}

void Suzy::next_row(int dy, bool timed) {
  if (timed) {
    const int depth = sprctl1_ >> 4 & 3;
    charge(depth >= 2 ? kStretchRow : 0);
    charge(depth == 3 && !display_granted_ ? kTiltRow : 0);
  }
  r_[kSprvpos] = word(r_[kSprvpos] + dy);
  r_[kTiltacum] = word(r_[kTiltacum] + r_[kTilt]);
  r_[kHposstrt] = word(r_[kHposstrt] + (signed_of(kTiltacum) >> 8));
  r_[kTiltacum] &= 0xFF;
  r_[kSprhsiz] = word(r_[kSprhsiz] + r_[kStretch]);
  ++record_row_;
}

void Suzy::end_record() {
  if (vertical_stretch_) {
    r_[kSprvsiz] = word(r_[kSprvsiz] + r_[kStretch] * record_height_);
  }
  const std::uint8_t length = static_cast<std::uint8_t>(r_[kSprdoff]);
  if (length == 0) {
    phase_ = Phase::kSprEnd;
    return;
  }
  if (length == 1) {
    quadrant_ = (quadrant_ + 1) % 4;
    const Way now = way(true);
    r_[kSprvpos] = r_[kVposstrt];
    r_[kVsizacum] = way(false).up ? 0 : r_[kVsizoff];
    if (now.up != way(0, true).up) {
      r_[kSprvpos] = word(r_[kSprvpos] + (now.up ? -1 : 1));
    }
  }
  phase_ = Phase::kLineFetch;
}

void Suzy::end_sprite() {
  constexpr std::uint8_t kNeverOn = 0x80;
  std::uint8_t& depository = ram_[word(r_[kScbadr] + r_[kColloff])];
  const int type = sprite_type();
  if (collides() && type >= kBoundaryShadow && type != kNoCollision) {
    depository = deepest_;
  }
  if ((sprgo_ & kEverOnWanted) != 0) {
    depository = static_cast<std::uint8_t>(ever_on_ ? depository & ~kNeverOn : depository | kNeverOn);
  }
  phase_ = Phase::kScbNext;
}

void Suzy::next_block() {
  if (stop_ || ends_list(r_[kScbnext])) {
    if (std::exchange(control_line_pending_, false)) {
      charge(kControlLine);
      return;
    }
    finish();
    return;
  }
  row_drawn_ = false;
  queue_primed_ = false;
  phase_ = Phase::kScbFetch;
}

// ---- a row's dots; these answer whether the row is over ----

void Suzy::take_pen(std::uint8_t pen) {
  row_pen_ = pen;
  const unsigned size = unsigned{row_fraction_} + r_[kSprhsiz];
  row_repeat_ = static_cast<int>(size >> 8);
  row_fraction_ = size & 0xFF;
}

bool Suzy::draw_literal(int dx) {
  const int bits = bits_per_pixel();
  while (row_repeat_ == 0) {
    const unsigned pen = take_bits(bits);
    if (pen == kNoMore) {
      return true;
    }
    count_source_pixel(bits);
    take_pen(pens_[pen]);
  }
  return put_pen(dx, bits);
}

bool Suzy::draw_packed(int dx) {
  constexpr int kHeadBits = 5;
  constexpr unsigned kIsLiteral = 0x10;
  while (row_repeat_ == 0) {
    if (pack_ == Pack::kHeader) {
      const unsigned head = take_bits(kHeadBits);
      if (head == 0 || head == kNoMore) {
        return true;
      }
      const bool literal = (head & kIsLiteral) != 0;
      pack_count_ = head % kIsLiteral + 1;
      count_packet(literal, pack_count_);
      pack_ = literal ? Pack::kLiteral : Pack::kRlePen;
      continue;
    }
    if (pack_ != Pack::kRlePen && pack_count_ == 0) {
      pack_ = Pack::kHeader;
      continue;
    }
    std::uint8_t pen = pack_pen_;
    if (pack_ != Pack::kRle) {
      const unsigned source = take_bits(bits_per_pixel());
      if (source == kNoMore) {
        return true;
      }
      pen = pens_[source];
    }
    if (pack_ == Pack::kRlePen) {
      pack_pen_ = pen;
      pack_ = Pack::kRle;
      continue;
    }
    --pack_count_;
    count_source_pixel(0);
    take_pen(pen);
  }
  return put_pen(dx, 0);
}

// `literal_bits` is 0 for packed sprites.
bool Suzy::put_pen(int dx, int literal_bits) {
  if (!row_visible_) {
    row_x_ += dx * row_repeat_;
    row_repeat_ = 0;
    return false;
  }
  count_output_pixel(literal_bits);
  --row_repeat_;
  if (dx > 0 ? row_x_ >= kWidth : row_x_ < 0) {
    if (literal_bits == 3) {
      take_back_clipped_pixel();
    }
    row_visible_ = false;
    row_x_ += dx;
    return true;
  }
  draw_pixel(literal_bits);
  if (bits_per_pixel() == 4 && (literal_bits == 0 || is_enlarged()) && record_row_ > 0 && video_pixels_ % 8 == 0 &&
      (collision_groups_ | collision_read_groups_) != 0) {
    time_4_bits();
  }
  if (literal_bits > 1 && row_x_ >= 0 && row_x_ < kWidth && (row_x_ % 2 != 0) == (dx > 0)) {
    charge_word();
  }
  row_x_ += dx;
  return false;
}

void Suzy::draw_pixel(int literal_bits) {
  constexpr unsigned kPrimed = 8;
  if (row_x_ < 0 || row_x_ >= kWidth) {
    return;
  }
  ever_on_ = true;
  ++video_pixels_;
  if (literal_bits == 4 && is_enlarged() && video_pixels_ >= kPrimed) {
    queue_primed_ = true;
  }
  const int type = sprite_type();
  const std::uint8_t pen = row_pen_;
  const bool boundary = type == kBoundaryShadow || type == kBoundary;
  const bool transparent = type > kBackgroundOnly && (pen == kClear || (boundary && pen == kEdgePen));
  count_video_pixel(literal_bits, transparent);

  const auto column = static_cast<unsigned>(row_x_);
  const bool left = column % 2 == 0;
  const std::uint16_t offset = word(signed_of(kSprvpos) * (kWidth / 2) + row_x_ / 2);
  if (collides() && type != kBackgroundOnly && type != kNoCollision && (type == kBackground || pen != kClear)) {
    note_collision(literal_bits, column, offset, left);
  }
  if (transparent) {
    return;
  }
  std::uint8_t& video = ram_[word(r_[kVidbas] + offset)];
  if (type != kXor) {
    video = with_nibble(video, left, pen);
    return;
  }
  video ^= static_cast<std::uint8_t>(left ? pen << 4 : pen);
  const bool in_row = literal_bits == 4 && is_enlarged() && record_row_ > 0; // which settle_row() has counted
  if (!in_row && video_pixels_ % 2 != 0) {
    charge(kXorByte);
  }
}

void Suzy::note_collision(int literal_bits, unsigned column, std::uint16_t offset, bool left) {
  const int type = sprite_type();
  const bool background = type == kBackground;
  const bool read_only = row_pen_ == kShadowPen && type != kBoundary && type != kNormal;
  const bool in_row =
      bits_per_pixel() != 4 ? literal_bits > 0 : (literal_bits == 0 || is_enlarged()) && record_row_ > 0;
  if (in_row) {
    count_collision(read_only);
  }
  const std::uint32_t group = 1U << column / 8;
  std::uint32_t& own = read_only ? screen_collision_reads_ : screen_collisions_;
  const std::uint32_t other = read_only ? screen_collisions_ : screen_collision_reads_;
  // A shadow over what another part of the row has touched costs nothing more, but in a background.
  const bool known = (own & group) != 0 || (read_only && !background && (other & group) != 0);
  if (!known) {
    own |= group;
    const unsigned alone = background || read_only ? kCollisionClear : kCollisionDetect;
    const unsigned ticks = (other & group) != 0 ? kCollisionMerge : alone;
    if (in_row) {
      charge_collision(ticks, literal_bits);
    } else {
      charge(ticks);
    }
  }
  if (read_only) {
    return;
  }
  std::uint8_t& met = ram_[word(r_[kCollbas] + offset)];
  if (!background) {
    deepest_ = std::max(deepest_, static_cast<std::uint8_t>(left ? met >> 4 : met & 0x0F));
  }
  met = with_nibble(met, left, sprcoll_ & 0x0F);
}

void Suzy::load_bits(std::uint16_t address) {
  source_at_ = address;
  r_[kProcadr] = address;
  source_byte_ = ram_[address];
  source_bit_ = 7;
  count_source_byte();
}

// A line's last bit is never taken alone: when no more than what is asked for is left, the line is over.
unsigned Suzy::take_bits(int count) {
  const std::uint16_t end = r_[kSprdline];
  if (source_at_ == end) {
    return kNoMore;
  }
  const int here = source_bit_ + 1;
  const int left = here + static_cast<std::uint16_t>(end - 1 - source_at_) * 8;
  if (count >= left) {
    return kNoMore;
  }
  const unsigned mask = (1U << count) - 1;
  if (count <= here) {
    source_bit_ -= count;
    return static_cast<unsigned>(source_byte_) >> (here - count) & mask;
  }
  const int more = count - here;
  const unsigned before = static_cast<unsigned>(source_byte_) << 8;
  ++source_at_;
  r_[kProcadr] = source_at_;
  source_byte_ = ram_[source_at_];
  source_bit_ = 7 - more;
  count_source_byte();
  return (before | source_byte_) >> (8 - more) & mask;
}

void Suzy::sync_state(emu::StateArchive& archive) {
  archive.section("suzy", 1, [&] {
    archive.sync_array("words", std::span(r_));
    archive.sync("sprctl0", sprctl0_);
    archive.sync("sprctl1", sprctl1_);
    archive.sync("sprcoll", sprcoll_);
    archive.sync("bus_enable", bus_enable_);
    archive.sync("sprgo", sprgo_);
    archive.sync("signed_math", signed_math_);
    archive.sync("accumulate", accumulate_);
    archive.sync("dont_collide", dont_collide_);
    archive.sync("vertical_stretch", vertical_stretch_);
    archive.sync("left_handed", left_handed_);
    archive.sync("unsafe", unsafe_);
    archive.sync("stop", stop_);
    archive.sync("math_overflow", math_overflow_);
    archive.sync("last_carry", last_carry_);
    archive.sync("negative_ab", negative_ab_);
    archive.sync("negative_cd", negative_cd_);
    archive.sync("busy", busy_);
    archive.sync("math_ticks", math_ticks_);
    archive.sync_array("pens", std::span(pens_));
    archive.sync("buttons", buttons_);
    archive.sync("finished", finished_);

    archive.sync("phase", phase_);
    archive.sync("debt", debt_);
    archive.sync("quadrant", quadrant_);
    archive.sync("record_row", record_row_);
    archive.sync("record_height", record_height_);
    archive.sync("deepest", deepest_);
    archive.sync("ever_on", ever_on_);
    archive.sync("row_drawn", row_drawn_);
    archive.sync("next_row_warm", next_row_warm_);
    archive.sync("control_line_pending", control_line_pending_);
    archive.sync("source_at", source_at_);
    archive.sync("source_byte", source_byte_);
    archive.sync("source_bit", source_bit_);
    archive.sync("row_x", row_x_);
    archive.sync("row_repeat", row_repeat_);
    archive.sync("row_fraction", row_fraction_);
    archive.sync("row_visible", row_visible_);
    archive.sync("row_pen", row_pen_);
    archive.sync("pack", pack_);
    archive.sync("pack_count", pack_count_);
    archive.sync("pack_pen", pack_pen_);

    archive.sync("first_outputs", first_outputs_);
    archive.sync("screen_collisions", screen_collisions_);
    archive.sync("screen_collision_reads", screen_collision_reads_);
    archive.sync("collision_groups", collision_groups_);
    archive.sync("collision_read_groups", collision_read_groups_);
    archive.sync("video_groups", video_groups_);
    archive.sync("video_read_groups", video_read_groups_);
    archive.sync("bus_ticks", bus_ticks_);
    archive.sync("inner_ticks", inner_ticks_);
    archive.sync("inner_base", inner_base_);
    archive.sync("charged", charged_);
    archive.sync("source_bytes", source_bytes_);
    archive.sync("source_pixels", source_pixels_);
    archive.sync("output_pixels", output_pixels_);
    archive.sync("packet_ticks", packet_ticks_);
    archive.sync("builder_stall", builder_stall_);
    archive.sync("literal_excess", literal_excess_);
    archive.sync("literal_start", literal_start_);
    archive.sync("literal_run", literal_run_);
    archive.sync("repeat_seen", repeat_seen_);
    archive.sync("video_pixels", video_pixels_);
    archive.sync("video_words", video_words_);
    archive.sync("queue_primed", queue_primed_);
    archive.sync("display_granted", display_granted_);
    archive.sync("display_ticks", display_ticks_);
  });
}

} // namespace vitrine::devices
