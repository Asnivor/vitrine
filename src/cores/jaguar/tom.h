// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/jaguar/object_processor.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::jaguar {

class Board;

// The rest of Tom: the counters that make the picture's timing, the picture itself out of the line buffers, the
// interrupts to the 68000 and a timer. Time is in its own clock, 26.59 MHz, which nearly everything in the console
// shares. See docs/jaguar.md.
class Tom {
public:
  enum class Interrupt : std::uint8_t { Video, Gpu, Object, Timer, Jerry };

  struct Region {
    int half_line;  // ticks
    int half_lines; // in a field
    int first_tick; // of a line that is shown
    int first_row;
    int rows;  // that are kept, in states too
    int shown; // of them: what the boot ROM leaves between the blanks, and nearly every program after it
  };
  static constexpr Region kNtsc{845, 524, 125, 12, 240, 238};
  static constexpr Region kPal{851, 624, 139, 17, 288, 283};
  static constexpr int kShownTicks = 1408;

  Tom(Board& board, ObjectProcessor& objects, const Region& region);

  void reset(std::int64_t time);

  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t time) const; // from F00000h, below 100h
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t time);

  void raise(Interrupt which);
  [[nodiscard]] bool calls_host() const { return pending_ != 0; }
  // From an interrupt until the 68000 has served it, it goes before the GPU and the blitter, and those stand.
  [[nodiscard]] bool host_first() const { return host_first_; }

  [[nodiscard]] std::int64_t next_event() const;
  void run_to(std::int64_t time);
  // A field has ended since the last question.
  [[nodiscard]] bool take_field() {
    const bool ended = field_ended_;
    field_ended_ = false;
    return ended;
  }

  // What the object processor still owes the bus.
  [[nodiscard]] int take_object_ticks(int most);
  void add_object_work(const ObjectProcessor::Outcome& outcome);

  [[nodiscard]] int row_change_ticks() const;
  [[nodiscard]] int rom_ticks(int bytes) const;
  [[nodiscard]] int refresh_period() const { return 64 * (1 + (reg(kMemory2) >> 8 & 15)); }
  // The boot ROM is at address 0 too, until the memory has been set up.
  [[nodiscard]] bool boot_everywhere() const { return boot_everywhere_; }
  [[nodiscard]] int rom_width() const; // in bytes

  [[nodiscard]] const std::vector<std::uint32_t>& pixels() const { return pixels_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int rows() const { return region_.shown; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kMemory1 = 0x00;
  static constexpr std::uint32_t kMemory2 = 0x02;
  static constexpr std::uint32_t kMode = 0x28;
  static constexpr std::uint32_t kBorder1 = 0x2A;
  static constexpr std::uint32_t kBorder2 = 0x2C;
  static constexpr std::uint32_t kPeriod = 0x2E;
  static constexpr std::uint32_t kBlankBegins = 0x30;
  static constexpr std::uint32_t kBlankEnds = 0x32;
  static constexpr std::uint32_t kDisplay1 = 0x38;
  static constexpr std::uint32_t kDisplay2 = 0x3A;
  static constexpr std::uint32_t kDisplayEnds = 0x3C;
  static constexpr std::uint32_t kLines = 0x3E;
  static constexpr std::uint32_t kLineBlankBegins = 0x40;
  static constexpr std::uint32_t kLineBlankEnds = 0x42;
  static constexpr std::uint32_t kFirstLine = 0x46;
  static constexpr std::uint32_t kLastLine = 0x48;
  static constexpr std::uint32_t kInterruptLine = 0x4E;
  static constexpr std::uint32_t kPrescaler = 0x50;
  static constexpr std::uint32_t kDivider = 0x52;
  static constexpr std::uint32_t kBackground = 0x58;

  // What happens in a half line, in the order of the bits in done_.
  enum Event : std::uint8_t { kFirstDisplay = 1, kSecondDisplay = 2, kLineInterrupt = 4 };

  [[nodiscard]] std::uint16_t reg(std::uint32_t offset) const { return registers_[offset / 2]; }
  // Between the fields nothing is shown, neither the border nor a picture that goes on.
  [[nodiscard]] bool row_blank() const {
    return line_ < (reg(kLineBlankEnds) & 0x7FF) || line_ >= (reg(kLineBlankBegins) & 0x7FF);
  }
  [[nodiscard]] bool video_on() const { return (reg(kMode) & 1) != 0; }
  [[nodiscard]] int half_line() const { return (reg(kPeriod) & 0x3FF) + 1; }
  [[nodiscard]] int tick_of(std::uint32_t offset) const;
  [[nodiscard]] bool display_in_half(std::uint32_t offset) const;
  [[nodiscard]] std::int64_t event_time(std::uint8_t event) const;
  void do_event(std::uint8_t event);
  void begin_half_line();
  // The count of half lines and the halves of a line go together when there is an odd one last (no interlace): a
  // program that waits for an even count at the beginning of a line finds it, whenever it turned the picture on.
  [[nodiscard]] int first_count() const;
  void begin_display(int tick);
  void show(int tick, int end);
  void begin_row();
  [[nodiscard]] std::uint32_t colour(std::uint16_t pixel) const;

  Board& board_;
  ObjectProcessor& objects_;
  const Region region_;
  std::array<std::uint16_t, 0x80> registers_{};
  std::vector<std::uint32_t> cry_;
  std::vector<std::uint32_t> pixels_;
  std::int64_t half_start_ = 0;
  std::int64_t field_start_ = 0;
  std::int64_t timer_ends_ = 0;
  std::int32_t object_ticks_ = 0;
  std::int32_t width_ = kShownTicks / 4;
  std::int32_t dot_ = 4;
  std::uint16_t line_ = 0; // in half lines
  std::uint8_t done_ = 0;
  std::uint8_t pending_ = 0;
  std::uint8_t enabled_ = 0;
  bool second_half_ = false;
  bool odd_field_ = false;
  bool field_shown_ = false; // a line of this field has been, so its width is settled
  bool timer_runs_ = false;
  bool host_first_ = false;
  bool field_ended_ = false;
  bool boot_everywhere_ = true;
};

} // namespace vitrine::cores::jaguar
