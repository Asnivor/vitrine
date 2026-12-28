// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/suzy_inline.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// How long Suzy needs for a row of a sprite. She fetches the source in bursts of four bytes, unpacks it into a queue of
// dots, and writes the dots to the picture and the collision buffer in groups of eight. These go on side by side, so a
// row takes as long as the slower of the memory's work (`bus_ticks_`) and her own (`inner_ticks_`).

#include "devices/soc/atari_lynx/suzy.h"
#include "devices/soc/atari_lynx/suzy_ticks.h"

#include <algorithm>
#include <bit>

namespace vitrine::devices {
namespace {

using namespace suzy_ticks;

constexpr unsigned kGroups = 32;
constexpr int kBackground = 0; // a type of sprite

unsigned count(std::uint32_t groups) { return static_cast<unsigned>(std::popcount(groups)); }

} // namespace

unsigned Suzy::give_bus(unsigned& ticks, unsigned stolen) {
  display_ticks_ += stolen;
  if (display_ticks_ == 0) {
    return ticks;
  }
  const bool painting = phase_ == Phase::kRowPaint;
  const bool expansion_grant =
      painting && is_enlarged() && static_cast<std::uint16_t>(r_[kSprdline] - r_[kTmpadr]) <= 1;
  const bool merger_grant = painting && !row_drawn_ && video_pixels_ > 0 && video_pixels_ % 8 == 0;
  if (expansion_grant || merger_grant) {
    return give_bus_at_group(ticks, expansion_grant);
  }
  if (painting && !row_drawn_) {
    return ticks; // it has to wait
  }
  const unsigned own = ticks;
  const unsigned granted = std::min(display_ticks_, kDisplayBurst);
  const bool first_of_literal_1 =
      painting && row_drawn_ && !display_granted_ && is_full_size() && is_literal() && bits_per_pixel() == 1;
  const bool between_rows = phase_ != Phase::kIdle && !painting && !row_drawn_;
  display_ticks_ -= granted;
  ticks += granted + (between_rows || first_of_literal_1 ? kGrantOverhead : 0);
  if (!painting) {
    return own;
  }
  display_granted_ = true;
  const unsigned overlap = granted * kDisplayOverlap / kDisplayBurst;
  if (overlap > 0) {
    charge_bus(overlap);
  }
  return own + overlap;
}

// The display is let in where a group of dots ends, or where an enlarged sprite's source has run out.
unsigned Suzy::give_bus_at_group(unsigned& ticks, bool expansion_grant) {
  const unsigned own = ticks;
  if (!expansion_grant) {
    const unsigned granted = std::min(display_ticks_, kDisplayBurst);
    display_ticks_ -= granted;
    display_granted_ = true;
    ticks += granted + kGrantOverhead;
    return own;
  }
  unsigned remaining = static_cast<unsigned>(std::max(row_repeat_, 0));
  if (!is_literal() && pack_ == Pack::kRle) {
    remaining += pack_count_;
  }
  constexpr unsigned kQueueWords = 8;
  const unsigned full_words = std::min(kQueueWords, (remaining + 1) / 2);
  const bool turns =
      output_pixels_ >= kPixelQueue && (output_pixels_ % kPixelQueue + remaining >= kPixelQueue ||
                                        (output_pixels_ > kPixelQueue && output_pixels_ % kPixelQueue == 0));
  const unsigned queue_window = turns ? 0 : std::min((kQueueWords - full_words) * 2, remaining * 2);
  const unsigned window = std::max(queue_window, source_window());
  if (window == 0) {
    return ticks;
  }
  const unsigned granted = std::min(display_ticks_, kDisplayBurst);
  display_ticks_ -= granted;
  display_granted_ = true;
  ticks += granted;
  if (is_literal() && bits_per_pixel() == 4 && is_enlarged() && !queue_primed_ && window < kGrantOverhead) {
    ticks += kGrantOverhead - window;
  }
  return own + std::min(granted, window);
}

// How long what is in the unpacker already keeps her busy.
unsigned Suzy::source_window() const {
  const bool literal = is_literal();
  const auto bits = static_cast<unsigned>(bits_per_pixel());
  const bool light = bits < 4 || !literal || is_enlarged();
  if (!light || (row_repeat_ != 0 && literal) || source_at_ == r_[kSprdline]) {
    return 0;
  }
  const unsigned line_bytes = static_cast<std::uint16_t>(r_[kSprdline] - source_at_ - 1);
  const unsigned bytes = std::min((4 - source_bytes_ % 4) % 4, line_bytes);
  const unsigned source_bits = static_cast<unsigned>(std::max(source_bit_ + 1, 0)) + bytes * 8;
  const unsigned values = source_bits > 0 ? (source_bits - 1) / bits : 0;
  if (literal && bits == 4 && is_enlarged() && first_outputs_ <= kPixelQueue + kMergeGroup) {
    const unsigned outputs = (row_fraction_ + values * r_[kSprhsiz]) >> 8;
    const unsigned to_group = kMergeGroup - output_pixels_ % kMergeGroup;
    return outputs >= to_group ? to_group * 2 : 0;
  }
  const unsigned window = pixel_ticks(values, literal ? static_cast<int>(bits) : 0);
  return literal && bits == 2 ? std::min(window, kSourceBurst) : window;
}

void Suzy::settle_row() {
  constexpr int kXor = 6;
  unsigned ticks = std::max(bus_ticks_, inner_ticks_);
  if (record_row_ > 0 && is_literal() && bits_per_pixel() == 4 && sprite_type() == kXor && is_enlarged()) {
    ticks += (output_pixels_ + 1) / 2 * kXorByte;
  }
  if (ticks > charged_) {
    charge(ticks - charged_);
    charged_ = ticks;
  }
}

void Suzy::charge_bus(unsigned ticks) {
  bus_ticks_ += ticks;
  settle_row();
}

void Suzy::time_pixels(unsigned pixels, int literal_bits) {
  inner_ticks_ = inner_base_ + pixel_ticks(pixels, literal_bits) + packet_ticks_;
  settle_row();
}

void Suzy::time_2_bits() {
  inner_ticks_ =
      inner_base_ + std::max(source_pixels_, output_pixels_) * 2 + source_pixels_ * 2 / kUnpackerBits + packet_ticks_;
  settle_row();
}

void Suzy::time_3_bits() {
  inner_ticks_ = inner_base_ + std::max(source_pixels_, output_pixels_) * 2 + source_pixels_ / 4 + packet_ticks_;
  settle_row();
}

void Suzy::time_4_bits() {
  const bool packed = !is_literal();
  if (!packed) {
    unsigned source = (source_pixels_ * kPixelPair + 1) / 2;
    if (is_warm() && video_pixels_ > 0 && source >= kLiteral4Overlap) {
      source -= kLiteral4Overlap;
    }
    const unsigned output = is_enlarged() && output_pixels_ > source_pixels_
                                ? kLiteral4Upscale + output_pixels_ * 2
                                : kVisibleRow + (source_bytes_ + kSourceQueueBytes) / kSourceQueueBytes +
                                      (output_pixels_ * kPixelPair + 1) / 2;
    inner_ticks_ = std::max(source, output) + packet_ticks_;
  }
  const std::uint32_t groups = collision_groups_ | collision_read_groups_;
  if (groups != 0) {
    unsigned ticks = collision_ticks();
    if (packed) {
      ticks += (groups & 1) == 0 ? kCollisionClear : kPackedCollisionHandoff;
    }
    inner_ticks_ = std::max(inner_ticks_, ticks);
  }
  settle_row();
}

unsigned Suzy::collision_ticks() const {
  const unsigned whole = video_pixels_ / 8;
  const std::uint32_t whole_groups = whole >= kGroups ? ~0U : (1U << whole) - 1;
  const unsigned ticks =
      kLiteral4Collision + output_pixels_ * 2 + count(collision_groups_ | collision_read_groups_) * kCollisionGroup;
  return sprite_type() == kBackground ? ticks : ticks + count(collision_groups_ & whole_groups) * kCollisionMerge;
}

void Suzy::take_back_clipped_pixel() {
  if (!is_warm() || inner_ticks_ < 2) {
    return;
  }
  // What finds a dot off the screen takes it before the bytes are built.
  const unsigned before = std::max(bus_ticks_, inner_ticks_);
  inner_ticks_ -= 2;
  const unsigned given_back = before - std::max(bus_ticks_, inner_ticks_);
  charged_ -= given_back;
  debt_ -= given_back;
}

void Suzy::time_collisions(int dx) {
  if (bits_per_pixel() == 4 || (collision_groups_ | collision_read_groups_) == 0) {
    return;
  }
  inner_ticks_ = std::max(inner_ticks_, collision_ticks());
  settle_row();
  if (is_literal() && is_enlarged() && sprite_type() != kBackground && row_visible_) {
    const int start = row_x_ - dx * static_cast<int>(output_pixels_);
    const int first = dx > 0 ? std::max(start, 0) : std::min(start, kWidth - 1);
    if (first % 2 != 0) {
      charge(kCollisionDetect / 2 + kLiteral1HalfPair);
    }
  }
}

unsigned Suzy::literal_packet_ticks(bool finishing) const {
  if (repeat_seen_) {
    return 0;
  }
  const unsigned packets = packet_ticks_ / 2;
  unsigned ticks = kPackedReadiness + pixel_ticks(source_pixels_, 0) + packets;
  // The packets' heads fill the time in which the queue would be idle.
  if ((!finishing || output_pixels_ % 8 == 0) && packets < kPixelQueue) {
    ticks -= kPixelQueue - packets;
  }
  return ticks;
}

void Suzy::time_packed() {
  const unsigned output = kPackedReadiness + output_pixels_ * 2 + packet_ticks_ + builder_stall_;
  inner_ticks_ = std::max(output, literal_packet_ticks(false));
  settle_row();
}

void Suzy::end_literal_run() {
  if (!literal_run_) {
    return;
  }
  if (repeat_seen_ && literal_excess_ > 0) {
    const auto excess = static_cast<unsigned>(literal_excess_);
    const unsigned free_words = 8 - (output_pixels_ % kPixelQueue + 1) / 2;
    const unsigned headroom = literal_start_ == 0 ? 9 : 8;
    if ((video_pixels_ == 0 || excess > headroom) && excess > free_words) {
      builder_stall_ += excess - free_words;
    }
  }
  literal_excess_ = 0;
  literal_start_ = 0;
  literal_run_ = false;
  time_packed();
}

void Suzy::finish_packed_row() {
  end_literal_run();
  const unsigned phase = output_pixels_ % 8;
  if (!repeat_seen_ && display_granted_) {
    const unsigned packets = packet_ticks_ / 2;
    unsigned recovery = kDisplayBurst + kGrantOverhead + packets;
    if (phase == 0 && packets < kPixelQueue) {
      recovery -= (kPixelQueue - packets) / 2;
    }
    charge_bus(recovery);
  }
  unsigned ending = 0;
  if (phase != 0) {
    ending = phase % 2 != 0 ? phase + 1 : phase - 2;
  }
  const unsigned output = kPackedReadiness + output_pixels_ * 2 + packet_ticks_ + builder_stall_ + ending;
  inner_ticks_ = std::max(output, literal_packet_ticks(true));
  settle_row();
}

void Suzy::clear_row() {
  collision_groups_ = 0;
  collision_read_groups_ = 0;
  video_groups_ = 0;
  video_read_groups_ = 0;
  bus_ticks_ = 0;
  inner_ticks_ = 0;
  inner_base_ = 0;
  charged_ = 0;
  source_bytes_ = 0;
  source_pixels_ = 0;
  output_pixels_ = 0;
  packet_ticks_ = 0;
  repeat_seen_ = false;
  literal_excess_ = 0;
  builder_stall_ = 0;
  literal_start_ = 0;
  literal_run_ = false;
  video_pixels_ = 0;
  video_words_ = 0;
  display_granted_ = false;
}

void Suzy::begin_row(bool visible, bool drawn, bool reaches_end) {
  clear_row();
  if (!drawn) {
    inner_ticks_ = kClippedRow;
    settle_row();
    return;
  }
  const bool literal = is_literal();
  const int bits = bits_per_pixel();
  const bool goes_on = record_row_ > 0 || next_row_warm_ || (literal && bits == 1 && row_drawn_);
  const bool packed_goes_on = !literal && (record_row_ > 0 || ((row_drawn_ || next_row_warm_) && is_full_size()));
  if (packed_goes_on) {
    bus_ticks_ = kPackedRowBus;
    inner_base_ = kPackedRowInner;
  } else if (literal && goes_on && (bits == 1 || bits == 3 || reaches_end)) {
    inner_base_ = kLiteralRow;
  }
  inner_ticks_ = inner_base_;
  if (visible && !packed_goes_on) {
    bus_ticks_ += kVisibleRow;
  }
  settle_row();
}

void Suzy::count_source_byte() {
  if (source_bytes_ % 4 == 0) {
    charge_bus(kSourceBurst);
  }
  ++source_bytes_;
  if (is_literal() && bits_per_pixel() == 4 && is_warm() && source_bytes_ > kSourceQueueBytes &&
      source_bytes_ % kSourceQueueBytes == 0) {
    charge_bus(kSourceTurnover);
  }
}

unsigned Suzy::pixel_ticks(unsigned pixels, int literal_bits) const {
  constexpr unsigned kFew = 3;
  if (literal_bits == 1 && is_warm()) {
    return pixels <= kFew ? 0 : pixels / 2 * kLiteral1Pair;
  }
  return (pixels * kPixelPair + 1) / 2;
}

void Suzy::count_source_pixel(int literal_bits) {
  ++source_pixels_;
  const bool goes_on = record_row_ > 0 || next_row_warm_;
  if (literal_bits == 0 && is_warm() && is_full_size()) {
    time_packed();
  } else if (literal_bits == 3 && goes_on) {
    time_3_bits();
  } else if (literal_bits == 4 && is_warm()) {
    time_4_bits();
  } else if (literal_bits == 2 && inner_base_ == kLiteralRow && goes_on) {
    time_2_bits();
  } else if (source_pixels_ > output_pixels_) {
    time_pixels(source_pixels_, literal_bits);
  }
}

void Suzy::count_packet(bool literal, unsigned count) {
  if (!literal) {
    if (!repeat_seen_ && is_warm() && is_full_size()) {
      charge_bus(kVisibleRow);
    }
    repeat_seen_ = true;
    end_literal_run();
  } else {
    if (!literal_run_) {
      literal_start_ = output_pixels_;
    }
    const unsigned alone = 2 + (count * kPixelPair + 1) / 2;
    literal_excess_ += static_cast<int>(alone) - static_cast<int>(kPacket + count * 2);
    literal_run_ = true;
  }
  if (record_row_ > 0 && is_enlarged()) {
    const bool second = packet_ticks_ % kScaledPacketPair == kScaledPacket;
    packet_ticks_ += second ? kScaledPacketPair - kScaledPacket : kScaledPacket;
  } else {
    packet_ticks_ += kPacket;
  }
  if (is_warm() && is_full_size()) {
    time_packed();
  } else {
    time_pixels(std::max(source_pixels_, output_pixels_), 0);
  }
}

void Suzy::count_output_pixel(int literal_bits) {
  ++output_pixels_;
  const bool goes_on = record_row_ > 0 || next_row_warm_;
  if (literal_bits == 0 && is_warm() && is_full_size()) {
    time_packed();
  } else if (literal_bits == 4 && is_warm()) {
    time_4_bits();
  } else if (literal_bits == 2 && inner_base_ == kLiteralRow && goes_on) {
    time_2_bits();
  } else if (output_pixels_ > source_pixels_) {
    if (literal_bits == 3 && goes_on) {
      time_3_bits();
    } else {
      time_pixels(output_pixels_, literal_bits);
    }
  }
}

// A dot that goes into the picture, or one that is transparent, for which its byte has to be read (`read_only`).
void Suzy::count_video_pixel(int literal_bits, bool read_only) {
  const bool by_words = literal_bits > 1;
  const unsigned group = by_words ? video_words_ / 4 : ((literal_bits == 1 ? output_pixels_ : video_pixels_) - 1) / 8;
  if (group >= kGroups) {
    return;
  }
  const std::uint32_t bit = 1U << group;
  std::uint32_t& own = read_only ? video_read_groups_ : video_groups_;
  const std::uint32_t other = read_only ? video_groups_ : video_read_groups_;
  if ((own & bit) != 0) {
    return;
  }
  own |= bit;
  const bool first_of_1 = literal_bits == 1 && own == 1 && other == 0;
  if (!first_of_1 && !by_words) {
    const unsigned alone = read_only ? kVideoRead : kVideoWrite;
    charge_bus((other & bit) != 0 ? kVideoMerge : alone);
  }
}

void Suzy::count_collision(bool read_only) {
  const unsigned group = (video_pixels_ - 1) / 8;
  std::uint32_t& groups = read_only ? collision_read_groups_ : collision_groups_;
  if (group < kGroups && (groups & 1U << group) == 0) {
    groups |= 1U << group;
    if (bits_per_pixel() == 4) {
      time_4_bits();
    }
  }
}

void Suzy::charge_collision(unsigned ticks, int literal_bits) {
  if (literal_bits > 0 && literal_bits < 4 && is_enlarged() &&
      count(screen_collisions_ | screen_collision_reads_) > count(collision_groups_ | collision_read_groups_)) {
    return;
  }
  charge_bus(literal_bits == 0 ? ticks / 2 : ticks);
  time_4_bits();
}

void Suzy::charge_word() {
  constexpr unsigned kFirst = 4;
  constexpr unsigned kNext = 2;
  charge_bus(video_words_ % 4 == 0 ? kFirst : kNext);
  ++video_words_;
}

} // namespace vitrine::devices
