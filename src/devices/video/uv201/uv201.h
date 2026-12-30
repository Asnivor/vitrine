// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/vidbrain/uv201.cpp, uv201.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A C++ class template over its machine, with a beam of its own instead of MAME's screen and timers. The picture is
//   one field, which the next draws over.

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// VideoBrain's UV201 video chip, with the UV202 beside it that makes the CPU wait for the buses. It has no picture
// memory: up to sixteen objects, each a rectangle of one colour's dots anywhere in memory, are fetched line by line as
// the beam comes to them, through a queue of ten bytes.
//
// Times are in cycles of the colour clock (3.58 MHz), which is a dot. Host is the machine:
//
//   std::uint8_t video_read(std::uint16_t address);  // the byte at 0000h-1FFFh of the video chip's 8K
//   void video_interrupt();                          // the interrupt line pulses
//   void horizontal_blank(bool on);
template <class Host>
class Uv201 {
public:
  static constexpr int kLineDots = 228;
  static constexpr int kOddLines = 263;
  static constexpr int kEvenLines = 262;
  static constexpr int kFrameLines = kOddLines + kEvenLines;
  static constexpr int kBlankLines = 21; // at the end of each field
  static constexpr int kBlankEnd = 33;
  static constexpr int kBlankStart = 222;
  static constexpr int kWidth = kBlankStart - kBlankEnd;
  static constexpr int kHeight = kOddLines - kBlankLines;

  explicit Uv201(Host& host) : host_(host) { picture_.fill(kBlack); }

  // The beam is at the start of `line` at `now`.
  void power_on(int line, std::int64_t now) {
    ram_.fill(0);
    interrupt_line_ = 0;
    modifier_ = 0;
    background_ = 0;
    command_ = 0;
    freeze_x_ = 0;
    freeze_y_ = 0;
    external_line_ = true;
    line_ = line;
    dot_ = 0;
    now_ = now;
    bus_free_ = now;
    gap_ends_ = 0;
    height_ = 0;
    reset();
  }
  // The reset line, which leaves the registers alone.
  void reset() {
    in_range_ = 0;
    fetch_ = Fetch::Idle;
    clear_queue();
  }

  [[nodiscard]] std::int64_t now() const { return now_; }
  [[nodiscard]] const std::uint32_t* pixels() const { return picture_.data(); }

  // ---- the registers, at 00h to FFh; the caller has run the chip to the access ----
  [[nodiscard]] std::uint8_t read(int address) const {
    if (address < static_cast<int>(kRamSize)) {
      return ram_[static_cast<std::size_t>(address)];
    }
    switch (address) {
    case 0xF8:
      return static_cast<std::uint8_t>(freeze_x_);
    case 0xF9:
      return static_cast<std::uint8_t>(freeze_y_);
    case 0xFA:
      return static_cast<std::uint8_t>((line_ < kOddLines ? 0x80 : 0) | ((field_line() >> 8) << 1) |
                                       (freeze_y_ >> 8));
    case 0xFB:
      return static_cast<std::uint8_t>(field_line());
    default:
      return 0xFF;
    }
  }
  void write(int address, std::uint8_t value) {
    if (address < static_cast<int>(kRamSize)) {
      ram_[static_cast<std::size_t>(address)] = value;
      return;
    }
    switch (address) {
    case 0xF0:
      interrupt_line_ = value;
      break;
    case 0xF2:
      modifier_ = colour_of(value);
      break;
    case 0xF5:
      background_ = colour_of(value);
      break;
    case 0xF7:
      command_ = value;
      break;
    default:
      break;
    }
  }
  // An output for the machine's use: here it selects a row of the keyboard.
  [[nodiscard]] bool keyboard_output() const { return (command_ & kKeyboard) != 0; }

  // The external interrupt line, which others pull down too. Its fall can freeze the beam's place.
  void set_external(bool level) {
    if (external_line_ && !level && (command_ & kFreeze) != 0) {
      freeze_y_ = field_line();
      freeze_x_ = dot_;
    }
    external_line_ = level;
  }

  // The CPU wants the video chip's buses, for a register of the chip's or for memory. Returns the cycles it must wait.
  int request_bus(bool registers) {
    // an access to a register lasts until the chip's divider by four comes round
    const auto stretch = [registers](int dot) { return registers ? 4 - ((dot + 1) & 3) : 0; };
    if (fetch_ == Fetch::Reading && (delay_ != 0 || !queue_full_)) {
      // the CPU has its turn after at least two of the fetcher's reads, in place of the next
      const int left = width_of(object_) - bytes_;
      const int reads = std::max(1, 2 - reads_in_turn_);
      const int remain = (delay_ + 1) + 3 * (std::min(reads, left) - 1);
      if (reads < left) {
        const int length = 3 + stretch(dot_ + remain);
        cpu_turn_in_ = reads;
        cpu_turn_length_ = length + 1;
        cpu_waits_ += length + 1;
        return remain + length;
      }
      const int length = 1 + 3 + stretch(dot_ + remain + 1);
      bus_free_ = std::max(bus_free_, now_ + remain + length);
      return remain + length;
    }
    const int length = 1 + 3 + stretch(dot_ + 1);
    bus_free_ = std::max(bus_free_, now_ + length);
    return length;
  }

  void run_to(std::int64_t end) {
    while (now_ < end) {
      cycle();
      ++now_;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("UV201", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("interrupt_line", interrupt_line_);
      archive.sync("modifier", modifier_);
      archive.sync("background", background_);
      archive.sync("command", command_);
      archive.sync("freeze_x", freeze_x_);
      archive.sync("freeze_y", freeze_y_);
      archive.sync("external_line", external_line_);
      archive.sync("now", now_);
      archive.sync("line", line_);
      archive.sync("dot", dot_);
      archive.sync("in_range", in_range_);
      archive.sync("height", height_);
      archive.sync("fetch", fetch_);
      archive.sync("object", object_);
      archive.sync("bytes", bytes_);
      archive.sync("pointer", pointer_);
      archive.sync("delay", delay_);
      archive.sync("fetch_start", fetch_start_);
      archive.sync("cpu_turn_in", cpu_turn_in_);
      archive.sync("cpu_turn_length", cpu_turn_length_);
      archive.sync("cpu_waits", cpu_waits_);
      archive.sync("reads_in_turn", reads_in_turn_);
      archive.sync("total", total_);
      archive.sync("bus_free", bus_free_);
      archive.sync("gap_ends", gap_ends_);
      for (Run& run : queue_) {
        sync_run(archive, run);
      }
      archive.sync("queue_head", queue_head_);
      archive.sync("queue_length", queue_length_);
      archive.sync("queue_full", queue_full_);
      sync_run(archive, drawn_);
      archive.sync("dots_left", dots_left_);
      archive.sync("dots_drawn", dots_drawn_);
      archive.sync_array("picture", std::span(picture_));
    });
  }

private:
  static constexpr std::uint32_t kBlack = 0xFF000000u;
  static constexpr int kObjects = 16;
  static constexpr std::size_t kRamSize = 0x90;
  static constexpr std::size_t kQueueSize = 10;
  static constexpr std::uint8_t kGap = 0xFF; // a run of background, in place of a colour
  // The first object's bytes need this long to reach the queue, even after the CPU has had the bus. A place of 0 is the
  // visible line's start: the software shows it, whose pictures are then in the middle and whose lines all fit.
  static constexpr int kFetchLead = 27;
  static constexpr int kFetchStart = kBlankEnd - kFetchLead;

  // The RAM's rows of sixteen. An object's place in the list picks its Y and, in the high byte, its order in X: the
  // row's column that has the rest.
  static constexpr std::size_t kPointerLow = 0x00;
  static constexpr std::size_t kPointerHigh = 0x10; // and the colour in bits 5-7
  static constexpr std::size_t kWidthRow = 0x20;    // bytes across, intensity in bit 6, bit 7 one byte all across
  static constexpr std::size_t kHeightRow = 0x30;
  static constexpr std::size_t kXRow = 0x40;
  static constexpr std::size_t kYLowA = 0x50;
  static constexpr std::size_t kYLowB = 0x60;
  static constexpr std::size_t kYHighA = 0x70;
  static constexpr std::size_t kYHighB = 0x80;

  // The command register.
  static constexpr std::uint8_t kZoomX = 0x01;
  static constexpr std::uint8_t kFreeze = 0x02;
  static constexpr std::uint8_t kEnable = 0x04;
  static constexpr std::uint8_t kInterrupt = 0x08;
  static constexpr std::uint8_t kKeyboard = 0x10;
  static constexpr std::uint8_t kZoomY = 0x20;
  static constexpr std::uint8_t kListA = 0x40;
  static constexpr std::uint8_t kInterruptHigh = 0x80; // the line's ninth bit

  enum class Fetch : std::uint8_t { Idle, Waiting, Reading };

  // What is to be drawn: a byte's eight dots, or a gap up to a place on the line.
  struct Run {
    std::uint8_t length = 0;
    std::uint8_t dots = 0;
    std::uint8_t colour = 0;
  };
  static void sync_run(emu::StateArchive& archive, Run& run) {
    archive.sync("length", run.length);
    archive.sync("dots", run.dots);
    archive.sync("colour", run.colour);
  }

  // Red, green, blue and an intensity; the other intensity bit has no pin.
  static std::uint8_t colour_of(std::uint8_t value) {
    return static_cast<std::uint8_t>((value & 0x07) | ((value & 0x10) >> 1));
  }
  static std::uint32_t rgb(int colour) {
    const std::uint32_t off = (colour & 8) != 0 ? 0x55 : 0x00;
    const std::uint32_t on = (colour & 8) != 0 ? 0xFF : 0xAA;
    return kBlack | (((colour & 1) != 0 ? on : off) << 16) | (((colour & 2) != 0 ? on : off) << 8) |
           ((colour & 4) != 0 ? on : off);
  }

  [[nodiscard]] int field_line() const { return line_ < kOddLines ? line_ : line_ - kOddLines; }
  [[nodiscard]] int interrupt_at() const { return ((command_ & kInterruptHigh) << 1) | interrupt_line_; }

  // ---- the objects ----
  [[nodiscard]] std::uint8_t field(std::size_t row, int index) const {
    return ram_[row + static_cast<std::size_t>(index)];
  }
  [[nodiscard]] std::uint8_t y_high(int object) const {
    return field((command_ & kListA) != 0 ? kYHighA : kYHighB, object);
  }
  [[nodiscard]] int column_of(int object) const { return y_high(object) & 0x0F; }
  [[nodiscard]] int y_of(int object) const {
    return ((y_high(object) & 0x80) << 1) | field((command_ & kListA) != 0 ? kYLowA : kYLowB, object);
  }
  [[nodiscard]] int width_of(int object) const {
    const int width = field(kWidthRow, column_of(object)) & 0x1F;
    return width != 0 ? width : 32;
  }
  [[nodiscard]] int next_object(int from) const {
    while (from < kObjects && ((in_range_ >> from) & 1) == 0) {
      ++from;
    }
    return from;
  }

  // ---- the queue ----
  void clear_queue() {
    queue_head_ = 0;
    queue_length_ = 0;
    queue_full_ = false;
    dots_left_ = 0;
    dots_drawn_ = 0;
  }
  void push(Run run) {
    queue_[(queue_head_ + queue_length_) % kQueueSize] = run;
    if (++queue_length_ == kQueueSize) {
      queue_full_ = true;
    }
  }
  bool pop() {
    if (queue_length_ == 0) {
      return false;
    }
    drawn_ = queue_[queue_head_];
    queue_head_ = static_cast<std::uint8_t>((queue_head_ + 1) % kQueueSize);
    if (--queue_length_ <= kQueueSize - 2) {
      queue_full_ = false;
    }
    return true;
  }
  // The background before the object, if there is any.
  void push_gap() {
    const std::uint8_t x = field(kXRow, column_of(object_));
    if (x > gap_ends_) {
      push({x, 0, kGap});
      gap_ends_ = x;
    }
  }

  // ---- the fetcher ----
  void start_fetching() {
    object_ = next_object(0);
    if (object_ == kObjects) {
      return;
    }
    const bool gap = field(kXRow, column_of(object_)) > gap_ends_;
    int cycles = (object_ & 7) + 17;
    cycles += cycles & 1;
    cycles += gap ? 2 : 0;
    total_ = cycles + (width_of(object_) == 1 && !gap ? 2 : 0);
    fetch_ = Fetch::Waiting;
    delay_ = cycles;
  }
  // The next object of the line: its first read is timed from the first of the one before.
  void next_fetch() {
    const int width = width_of(object_);
    object_ = next_object(object_ + 1);
    if (object_ == kObjects) {
      fetch_ = Fetch::Idle;
      return;
    }
    int cycles = 3 * width + cpu_waits_ + 15;
    cycles += cycles & 1;
    total_ += cycles;
    if (total_ == 46) {
      total_ += 2;
    }
    const int offset = total_ > 48 ? total_ & 2 : 0;
    cycles += offset;
    total_ += offset;
    if (field(kXRow, column_of(object_)) > gap_ends_) {
      cycles += 2;
      total_ += 2;
    }
    fetch_ = Fetch::Waiting;
    delay_ = static_cast<int>(std::max<std::int64_t>(0, fetch_start_ + cycles - now_ - 1));
  }
  void end_object() {
    const int column = column_of(object_);
    const int odd_line = field_line() & 1;
    if (((odd_line ^ (height_ >> object_) ^ ((command_ & kZoomY) != 0 ? 1 : 0)) & 1) == 0) {
      return;
    }
    std::uint8_t& high = ram_[kPointerHigh + static_cast<std::size_t>(column)];
    ram_[kPointerLow + static_cast<std::size_t>(column)] = static_cast<std::uint8_t>(pointer_);
    high = static_cast<std::uint8_t>((high & 0xE0) | ((pointer_ >> 8) & 0x1F));
    set_height_line(object_, odd_line);

    std::uint8_t& height = ram_[kHeightRow + static_cast<std::size_t>(column)];
    const int left = (height - 1) & 0x3F;
    height = static_cast<std::uint8_t>((height & 0xC0) | left);
    if (left == 0) {
      in_range_ &= ~(1 << object_);
    }
  }
  // The parity of the line on which the object last moved on.
  void set_height_line(int object, int odd_line) { height_ = (height_ & ~(1 << object)) | (odd_line << object); }

  void fetch_cycle() {
    if (fetch_ == Fetch::Idle) {
      return;
    }
    if (fetch_ == Fetch::Waiting && delay_ <= 2 && !queue_full_) {
      push_gap(); // the chip makes it by itself, without the bus
    }
    if (delay_ != 0) {
      --delay_;
      return;
    }
    if (queue_full_ || now_ < bus_free_) {
      return;
    }
    const int column = column_of(object_);
    const std::uint8_t pointer_high = field(kPointerHigh, column);
    if (fetch_ == Fetch::Waiting) {
      push_gap();
      pointer_ = ((pointer_high << 8) | field(kPointerLow, column)) & 0x1FFF;
      bytes_ = 0;
      delay_ = 2;
      fetch_start_ = now_;
      cpu_turn_in_ = 0;
      cpu_turn_length_ = 0;
      cpu_waits_ = 0;
      reads_in_turn_ = 2;
      fetch_ = Fetch::Reading;
      return;
    }

    const std::uint8_t across = field(kWidthRow, column);
    const int colour = ((across & 0x40) >> 3) | ((pointer_high & 0x20) >> 3) | ((pointer_high & 0x40) >> 5) |
                       ((pointer_high & 0x80) >> 7);
    const bool last = ++bytes_ == width_of(object_);
    push({8, host_.video_read(static_cast<std::uint16_t>(pointer_)), static_cast<std::uint8_t>(colour)});
    gap_ends_ += 8;
    if ((across & 0x80) == 0 || last) {
      pointer_ = (pointer_ + 1) & 0x1FFF;
    }
    if (last) {
      end_object();
      next_fetch();
      return;
    }
    delay_ = 2;
    ++reads_in_turn_;
    if (cpu_turn_in_ != 0 && --cpu_turn_in_ == 0) {
      delay_ += cpu_turn_length_;
      reads_in_turn_ = 0;
    }
  }

  // ---- the beam ----
  int draw_dot() {
    const int zoom = (command_ & kZoomX) != 0 ? 2 : 1;
    while (dots_left_ == 0) {
      if (!pop()) {
        ++dots_drawn_;
        return background_;
      }
      // a gap ends at a place on the line, so the dots drawn while the queue was empty count towards it
      dots_left_ = drawn_.colour == kGap ? std::max(0, drawn_.length * zoom - dots_drawn_) : 8 * zoom;
    }
    int colour = background_;
    if (drawn_.colour != kGap && ((drawn_.dots >> ((dots_left_ - 1) / zoom)) & 1) != 0) {
      colour = drawn_.colour;
    }
    --dots_left_;
    ++dots_drawn_;
    return colour;
  }

  void cycle() {
    const int y = field_line();
    const bool blank = y >= (line_ < kOddLines ? kOddLines : kEvenLines) - kBlankLines;
    if (dot_ == 0) {
      if (y == interrupt_at() && (command_ & kInterrupt) != 0 && (command_ & kFreeze) == 0) {
        freeze_y_ = y;
        host_.video_interrupt();
      }
    } else if (dot_ == kBlankStart) {
      host_.horizontal_blank(true);
      prepare_line();
    } else if (dot_ == kBlankEnd) {
      host_.horizontal_blank(false);
    } else if (dot_ == kFetchStart) {
      if (blank) {
        fetch_ = Fetch::Idle;
      } else if (fetch_ == Fetch::Idle && (command_ & kEnable) != 0) {
        start_fetching();
      }
    }

    fetch_cycle();

    if (!blank && dot_ >= kBlankEnd && dot_ < kBlankStart) {
      const int colour = draw_dot();
      picture_[static_cast<std::size_t>(y * kWidth + dot_ - kBlankEnd)] =
          (command_ & kEnable) != 0 ? rgb(colour ^ modifier_) : kBlack;
    }
    if (++dot_ == kLineDots) {
      dot_ = 0;
      line_ = (line_ + 1) % kFrameLines;
    }
  }

  // At the end of a line: which objects start on the next?
  void prepare_line() {
    const int odd_line = field_line() & 1;
    const int next = (line_ + 1) % kFrameLines;
    const int next_y = next < kOddLines ? next : next - kOddLines;
    clear_queue();
    gap_ends_ = 0;
    if (next_y == 0) {
      in_range_ = 0;
    }
    for (int object = 0; object < kObjects; ++object) {
      if (y_of(object) == next_y) {
        in_range_ |= 1 << object;
        set_height_line(object, odd_line);
      }
    }
  }

  Host& host_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint8_t interrupt_line_ = 0;
  std::uint8_t modifier_ = 0;
  std::uint8_t background_ = 0;
  std::uint8_t command_ = 0;
  int freeze_x_ = 0;
  int freeze_y_ = 0;
  bool external_line_ = true;

  std::int64_t now_ = 0;
  int line_ = 0; // of the whole frame, the odd field first
  int dot_ = 0;

  int in_range_ = 0; // a bit for each object the beam is in
  int height_ = 0;

  Fetch fetch_ = Fetch::Idle;
  int object_ = 0;
  int bytes_ = 0; // of the object's on this line, fetched
  int pointer_ = 0;
  int delay_ = 0;
  std::int64_t fetch_start_ = 0;
  int cpu_turn_in_ = 0; // reads until the CPU has the bus; 0: it doesn't want it
  int cpu_turn_length_ = 0;
  int cpu_waits_ = 0; // the cycles it has taken from this object
  int reads_in_turn_ = 0;
  int total_ = 0; // cycles of the line's schedule so far
  std::int64_t bus_free_ = 0; // when the CPU has done with the bus
  int gap_ends_ = 0;          // the place on the line that the queue reaches

  std::array<Run, kQueueSize> queue_{};
  std::uint8_t queue_head_ = 0;
  std::uint8_t queue_length_ = 0;
  bool queue_full_ = false;
  Run drawn_{};
  int dots_left_ = 0;
  int dots_drawn_ = 0;

  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> picture_{};
};

} // namespace vitrine::devices
