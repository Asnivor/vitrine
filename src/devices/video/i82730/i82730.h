// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Intel's 82730 text coprocessor: a display controller that reads its commands and its lists of strings from the
// computer's memory by itself. Regnecentralen's RC759 Piccoline has one. Written from Intel's data sheet
// (210931-004); MAME's i82730.cpp (BSD-3-Clause, Dirk Best) was the second opinion.
//
// The machine calls scan() for every scan line, which gives what the chip puts out for each character in it: the data
// word, the line in the character, BLANK and CRVV. What the bits of the word mean and how wide a character is, is the
// machine's own. Bus reads and writes the computer's memory, at the chip's 32-bit addresses:
//
//   std::uint16_t text_read(std::uint32_t address);
//   void text_write(std::uint32_t address, std::uint16_t value);
//
// Not here: the virtual display (windows), the light pen, interlace and the tests of the row buffers.
template <class Bus>
class I82730 {
public:
  static constexpr std::size_t kRowCapacity = 200;

  // The bits of the status word.
  enum Status : std::uint16_t {
    kDataUnderrun = 0x001,
    kLightPen = 0x002,
    kBufferOverrun = 0x004,
    kEndOfFrame = 0x008,
    kFrameDataError = 0x010,
    kReservedChannelCommand = 0x020,
    kReservedDatastreamCommand = 0x040,
    kDisplayInProgress = 0x080,
    kVirtualDisplay = 0x100,
  };

  // What a mode set gives, in counts of the reference clock and in lines.
  struct Timing {
    std::uint8_t line_length = 0; // one less than there are
    std::uint8_t sync_stop = 0;
    std::uint8_t field_start = 0;
    std::uint8_t field_stop = 0;
    std::uint8_t border_start = 0;
    std::uint8_t border_stop = 0;
    std::uint8_t margin = 0;
    std::uint16_t frame_length = 0; // one less than there are
    std::uint16_t vertical_sync_stop = 0;
    std::uint16_t first_line = 0;
    std::uint16_t stop_line = 0;
  };

  struct Character {
    std::uint16_t data = 0; // the 15 data pins
    std::uint8_t line = 0;  // LC0 to LC4
    std::uint8_t tab = 0;   // the reference clock's count at which this one starts, or 0: straight after the last
    bool blank = false;
    bool reverse = false;
  };
  struct Scan {
    int line = 0; // since the vertical sync began
    bool field = false;
    bool frame_ended = false;
    std::span<const Character> characters;
  };

  explicit I82730(Bus& bus) : bus_(bus) {}

  void reset() {
    initialised_ = false;
    mode_set_ = false;
    attention_ = false;
    interrupt_ = false;
    status_ = 0;
    mask_ = 0xFFFF;
    line_ = 0;
    active_ = false;
  }

  // CA has fallen.
  void channel_attention() {
    attention_ = true;
    if ((status_ & kDisplayInProgress) == 0) {
      attend();
    }
  }
  // SINT, and IRST that ends it.
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  void reset_interrupt() { interrupt_ = false; }

  // Without a mode set there are no sync pulses.
  [[nodiscard]] bool running() const { return mode_set_; }
  [[nodiscard]] const Timing& timing() const { return timing_; }
  [[nodiscard]] std::uint16_t status() const { return status_; }

  // The next burst of the words that the chip has to read: the CPU waits for them. The clocks between two bursts are
  // the CPU's own (none: the chip takes everything at once).
  int take_bus_words() {
    const int most = burst_space() == 0 ? words_ : std::max(mode_[0] >> 8 & 0x7F, 1);
    const int words = std::min(words_, most);
    words_ -= words;
    return words;
  }
  [[nodiscard]] bool wants_bus() const { return words_ > 0; }
  [[nodiscard]] int burst_space() const { return (mode_[0] & 0x7F) * 4; }

  // The next scan line. The span is good until the next call.
  Scan scan() {
    Scan out;
    out.line = line_;
    if (line_ == 0 && (status_ & kDisplayInProgress) != 0) {
      begin_frame();
    }
    if (active_) {
      const int line = line_;
      const int status_start = timing_.stop_line + timing_.margin + 1;
      if (line == timing_.first_line) {
        next_row();
      }
      if (line == timing_.stop_line) {
        if (!frame_done_) {
          status_ |= kFrameDataError;
        }
        load_status_row();
      }
      if (line == status_start) {
        current_ ^= 1;
        begin_row();
        cursor_row_ = -1;
      }
      const bool regular = line >= timing_.first_line && line < timing_.stop_line;
      const bool status = line >= status_start && row_line_ < row_lines_;
      if ((regular && !blanked_) || status) {
        out.field = true;
        out.characters = draw_line();
        if (++row_line_ == row_lines_ && regular) {
          next_row();
        }
      }
      if (line >= status_start && row_line_ >= row_lines_) {
        end_frame();
      }
    }
    if (++line_ > timing_.frame_length) {
      if (active_) {
        end_frame(); // the status row didn't fit
      }
      line_ = 0;
      out.frame_ended = true;
      ++frames_;
    }
    return out;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("i82730", 1, [&] {
      archive.sync("initialised", initialised_);
      archive.sync("mode_set", mode_set_);
      archive.sync("attention", attention_);
      archive.sync("interrupt", interrupt_);
      archive.sync("wide", wide_);
      archive.sync("command_block", command_block_);
      archive.sync("status", status_);
      archive.sync("mask", mask_);
      archive.sync("list_switch", list_switch_);
      archive.sync("auto_line_feed", auto_line_feed_);
      archive.sync("most_words", most_words_);
      archive.sync("list", list_);
      archive.sync("string", string_);
      archive.sync("field_attributes", field_attributes_);
      archive.sync("line", line_);
      archive.sync("frames", frames_);
      archive.sync("words", words_);
      archive.sync("active", active_);
      archive.sync("frame_done", frame_done_);
      archive.sync("blanked", blanked_);
      archive.sync("current", current_);
      archive.sync("row_line", row_line_);
      archive.sync("row_lines", row_lines_);
      archive.sync("cursor_row", cursor_row_);
      archive.sync("first_shown", first_shown_);
      archive.sync("margin_before", margin_before_);
      archive.sync("margin_after", margin_after_);
      archive.sync_array("mode_words", std::span(mode_));
      archive.sync_array("shape", std::span(shape_));
      archive.sync_array("cursors", std::span(cursors_));
      for (Row& row : rows_) {
        archive.sync("count", row.count);
        archive.sync("ends", row.ends);
        archive.sync("scroll_start", row.scroll_start);
        archive.sync("scroll_end", row.scroll_end);
        archive.sync_array("row_shape", std::span(row.shape));
        archive.sync_array("kinds", std::span(row.kinds));
        archive.sync_array("words", std::span(row.words));
        archive.sync_array("lower", std::span(row.lower));
      }
      if (archive.is_reading()) {
        decode_modes();
      }
    });
  }

private:
  // A row's characteristics, as FULROWDESCRPT gives them.
  static constexpr std::size_t kShapeWords = 7;
  enum Shape : std::size_t { kLines, kNormal, kSuperscript, kSubscript, kCursor1, kCursor2, kUnderlines };
  static constexpr std::uint16_t kReverseRow = 0x0800;
  static constexpr std::uint16_t kBlankRow = 0x0400;
  static constexpr std::uint16_t kDoubleHeight = 0x0200;

  enum Kind : std::uint8_t { kPlain, kPair, kTab, kGeneral };
  struct Row {
    std::uint8_t count = 0;
    bool ends = false; // with the frame's data
    std::int8_t scroll_start = -1;
    std::int8_t scroll_end = -1;
    std::array<std::uint16_t, kShapeWords> shape{};
    std::array<std::uint8_t, kRowCapacity> kinds{};
    std::array<std::uint16_t, kRowCapacity> words{};
    std::array<std::uint16_t, kRowCapacity> lower{}; // a pair's subscript
  };

  static constexpr std::uint32_t kSystemBus = 0xFFFFFFF6;
  static constexpr std::uint32_t kPointer = 0xFFFFFFFC;
  // Places in the command block.
  enum Block : std::uint32_t {
    kCommand = 0,
    kSwitches = 2,
    kMostWords = 4,
    kList0 = 6,
    kList1 = 10,
    kNewBlock = 14,
    kStatus = 18,
    kInterruptCode = 20,
    kInterruptMask = 22,
    kCursors = 26,
    kModes = 30,
    kStatusRow = 34,
  };
  static constexpr std::size_t kModeWords = 23;

  std::uint16_t read(std::uint32_t address) {
    ++words_;
    return bus_.text_read(address);
  }
  std::uint32_t read_pointer(std::uint32_t address) {
    const std::uint32_t low = read(address);
    return wide_ ? low | std::uint32_t{read(address + 2)} << 16 : low;
  }
  // The strings' addresses follow one another in the list.
  void next_string() {
    string_ = read_pointer(list_);
    list_ += wide_ ? 4 : 2;
  }
  std::uint16_t next_word() {
    const std::uint16_t word = read(string_);
    string_ += 2;
    return word;
  }

  // ---- channel commands ----
  void attend() {
    attention_ = false;
    if (!initialised_) {
      static_cast<void>(read(kSystemBus)); // eight or sixteen bits: text_read() does either
      wide_ = true;
      const std::uint32_t intermediate = read_pointer(kPointer);
      wide_ = (read(intermediate + 6) & 1) != 0;
      command_block_ = read_pointer(intermediate + 2);
      bus_.text_write(intermediate, static_cast<std::uint16_t>(read(intermediate) & 0xFF00));
      initialised_ = true;
    }
    int command = read(command_block_ + kCommand) >> 8;
    constexpr int kLoadBlock = 5;
    if (command == kLoadBlock) {
      command_block_ = read_pointer(command_block_ + kNewBlock);
      command = read(command_block_ + kCommand) >> 8;
    }
    execute(command);
    bus_.text_write(command_block_, static_cast<std::uint16_t>(read(command_block_) & 0xFF00));
  }

  void execute(int command) {
    const std::uint16_t switches = read(command_block_ + kSwitches);
    list_switch_ = (switches & 0x80) != 0;
    auto_line_feed_ = (switches & 0x40) != 0;
    most_words_ = static_cast<std::uint8_t>(read(command_block_ + kMostWords));
    cursors_[0] = read(command_block_ + kCursors);
    cursors_[1] = read(command_block_ + kCursors + 2);
    switch (command) {
    case 0x00: // nothing
    case 0x07: // the light pen
    case 0x09: // the cursors, which are read already
    case 0x0A: // tests
    case 0x0B:
      break;
    case 0x01:
      if (mode_set_) {
        status_ = static_cast<std::uint16_t>((status_ & ~kVirtualDisplay) | kDisplayInProgress);
      }
      break;
    case 0x03:
      status_ = static_cast<std::uint16_t>(status_ & ~(kVirtualDisplay | kDisplayInProgress));
      active_ = false;
      break;
    case 0x04: {
      const std::uint32_t modes = read_pointer(command_block_ + kModes);
      for (std::size_t i = 0; i < kModeWords; ++i) {
        mode_[i] = read(modes + static_cast<std::uint32_t>(i) * 2);
      }
      std::copy_n(mode_.begin() + 5, kShapeWords, shape_.begin());
      field_attributes_ = mode_[12];
      decode_modes();
      mode_set_ = true;
      break;
    }
    case 0x06:
      mask_ = read(command_block_ + kInterruptMask);
      break;
    case 0x08:
      bus_.text_write(command_block_ + kStatus, status_);
      status_ &= kVirtualDisplay | kDisplayInProgress;
      break;
    default:
      status_ |= kReservedChannelCommand;
      if ((status_ & kDisplayInProgress) == 0) {
        raise_interrupt();
      }
      break;
    }
  }

  void decode_modes() {
    const auto high = [](std::uint16_t word) { return static_cast<std::uint8_t>(word >> 8); };
    const auto low = [](std::uint16_t word) { return static_cast<std::uint8_t>(word); };
    constexpr int kLineMask = 0x7FF;
    timing_.line_length = high(mode_[1]);
    timing_.sync_stop = low(mode_[1]);
    timing_.field_start = high(mode_[2]);
    timing_.field_stop = low(mode_[2]);
    timing_.border_start = high(mode_[3]);
    timing_.border_stop = low(mode_[3]);
    timing_.margin = mode_[4] & 0x1F;
    timing_.frame_length = mode_[13] & kLineMask;
    timing_.vertical_sync_stop = mode_[14] & kLineMask;
    timing_.first_line = mode_[15] & kLineMask;
    timing_.stop_line = mode_[16] & kLineMask;
  }

  // The chip's own part of a status row's end: the display's next frame starts from the lists again.
  void end_frame() {
    active_ = false;
    if (attention_) {
      attend();
    }
    const int every = std::max(mode_[19] & 0x0F, 1);
    if (frames_ % static_cast<std::uint32_t>(every) == 0) {
      status_ |= kEndOfFrame;
    }
    raise_interrupt();
  }

  void raise_interrupt() {
    constexpr int kDisplays = kVirtualDisplay | kDisplayInProgress;
    if ((status_ & ~mask_ & ~kDisplays) != 0) {
      bus_.text_write(command_block_ + kInterruptCode, status_);
      interrupt_ = true;
    }
  }

  // ---- the rows ----
  void begin_frame() {
    active_ = true;
    frame_done_ = false;
    blanked_ = false;
    status_ &= kVirtualDisplay | kDisplayInProgress;
    field_attributes_ = 0;
    list_ = read_pointer(command_block_ + (list_switch_ ? kList1 : kList0));
    next_string();
    cursor_row_ = -1;
    current_ = 1;
    row_line_ = 0;
    row_lines_ = 0;
    rows_[1].ends = false;
    load_row(rows_[0]);
  }

  // The other buffer's row is shown, and the one after it is read.
  void next_row() {
    if (rows_[current_].ends) {
      blanked_ = true; // the frame's data are at their end
      return;
    }
    current_ ^= 1;
    begin_row();
    ++cursor_row_;
    if (!rows_[current_].ends) {
      load_row(rows_[current_ ^ 1]);
    }
  }

  void load_status_row() {
    string_ = read_pointer(command_block_ + kStatusRow);
    frame_done_ = true;
    load_row(rows_[current_ ^ 1]);
  }

  void begin_row() {
    const Row& row = rows_[current_];
    const int lines = (row.shape[kLines] & 0x1F) + 1;
    first_shown_ = 0;
    margin_before_ = 0;
    margin_after_ = 0;
    int shown = lines * height(row);
    if (row.scroll_start >= 0) {
      first_shown_ = std::min<int>(row.scroll_start, lines - 1);
      margin_before_ = timing_.margin;
      shown = (lines - first_shown_) * height(row);
    } else if (row.scroll_end >= 0) {
      shown = row.scroll_end * height(row);
      margin_after_ = timing_.margin;
    }
    row_line_ = 0;
    row_lines_ = static_cast<std::int16_t>(margin_before_ + shown + margin_after_);
  }

  [[nodiscard]] static int height(const Row& row) { return (row.shape[kLines] & kDoubleHeight) != 0 ? 2 : 1; }

  // Reads strings until the row is full or ends.
  void load_row(Row& row) {
    row.count = 0;
    row.ends = false;
    row.scroll_start = -1;
    row.scroll_end = -1;
    int left = most_words_ == 0 ? 256 : most_words_;
    int skip = 0;
    bool full = false;
    bool done = false;

    const auto store = [&](Kind kind, std::uint16_t word, std::uint16_t lower) {
      if (row.count == kRowCapacity) {
        status_ |= kBufferOverrun;
        full = true;
        row.ends = true;
        frame_done_ = true;
        return;
      }
      row.kinds[row.count] = kind;
      row.words[row.count] = word;
      row.lower[row.count] = lower;
      ++row.count;
    };
    // A character, which the DMA's count counts.
    const auto show = [&](Kind kind, std::uint16_t word, std::uint16_t lower) {
      if (skip > 0) {
        --skip;
        return;
      }
      store(kind, word, lower);
      if (--left == 0 && !full) {
        full = true;
        if (!auto_line_feed_) {
          next_string();
        }
      }
    };
    const auto character = [&](std::uint16_t word) {
      constexpr int kDataBits = 0x7FFF;
      return static_cast<std::uint16_t>((word | field_attributes_) & kDataBits);
    };

    // A list that is no list could go on for ever.
    constexpr int kMostSteps = 4096;
    for (int step = 0; step < kMostSteps && !done && !full; ++step) {
      const std::uint16_t word = next_word();
      if ((word & 0x8000) == 0) {
        show(kPlain, character(word), 0);
        continue;
      }
      const int parameter = word & 0xFF;
      switch (word >> 8) {
      case 0x80: // end of row
        done = skip == 0 || !auto_line_feed_;
        break;
      case 0x81: // end of frame
        done = true;
        row.ends = true;
        frame_done_ = true;
        break;
      case 0x82: // end of row and string
        next_string();
        done = skip == 0 || !auto_line_feed_;
        break;
      case 0x83: // the row's characteristics
        for (int i = 0; i < parameter; ++i) {
          const std::uint16_t value = next_word();
          if (i < static_cast<int>(kShapeWords)) {
            shape_[static_cast<std::size_t>(i)] = value;
          }
        }
        break;
      case 0x84:
        row.scroll_start = static_cast<std::int8_t>(parameter & 0x1F);
        row.scroll_end = -1;
        break;
      case 0x85:
        row.scroll_end = static_cast<std::int8_t>(parameter & 0x1F);
        row.scroll_start = -1;
        break;
      case 0x86:
        if (skip == 0) {
          store(kTab, static_cast<std::uint16_t>(parameter), 0);
        }
        break;
      case 0x87:
        most_words_ = static_cast<std::uint8_t>(parameter);
        left = parameter == 0 ? 256 : parameter;
        break;
      case 0x88: // end of string
        next_string();
        break;
      case 0x89:
        skip += parameter;
        break;
      case 0x8A: { // the same character again and again
        const std::uint16_t repeated = character(next_word());
        for (int i = 0; i < parameter && !full; ++i) {
          show(kPlain, repeated, 0);
        }
        break;
      }
      case 0x8B: // superscripts and subscripts in pairs
        for (int i = 0; i < parameter && !full; ++i) {
          const std::uint16_t upper = character(next_word());
          show(kPair, upper, character(next_word()));
        }
        break;
      case 0x8C: {
        const std::uint16_t upper = character(next_word());
        const std::uint16_t lower = character(next_word());
        for (int i = 0; i < parameter && !full; ++i) {
          show(kPair, upper, lower);
        }
        break;
      }
      case 0x8D: // the general attributes' pins, in a character's space
        show(kGeneral, static_cast<std::uint16_t>(parameter), 0);
        break;
      case 0x8E:
        field_attributes_ = next_word() & 0x7FFF;
        break;
      default:
        if ((word >> 8) < 0xC0) {
          status_ |= kReservedDatastreamCommand;
        }
        break;
      }
    }
    row.shape = shape_;
  }

  // ---- what the display generator puts out ----
  // Whether something that blinks is lit now: a rate in fours of frames, and the quarters of it that it is lit.
  [[nodiscard]] bool blink_on(std::uint16_t word) const {
    const int rate = word >> 8 & 0x0F;
    const int duty = word >> 12 & 0x03;
    if (duty == 0 || rate == 0) {
      return true;
    }
    return static_cast<int>(frames_ / static_cast<std::uint32_t>(rate) % 4) < duty;
  }
  // A mode's choice of a data bit; 15 is none.
  [[nodiscard]] static bool chosen(std::uint16_t data, int select) { return select != 15 && (data >> select & 1) != 0; }
  [[nodiscard]] static bool within(int line, std::uint16_t range) {
    return line >= (range >> 8 & 0x1F) && line <= (range & 0x1F);
  }

  std::span<const Character> draw_line() {
    const Row& row = rows_[current_];
    const int shown = row_lines_ - margin_before_ - margin_after_;
    const int step = row_line_ - margin_before_;
    const bool margin = step < 0 || step >= shown;
    const int line = first_shown_ + std::max(step, 0) / height(row);
    const std::uint16_t cursor_control = mode_[19];
    const std::uint16_t character_control = mode_[20];
    const std::uint16_t selects = mode_[21];
    const std::uint16_t more_selects = mode_[22];
    const bool cursor_lit = blink_on(cursor_control);
    const bool character_lit = blink_on(character_control);
    const bool row_reversed = (row.shape[kLines] & kReverseRow) != 0;
    const bool row_blank = margin || (row.shape[kLines] & kBlankRow) != 0;

    std::size_t out = 0;
    std::uint8_t tab = 0;
    for (std::size_t i = 0; i < row.count; ++i) {
      if (row.kinds[i] == kTab) {
        tab = static_cast<std::uint8_t>(row.words[i]);
        continue;
      }
      Character& character = characters_[out];
      character.tab = tab;
      tab = 0;
      character.blank = row_blank;
      character.reverse = row_reversed;

      std::uint16_t data = row.words[i];
      std::uint16_t range = row.shape[kNormal];
      if (row.kinds[i] == kPair) {
        const bool lower = line >= (row.shape[kSubscript] >> 8 & 0x1F);
        data = lower ? row.lower[i] : data;
        range = row.shape[lower ? kSubscript : kSuperscript];
      } else if (row.kinds[i] == kGeneral) {
        data = 0;
        character.blank = true;
      }
      if (chosen(data, more_selects >> 12 & 15)) {
        character.line = static_cast<std::uint8_t>(line);
      } else {
        character.line = static_cast<std::uint8_t>((line - (range >> 8)) & 0x1F);
        character.blank = character.blank || !within(line, range);
      }
      character.reverse ^= chosen(data, selects >> 12 & 15);
      character.blank |= chosen(data, selects >> 8 & 15) && !character_lit;
      character.blank |= chosen(data, more_selects >> 8 & 15);
      const bool blinking_underline = (character_control & 0x10) != 0;
      if ((chosen(data, more_selects & 15) && line == (row.shape[kUnderlines] & 0x1F)) ||
          (chosen(data, more_selects >> 4 & 15) && line == (row.shape[kUnderlines] >> 8 & 0x1F) &&
           (!blinking_underline || character_lit))) {
        character.blank = true;
        character.reverse = !character.reverse;
      }

      for (int cursor = 0; cursor < 2; ++cursor) {
        const std::uint16_t place = cursors_[static_cast<std::size_t>(cursor)];
        const bool blinks = (character_control >> cursor & 1) != 0;
        const bool here = (place >> 8) == cursor_row_ && (place & 0xFF) == static_cast<int>(out) &&
                          within(line, row.shape[static_cast<std::size_t>(kCursor1 + cursor)]) &&
                          (!blinks || cursor_lit);
        if ((selects >> cursor & 1) != 0) {
          // The pin DAT14 or DAT13 says where the cursor is.
          const int pin = 0x4000 >> cursor;
          data = static_cast<std::uint16_t>(here ? data | pin : data & ~pin);
        }
        if (here) {
          character.reverse = !character.reverse;
          character.blank |= (selects >> cursor & 4) == 0; // a solid one, or the character reversed
        }
      }
      character.data = data;
      ++out;
    }
    return std::span<const Character>(characters_).first(out);
  }

  Bus& bus_;
  bool initialised_ = false;
  bool mode_set_ = false;
  bool attention_ = false;
  bool interrupt_ = false;
  bool wide_ = true; // addresses of 32 bits
  std::uint32_t command_block_ = 0;
  std::uint16_t status_ = 0;
  std::uint16_t mask_ = 0xFFFF;
  bool list_switch_ = false;
  bool auto_line_feed_ = false;
  std::uint8_t most_words_ = 0;
  std::uint32_t list_ = 0;
  std::uint32_t string_ = 0;
  std::uint16_t field_attributes_ = 0;
  std::array<std::uint16_t, kModeWords> mode_{};
  std::array<std::uint16_t, kShapeWords> shape_{};
  std::array<std::uint16_t, 2> cursors_{}; // row and column
  Timing timing_;

  int line_ = 0;
  std::uint32_t frames_ = 0;
  int words_ = 0;
  bool active_ = false; // the frame has data
  bool frame_done_ = false;
  bool blanked_ = false;
  std::array<Row, 2> rows_{};
  std::uint8_t current_ = 0;
  std::int16_t row_line_ = 0;
  std::int16_t row_lines_ = 0;
  int cursor_row_ = 0;
  int first_shown_ = 0;
  int margin_before_ = 0;
  int margin_after_ = 0;
  std::array<Character, kRowCapacity> characters_{};
};

} // namespace vitrine::devices
