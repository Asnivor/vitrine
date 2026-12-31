// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The registers are from Atari's "Technical Reference Manual: Tom & Jerry", its colour tables with them. How long a
// memory access takes and what the interrupts do to the bus are from Budfolk's Atari Jaguar Almanac.

#include "cores/jaguar/tom.h"

#include "common/least.h"
#include "cores/jaguar/board.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <span>

namespace vitrine::cores::jaguar {
namespace {

constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
constexpr int kLineInterruptTick = 630;
constexpr std::uint16_t kMemory1AtReset = 0x1861;
constexpr std::uint16_t kMemory2AtReset = 0x35CC;

// How much of a colour there is at full intensity: by cyan down and red across, 16 by 16. Green's lower half is its
// upper half the other way up, and blue is red's.
constexpr std::array<std::uint8_t, 256> kRed = {
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   //
    34,  34,  34,  34,  34,  34,  34,  34,  34,  34,  34,  34,  34,  34,  19,  0,   //
    68,  68,  68,  68,  68,  68,  68,  68,  68,  68,  68,  68,  64,  43,  21,  0,   //
    102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 95,  71,  47,  23,  0,   //
    135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 130, 104, 78,  52,  26,  0,   //
    169, 169, 169, 169, 169, 169, 169, 169, 169, 170, 141, 113, 85,  56,  28,  0,   //
    203, 203, 203, 203, 203, 203, 203, 203, 203, 183, 153, 122, 91,  61,  30,  0,   //
    237, 237, 237, 237, 237, 237, 237, 237, 230, 197, 164, 131, 98,  65,  32,  0,   //
    255, 255, 255, 255, 255, 255, 255, 255, 247, 214, 181, 148, 115, 82,  49,  17,  //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 235, 204, 173, 143, 112, 81,  51,  //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 227, 198, 170, 141, 113, 85,  //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 249, 223, 197, 171, 145, 119, //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 248, 224, 200, 177, 153, //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 252, 230, 208, 187, //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 240, 221, //
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
};
constexpr std::array<std::uint8_t, 128> kGreen = {
    0, 17, 34, 51, 68,  85,  102, 119, 136, 153, 170, 187, 204, 221, 238, 255, //
    0, 19, 38, 57, 77,  96,  115, 134, 154, 173, 192, 211, 231, 255, 255, 255, //
    0, 21, 43, 64, 86,  107, 129, 150, 172, 193, 215, 236, 255, 255, 255, 255, //
    0, 23, 47, 71, 95,  119, 142, 166, 190, 214, 238, 255, 255, 255, 255, 255, //
    0, 26, 52, 78, 104, 130, 156, 182, 208, 234, 255, 255, 255, 255, 255, 255, //
    0, 28, 56, 85, 113, 141, 170, 198, 226, 255, 255, 255, 255, 255, 255, 255, //
    0, 30, 61, 91, 122, 153, 183, 214, 244, 255, 255, 255, 255, 255, 255, 255, //
    0, 32, 65, 98, 131, 164, 197, 230, 255, 255, 255, 255, 255, 255, 255, 255,
};

constexpr std::uint32_t rgb(std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
  return 0xFF000000 | red << 16 | green << 8 | blue;
}

std::uint32_t cry_colour(std::size_t pixel) {
  const std::size_t cyan = pixel >> 12;
  const std::size_t red = pixel >> 8 & 15;
  const auto light = static_cast<std::uint32_t>(pixel & 0xFF);
  const auto part = [light](std::uint8_t full) { return full * light / 255; };
  const std::size_t row = cyan < 8 ? cyan : 15 - cyan;
  return rgb(part(kRed[cyan * 16 + red]), part(kGreen[row * 16 + red]), part(kRed[(15 - cyan) * 16 + red]));
}

// Five bits of red, five of blue, six of green.
std::uint32_t rgb16_colour(std::uint16_t pixel) {
  const auto five = [](std::uint32_t value) { return value << 3 | value >> 2; };
  const std::uint32_t green = pixel & 0x3FU;
  return rgb(five(pixel >> 11), green << 2 | green >> 4, five(pixel >> 6 & 31U));
}

} // namespace

Tom::Tom(Board& board, ObjectProcessor& objects, const Region& region)
    : board_(board), objects_(objects), region_(region), cry_(0x10000),
      pixels_(static_cast<std::size_t>(kShownTicks) * static_cast<std::size_t>(region.rows), 0xFF000000) {
  for (std::size_t pixel = 0; pixel < cry_.size(); ++pixel)
    cry_[pixel] = cry_colour(pixel);
}

void Tom::reset(std::int64_t time) {
  registers_.fill(0);
  registers_[kMemory1 / 2] = kMemory1AtReset;
  registers_[kMemory2 / 2] = kMemory2AtReset;
  registers_[kPeriod / 2] = static_cast<std::uint16_t>(region_.half_line - 1);
  registers_[kLines / 2] = static_cast<std::uint16_t>(region_.half_lines - 1);
  half_start_ = field_start_ = time;
  object_ticks_ = 0;
  line_ = 0;
  done_ = pending_ = enabled_ = 0;
  second_half_ = odd_field_ = field_shown_ = timer_runs_ = host_first_ = field_ended_ = false;
  boot_everywhere_ = true;
  std::ranges::fill(pixels_, 0xFF000000);
}

// ---- registers ----

std::uint16_t Tom::read(std::uint32_t offset, std::int64_t time) const {
  offset &= 0xFE;
  const std::int64_t into = std::max<std::int64_t>(time - half_start_, 0);
  switch (offset) {
  case 0x02:
    return reg(kMemory2);
  case 0x04:
    return static_cast<std::uint16_t>(std::min<std::int64_t>(into, half_line() - 1) | (second_half_ ? 0x400 : 0));
  case 0x06:
    return static_cast<std::uint16_t>(line_ | (odd_field_ ? 0x800 : 0));
  case 0x10:
  case 0x12:
  case 0x14:
  case 0x16:
    return objects_.object_word((offset - 0x10) / 2);
  case kPrescaler:
  case kDivider: {
    if (!timer_runs_)
      return reg(offset);
    const std::int64_t left = std::max<std::int64_t>(timer_ends_ - time, 0);
    const std::int64_t period = reg(kPrescaler) + std::int64_t{1};
    return static_cast<std::uint16_t>((offset == kPrescaler ? left % period : left / period) & 0xFFFF);
  }
  case 0xE0:
    return pending_;
  default: // the others can't be read; what comes is the first
    return reg(kMemory1);
  }
}

void Tom::write(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  offset &= 0xFE;
  if (offset == 0x04 || offset == 0x06)
    return; // the counters, for the chip's makers
  registers_[offset / 2] = value;
  switch (offset) {
  case kMemory1:
    boot_everywhere_ = false;
    break;
  case 0x20:
    objects_.write_list_low(value);
    break;
  case 0x22:
    objects_.write_list_high(value);
    break;
  case 0x26:
    add_object_work(objects_.write_flag((value & 1) != 0));
    break;
  case kPrescaler:
  case kDivider:
    if (reg(kPrescaler) == 0) {
      timer_runs_ = false;
    } else if (!timer_runs_) { // it ends at once, and goes on from there
      timer_runs_ = true;
      timer_ends_ = time;
    }
    break;
  case 0xE0:
    enabled_ = static_cast<std::uint8_t>(value & 0x1F);
    pending_ = static_cast<std::uint8_t>(pending_ & ~(value >> 8));
    break;
  case 0xE2:
    if (pending_ == 0)
      host_first_ = false;
    break;
  default:
    break;
  }
}

void Tom::raise(Interrupt which) {
  const unsigned bit = 1U << static_cast<unsigned>(which);
  if ((enabled_ & bit) == 0)
    return;
  pending_ = static_cast<std::uint8_t>(pending_ | bit);
  host_first_ = true;
}

int Tom::row_change_ticks() const {
  static constexpr std::array<int, 4> kTicks{7, 7, 5, 3};
  return kTicks[reg(kMemory1) >> 5 & 3];
}

int Tom::rom_ticks(int bytes) const {
  static constexpr std::array<int, 4> kTicks{10, 8, 6, 5};
  const int each = (reg(kMemory1) & 0x80) != 0 ? 2 : kTicks[reg(kMemory1) >> 3 & 3];
  const int width = 1 << (reg(kMemory1) >> 1 & 3);
  return each * std::max(1, bytes / width);
}

// ---- timing ----

int Tom::tick_of(std::uint32_t offset) const {
  const int value = reg(offset);
  return (value & 0x3FF) + ((value & 0x400) != 0 ? half_line() : 0);
}

bool Tom::display_in_half(std::uint32_t offset) const {
  return ((reg(offset) & 0x400) != 0) == second_half_ && (reg(offset) & 0x3FF) < half_line();
}

std::int64_t Tom::event_time(std::uint8_t event) const {
  if ((done_ & event) != 0 || !video_on())
    return kNever;
  switch (event) {
  case kFirstDisplay:
    return display_in_half(kDisplay1) ? half_start_ + (reg(kDisplay1) & 0x3FF) : kNever;
  case kSecondDisplay: // the same place twice is one beginning
    return display_in_half(kDisplay2) && (reg(kDisplay1) & 0x7FF) != (reg(kDisplay2) & 0x7FF)
               ? half_start_ + (reg(kDisplay2) & 0x3FF)
               : kNever;
  default:
    return line_ == (reg(kInterruptLine) & 0x7FF) ? half_start_ + std::min(kLineInterruptTick, half_line() - 1)
                                                  : kNever;
  }
}

std::int64_t Tom::next_event() const {
  std::int64_t next = half_start_ + half_line();
  if (timer_runs_)
    next = std::min(next, timer_ends_);
  return least(next, event_time(kFirstDisplay), event_time(kSecondDisplay), event_time(kLineInterrupt));
}

void Tom::run_to(std::int64_t time) {
  while (next_event() <= time) {
    const std::int64_t now = next_event();
    if (timer_runs_ && timer_ends_ == now) {
      timer_ends_ += (reg(kPrescaler) + std::int64_t{1}) * (reg(kDivider) + std::int64_t{1});
      raise(Interrupt::Timer);
      board_.gpu().interrupt(2);
      continue;
    }
    bool found = false;
    for (const std::uint8_t event : {kFirstDisplay, kSecondDisplay, kLineInterrupt}) {
      if (!found && event_time(event) == now) {
        done_ = static_cast<std::uint8_t>(done_ | event);
        do_event(event);
        found = true;
      }
    }
    if (!found)
      begin_half_line();
  }
}

void Tom::do_event(std::uint8_t event) {
  if (event == kLineInterrupt) {
    raise(Interrupt::Video);
  } else {
    begin_display(tick_of(event == kFirstDisplay ? kDisplay1 : kDisplay2));
  }
}

void Tom::begin_half_line() {
  half_start_ += half_line();
  done_ = 0;
  second_half_ = !second_half_;
  if (video_on()) {
    if (line_ >= (reg(kLines) & 0x7FF)) {
      line_ = static_cast<std::uint16_t>(first_count());
      odd_field_ = !odd_field_;
      field_ended_ = true;
      field_shown_ = false;
      field_start_ = half_start_;
    } else {
      ++line_;
    }
    if (!second_half_)
      begin_row();
  } else if (half_start_ - field_start_ >= std::int64_t{region_.half_line} * region_.half_lines) {
    field_ended_ = true; // without a picture, the time of one
    field_start_ = half_start_;
    std::ranges::fill(pixels_, 0xFF000000);
  }
  if (!video_on())
    line_ = static_cast<std::uint16_t>(first_count());
}

int Tom::first_count() const { return (reg(kLines) & 1) != 0 && second_half_ ? 1 : 0; }

// ---- the picture ----

void Tom::begin_row() {
  const int row = line_ / 2 - region_.first_row;
  if (row < 0 || row >= region_.rows)
    return;
  if (!field_shown_) {
    field_shown_ = true;
    dot_ = (reg(kMode) >> 9 & 7) + 1;
    width_ = kShownTicks / dot_;
  }
  const bool blank = line_ < (reg(kLineBlankEnds) & 0x7FF) || line_ >= (reg(kLineBlankBegins) & 0x7FF);
  const std::uint32_t border =
      blank ? 0xFF000000 : rgb(reg(kBorder1) & 0xFFU, reg(kBorder1) >> 8U, reg(kBorder2) & 0xFFU);
  const auto shown = std::span(pixels_).subspan(static_cast<std::size_t>(row) * kShownTicks, kShownTicks);
  std::ranges::fill(shown, border);
}

void Tom::begin_display(int tick) {
  if (line_ < (reg(kFirstLine) & 0x7FF) || line_ >= (reg(kLastLine) & 0x7FF))
    return;
  if (objects_.waiting())
    return; // the GPU hasn't let it go on, and this line is lost
  const int first = std::min(tick_of(kDisplay1), tick_of(kDisplay2));
  const int second = std::max(tick_of(kDisplay1), tick_of(kDisplay2));
  const int line = 2 * half_line();
  const bool twice = first != second && second < line;
  objects_.swap_buffers();
  show(tick, twice && tick == first ? second : line);
  if ((reg(kMode) & 0x80) != 0 && (reg(kMode) & 6) != 2)
    objects_.clear(reg(kBackground));
  const int limit = !twice ? line : tick == first ? second - first : line - second + first;
  object_ticks_ = 0; // whatever was left of the last line doesn't come any more
  add_object_work(objects_.begin(line_, second_half_, (reg(kLines) & 1) == 0, limit));
}

std::uint32_t Tom::colour(std::uint16_t pixel) const {
  const unsigned mode = reg(kMode) >> 1 & 3;
  if (mode == 2)
    return rgb(pixel >> 8U, pixel & 0xFFU, 0);
  if (mode == 3)
    return rgb16_colour(pixel); // whatever the bit for mixed pixels says: Rayman sets it with plain RGB ones
  return (reg(kMode) & 0x100) != 0 && (pixel & 1) != 0 ? rgb16_colour(pixel) : cry_[pixel];
}

void Tom::show(int tick, int end) {
  const int row = line_ / 2 - region_.first_row;
  if (row < 0 || row >= region_.rows)
    return;
  end = least(end, tick_of(kDisplayEnds), tick_of(kBlankBegins));
  const int begin = std::max(tick, tick_of(kBlankEnds));
  const int dot = (reg(kMode) >> 9 & 7) + 1;
  const bool wide = (reg(kMode) & 6) == 2;
  const int count = wide ? ObjectProcessor::kLineWords / 2 : ObjectProcessor::kLineWords;
  std::uint32_t* to = pixels_.data() + static_cast<std::ptrdiff_t>(row) * kShownTicks;
  const ObjectProcessor::Line& line = objects_.front();
  for (int x = std::max(0, (begin - region_.first_tick) / dot_); x < width_; ++x) {
    const int at = region_.first_tick + x * dot_ + dot_ / 2;
    if (at < begin)
      continue;
    const int index = (at - tick) / dot;
    if (at >= end || index >= count)
      break;
    if (wide) {
      const auto low = static_cast<std::size_t>(index) * 2;
      to[x] = rgb(line[low] & 0xFFU, line[low] >> 8U, line[low + 1] & 0xFFU);
    } else {
      to[x] = colour(line[static_cast<std::size_t>(index)]);
    }
  }
}

// ---- the object processor's share of the bus ----

void Tom::add_object_work(const ObjectProcessor::Outcome& outcome) {
  object_ticks_ += outcome.ticks;
  if (outcome.calls_gpu)
    board_.gpu().interrupt(3);
  if (outcome.calls_host)
    raise(Interrupt::Object);
}

int Tom::take_object_ticks(int most) {
  const int taken = std::min(object_ticks_, most);
  object_ticks_ -= taken;
  return taken;
}

void Tom::sync_state(emu::StateArchive& archive) {
  archive.section("jaguar_tom", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("half_start", half_start_);
    archive.sync("field_start", field_start_);
    archive.sync("timer_ends", timer_ends_);
    archive.sync("object_ticks", object_ticks_);
    archive.sync("width", width_);
    archive.sync("dot", dot_);
    archive.sync("line", line_);
    archive.sync("done", done_);
    archive.sync("pending", pending_);
    archive.sync("enabled", enabled_);
    archive.sync("second_half", second_half_);
    archive.sync("odd_field", odd_field_);
    archive.sync("field_shown", field_shown_);
    archive.sync("timer_runs", timer_runs_);
    archive.sync("host_first", host_first_);
    archive.sync("field_ended", field_ended_);
    archive.sync("boot_everywhere", boot_everywhere_);
    archive.sync_array("pixels", std::span(pixels_));
  });
}

} // namespace vitrine::cores::jaguar
