// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/vdp/ (the order of the accesses to the memory, the queue, DMA, the planes,
// the sprites and the interrupts), Copyright (c) 2004-2025 ares team, Near et al

// Sega's 315-5313, the Mega Drive's video chip (Yamaha's YM7101), access by access: the later 315-5660, 315-5700 and
// 315-5960 have it inside. Its tone generator is devices::Sn76489. See README.md.

#pragma once

#include "common/least.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Link is called directly and has:
//   std::uint16_t vdp_read(std::uint32_t address);   // the 68000's bus, for DMA
//   void vdp_sound_interrupt(bool on);               // the Z80's line, on for the first line of the blank
//   void vdp_line_blank(bool on);                    // the gap between two lines, which goes to the cartridge
template <class Link>
class Sega315_5313 {
public:
  static constexpr int kLineClocks = 3420; // of the console's crystal
  static constexpr int kNtscLines = 262;
  static constexpr int kPalLines = 313;

  // The picture with its border, a line of it 347 dots where 320 are drawn on and 283 where 256 are.
  static constexpr int kLeftBorder = 13;
  static constexpr int kRightBorder = 14;
  static constexpr int kWideDots = 320;
  static constexpr int kNarrowDots = 256;
  static constexpr int kRowDots = kLeftBorder + kWideDots + kRightBorder;
  static constexpr int kNtscRows = 243;
  static constexpr int kPalRows = 294;
  static constexpr int kNtscTopRow = 11; // of the 224 lines
  static constexpr int kPalTopRow = 38;

  Sega315_5313(Link& link, bool pal)
      : link_(link), pal_(pal), picture_(static_cast<std::size_t>(kRowDots) * kPalRows * 2, kBlack) {}

  void power_on() {
    vram_.fill(0);
    vsram_.fill(0);
    cram_.fill(0);
    reset();
  }
  void reset() {
    r_ = {};
    plane_a_ = {};
    plane_b_ = {};
    sprites_ = {};
    fifo_ = {};
    prefetch_ = {};
    prefetch_.upper = prefetch_.lower = true;
    dma_ = {};
    command_ = {};
    irq_ = {};
    beam_ = {};
    set_frame_ends();
    begin_line();
  }

  // ---- what the machine asks ----
  // Finishes the access under way and begins the next: the time that this takes, in the crystal's clocks.
  int step() {
    if (beam_.under_way) {
      end_slot();
    }
    beam_.under_way = true;
    return begin_slot();
  }
  // The last line of a picture has been drawn.
  [[nodiscard]] bool take_frame() { return std::exchange(beam_.frame_done, false); }
  [[nodiscard]] bool frame_ready() const { return beam_.frame_done; }
  // It has the 68000's bus.
  [[nodiscard]] bool holds_bus() const { return dma_.active; }
  // The 68000's interrupt: 2 the light gun's, 4 the lines', 6 the blank's.
  [[nodiscard]] int interrupt_level() const { return irq_.level; }
  void acknowledge(int level) {
    if (level == 2) {
      irq_.external = false;
    } else if (level == 4) {
      // One that comes with the blank's takes that one's place.
      if (irq_.blank && r_.blank_interrupt) {
        irq_.blank = false;
      } else {
        irq_.line = false;
      }
    } else if (level == 6 && r_.blank_interrupt) {
      irq_.blank = false;
    }
    settle_interrupts();
  }
  // The light gun's line: it can stop the counters, and ask for an interrupt.
  void external_latch() {
    irq_.external = true;
    if (r_.latch_counters) {
      r_.latched_counters = counters();
    }
  }
  [[nodiscard]] int line() const { return beam_.v; }
  // The dot that is drawn now, from the picture's left edge.
  [[nodiscard]] int dot() const { return beam_.h * 2 - kLeftBorder * 2; }
  [[nodiscard]] bool wide() const { return beam_.wide; }
  // The row of the picture (without its border) that the beam is in; below nought or beyond its height where there is
  // none.
  [[nodiscard]] int picture_row() const {
    return beam_.row == kNoRow
               ? kNoRow
               : beam_.row / (interlaced() ? 2 : 1) - (pal_ ? kPalTopRow - (beam_.tall ? 8 : 0) : kNtscTopRow);
  }
  [[nodiscard]] int picture_height() const { return pal_ && beam_.tall ? 240 : 224; }
  // Dots of that row, from its left edge.
  [[nodiscard]] std::span<const std::uint32_t> picture_dots() const {
    return {&picture_[static_cast<std::size_t>(beam_.row) * kRowDots + kLeftBorder],
            static_cast<std::size_t>(beam_.wide ? kWideDots : kNarrowDots)};
  }

  // ---- the ports ----
  // Reads are asked for first, and may be taken when the chip has fetched the word.
  void ask_data() {
    command_.second = false;
    command_.ready = false;
  }
  [[nodiscard]] bool data_ready() const { return prefetch_.full(); }
  std::uint16_t read_data() {
    command_.address = (command_.address + r_.increment) & kAddressMask;
    command_.ready = false;
    prefetch(command_.target);
    return prefetch_.data;
  }
  // A write waits while the queue is full.
  [[nodiscard]] bool queue_full() const { return !fifo_[3].empty(); }
  void write_data(std::uint16_t value) {
    command_.second = false;
    command_.ready = true;
    queue(command_.target, command_.address, value);
    command_.address = (command_.address + r_.increment) & kAddressMask;
  }

  // The chip drives the lower ten bits.
  static constexpr std::uint16_t kStatusBits = 0x03FF;
  std::uint16_t read_status() {
    command_.second = false;
    const std::uint16_t status = peek_status();
    sprites_.collision = false;
    sprites_.overflow = false;
    return status;
  }
  [[nodiscard]] std::uint16_t peek_status() const {
    return static_cast<std::uint16_t>((pal_ ? 0x001 : 0) | (command_.pending ? 0x002 : 0) |
                                      (beam_.h_blank ? 0x004 : 0) | (beam_.v_blank || !drawing() ? 0x008 : 0) |
                                      (interlaced() && beam_.field ? 0x010 : 0) | (sprites_.collision ? 0x020 : 0) |
                                      (sprites_.overflow ? 0x040 : 0) | (irq_.blank ? 0x080 : 0) |
                                      (queue_full() ? 0x100 : 0) | (fifo_[0].empty() ? 0x200 : 0));
  }

  void write_control(std::uint16_t value) {
    if (command_.second) {
      command_.second = false;
      command_.address = (command_.address & 0x03FFF) | (value & 7U) << 14;
      command_.target = static_cast<std::uint8_t>((command_.target & 3) | (value >> 4 & 3) << 2);
      command_.ready = (value & 0x40) != 0 || (command_.target & 1) != 0;
      command_.pending = command_.pending || ((value & 0x80) != 0 && r_.dma_on);
      prefetch(command_.target);
      if (command_.pending && dma_.mode != kFill) {
        if (dma_.mode < kFill) {
          dma_.preload = 7;
        }
        dma_.loaded = false;
        dma_.wait = false;
      }
      dma_claim_bus();
      return;
    }
    command_.target = static_cast<std::uint8_t>((command_.target & 0xC) | value >> 14);
    command_.ready = true;
    if (value >> 14 != 2) {
      command_.address = (command_.address & ~std::uint32_t{0x3FFF}) | (value & 0x3FFFU);
      command_.second = true;
      return;
    }
    write_register(value >> 8 & 0x1F, static_cast<std::uint8_t>(value));
  }

  [[nodiscard]] std::uint16_t read_counters() const { return r_.latch_counters ? r_.latched_counters : counters(); }

  // The chip's test register, of which some programs use the bits that switch planes off.
  void write_test_address(std::uint16_t value) { r_.test_address = value & 0xF; }
  void write_test_data(std::uint16_t value) {
    if (r_.test_address != 0) {
      return;
    }
    r_.planes_off = (value & 0x040) != 0;
    r_.forced_plane = value >> 7 & 3;
    r_.no_scan = (value & 0x1000) != 0;
    r_.no_mapping = (value & 0x2000) != 0;
    r_.no_patterns = (value & 0x4000) != 0;
  }

  // ---- the picture ----
  struct Rows {
    const std::uint32_t* pixels; // of the first line's first dot, the left border included
    int height;                  // twice that where two pictures are woven
    bool woven;
  };
  static constexpr int kPitch = kRowDots;
  [[nodiscard]] Rows picture(bool with_border) const {
    const int first = with_border ? 0 : pal_ ? kPalTopRow - (beam_.shown_tall ? 8 : 0) : kNtscTopRow;
    const int rows = with_border ? rows_shown() : pal_ && beam_.shown_tall ? 240 : 224;
    const int weave = beam_.shown_woven ? 2 : 1;
    return {&picture_[static_cast<std::size_t>(first * weave) * kRowDots], rows * weave, beam_.shown_woven};
  }
  // Whether the rows of the picture are 320 dots wide: a program can change it within one.
  [[nodiscard]] std::span<const std::uint8_t> wide_rows() const { return wide_rows_; }

  // Where nothing covers the backdrop, the picture's dots get this in place of FFh in their top byte: the 32X shows its
  // own picture there.
  static constexpr std::uint32_t kBackdropMark = 0xFE;
  void mark_backdrop() { backdrop_mask_ = kBackdropMark << 24 | 0xFFFFFF; }

  // ---- for the tools ----
  [[nodiscard]] std::span<std::uint16_t> video_ram() { return vram_; }
  [[nodiscard]] std::span<std::uint16_t> colour_ram() { return cram_; }
  [[nodiscard]] std::span<std::uint16_t> scroll_ram() { return vsram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("sega315_5313", 1, [&] {
      archive.sync_array("vram", std::span(vram_));
      archive.sync_array("vsram", std::span(vsram_));
      archive.sync_array("cram", std::span(cram_));
      sync_registers(archive);
      archive.section("plane_a", 1, [&] { sync_plane(archive, plane_a_); });
      archive.section("plane_b", 1, [&] { sync_plane(archive, plane_b_); });
      sync_sprites(archive);
      sync_access(archive);
      sync_beam(archive);
      // Of two woven pictures the older one stays in the memory.
      if (beam_.shown_woven || beam_.woven) {
        archive.sync_array("picture", std::span(picture_));
        archive.sync_array("wide_rows", std::span(wide_rows_));
      }
    });
  }

private:
  static constexpr std::uint32_t kAddressMask = 0x1FFFF;
  static constexpr std::uint32_t kBlack = 0xFF000000U;
  static constexpr std::uint8_t kFill = 2;
  static constexpr std::uint8_t kCopy = 3;
  static constexpr std::size_t kVramWords = 0x8000;
  static constexpr int kScrollWords = 40;
  static constexpr int kNoRow = -1;
  // What the command's lower bits choose.
  enum Target : std::uint8_t {
    kReadVram = 0,
    kWriteVram = 1,
    kWriteCram = 3,
    kReadVsram = 4,
    kWriteVsram = 5,
    kReadCram = 8,
    kReadByte = 12
  };

  struct Registers {
    // $00
    bool left_blank = false;
    bool line_interrupt = false;
    bool latch_counters = false;
    std::uint16_t latched_counters = 0;
    // $01
    bool mode5 = false;
    bool tall = false; // 240 lines
    bool dma_on = false;
    bool blank_interrupt = false;
    bool display_on = false;
    bool wide_vram = false; // 128K, a byte at a time
    // $03, $07, $0A, $0B
    std::uint32_t window_table = 0;
    std::uint8_t backdrop = 0;
    std::uint8_t line_interval = 0;
    std::uint8_t h_scroll_mode = 0;
    bool columns = false; // each two scroll by themselves up and down
    bool external_interrupt = false;
    // $0C
    bool wide = false; // 320 dots
    std::uint8_t interlace = 0;
    bool shadows = false;
    bool fast_clock = false;
    // $0D, $0F, $10
    std::uint32_t h_scroll_table = 0;
    std::uint8_t increment = 0;
    std::uint8_t table_width = 0;
    std::uint8_t table_height = 0;
    // $11, $12, and as the line has them
    int window_x = 0;
    bool window_right = false;
    int window_y = 0;
    bool window_down = false;
    int line_window_x = 0;
    bool line_window_right = false;
    int line_window_y = 0;
    bool line_window_down = false;
    // the test port
    std::uint8_t test_address = 0;
    std::uint8_t forced_plane = 0;
    bool planes_off = false;
    bool no_scan = false;
    bool no_mapping = false;
    bool no_patterns = false;
  };

  struct Pixel {
    std::uint8_t colour = 0; // the palette's two bits and the dot's four
    bool priority = false;
    [[nodiscard]] bool solid() const { return (colour & 0xF) != 0; }
    [[nodiscard]] bool above() const { return priority && solid(); }
  };

  struct Mapping {
    std::uint32_t address = 0;
    bool flipped = false;
  };
  struct Plane {
    std::uint32_t table = 0;
    std::uint32_t patterns = 0;
    int h_scroll = 0;
    int v_scroll = 0;
    // the next column's
    std::uint32_t column_table = 0;
    int column_h_mask = 0;
    int column_v_mask = 0;
    int column_h_scroll = 0;
    int column_v_scroll = 0;
    std::array<bool, 2> windowed{};
    std::array<Mapping, 2> mappings{};
    // The last 32 dots, the oldest eight first: their colours, and their palettes with the priority.
    std::array<std::uint32_t, 4> colours{};
    std::array<std::uint32_t, 4> extras{};
    std::array<Pixel, 352> pixels{};
  };

  struct SpriteEntry { // what the chip keeps of the table
    std::uint16_t y = 0;
    std::uint8_t link = 0;
    std::uint8_t height = 0;
    std::uint8_t width = 0;
  };
  struct SpriteMapping {
    bool valid = false;
    std::uint8_t width = 0;
    std::uint8_t height = 0;
    std::uint32_t address = 0;
    bool flipped = false;
    std::uint8_t palette = 0;
    bool priority = false;
    std::uint16_t x = 0;
  };
  struct Sprites {
    std::uint32_t patterns = 0;
    std::uint32_t table = 0;
    bool collision = false;
    bool overflow = false;
    std::array<Pixel, 512> pixels{};
    std::array<SpriteEntry, 80> cache{};
    std::array<SpriteMapping, 21> mappings{};
    std::uint8_t mapping_count = 0;
    bool mask_check = false;
    bool mask_active = false;
    std::uint8_t pattern_index = 0;
    std::uint8_t pattern_slice = 0;
    std::array<std::uint8_t, 20> visible{};
    std::uint8_t link = 0;
    std::uint8_t visible_count = 0;
    bool stop = false;
  };

  struct Slot {
    std::uint8_t target = 0;
    std::uint32_t address = 0;
    std::uint16_t data = 0;
    bool upper = false; // still to be written; in the read slot, has been read
    bool lower = false;
    std::uint8_t latency = 0;
    [[nodiscard]] bool empty() const { return !upper && !lower; }
    [[nodiscard]] bool full() const { return upper && lower; }
  };
  struct Dma {
    bool active = false;
    std::uint8_t mode = 0;
    std::uint32_t source = 0;
    std::uint16_t length = 0;
    std::uint16_t data = 0;
    bool wait = true;
    bool loaded = false;
    std::uint8_t preload = 0;
  };
  struct Command {
    bool second = false; // the next word is a command's second one
    std::uint8_t target = 0;
    bool ready = false;
    bool pending = false;
    std::uint32_t address = 0;
  };
  struct Interrupts {
    bool external = false;
    bool line = false;
    bool blank = false;
    bool blank_changed = false;
    std::uint8_t counter = 0;
    std::uint8_t delay = 0;
    std::uint8_t level = 0;
  };
  struct Beam {
    int slot = 0; // of the line
    bool under_way = false;
    bool refresh = false; // the slot is the memory's own
    bool drawn = false;   // the block's dots, not the backdrop
    bool top = false;
    int h = 0;
    int v = 0;
    int top_line = 0;
    int bottom_line = 0;
    int fast_place = 0;
    int row = kNoRow;
    bool field = false;
    bool h_blank = false;
    bool v_blank = false;
    bool refreshing = false;
    bool ram_busy = false;
    bool dot_active = false; // a colour that is written shows where the beam is
    std::uint16_t dot_colour = 0;
    bool frame_done = false;
    // as they were when the line or the picture began
    bool wide = false;
    bool fast_clock = false;
    bool display_on = false;
    bool woven = false;
    bool tall = false;
    bool shown_woven = false;
    bool shown_tall = false;
  };

  [[nodiscard]] bool drawing() const { return beam_.display_on && !beam_.v_blank; }
  [[nodiscard]] bool interlaced() const { return (r_.interlace & 1) != 0; }
  [[nodiscard]] bool double_height() const { return r_.interlace == 3; }
  [[nodiscard]] int rows_shown() const { return pal_ ? kPalRows : kNtscRows; }
  [[nodiscard]] std::uint8_t interrupt_delay() const { return beam_.wide ? 3 : 2; }
  [[nodiscard]] std::uint16_t counters() const {
    unsigned v = static_cast<unsigned>(beam_.v);
    if (interlaced()) {
      if ((r_.interlace & 2) != 0) {
        v <<= 1;
      }
      v = (v & ~1U) | (v >> 8 & 1);
    }
    return static_cast<std::uint16_t>((v & 0xFF) << 8 | static_cast<unsigned>(beam_.h));
  }

  // ---- a line, slot by slot ----
  static constexpr int kBlockSlots = 8;
  // The slots after the last column, counted from there.
  struct Tail {
    int scan;         // the first in which the next line's sprites are looked for
    int spare;        // slots that the program has
    int second_spare; // -1: there is none
    int window;       // after which the window's place is taken
    int planes;       // after which the planes' dots are cleared
    int scroll;       // the lines' scrolling is read; four sprite slots follow, then the column left of the first
    int count;
  };
  static constexpr Tail kWideTail = {6, 25, -1, 36, 36, 37, 50};
  static constexpr Tail kNarrowTail = {6, 19, 29, 19, 29, 30, 43};
  [[nodiscard]] const Tail& tail() const { return beam_.wide ? kWideTail : kNarrowTail; }
  [[nodiscard]] int blocks() const { return beam_.wide ? kWideDots / 16 : kNarrowDots / 16; }

  void begin_line() {
    beam_.slot = 0;
    beam_.wide = r_.wide;
    beam_.fast_clock = r_.fast_clock;
    beam_.fast_place = 0;
    beam_.h = 0;
    beam_.top = beam_.v == beam_.top_line;
    beam_.row = row_of(beam_.v);
    if (beam_.row != kNoRow) {
      wide_rows_[static_cast<std::size_t>(beam_.row)] = beam_.wide ? 1 : 0;
    }
    for (SpriteMapping& mapping : sprites_.mappings) {
      mapping.valid = false;
    }
    sprites_.mapping_count = 0;
    fill_border(0, kLeftBorder);
  }

  int begin_slot() {
    const int column_slots = blocks() * kBlockSlots;
    beam_.refresh = false;
    if (beam_.slot < column_slots) {
      const auto slot = static_cast<unsigned>(beam_.slot);
      const auto block = static_cast<int>(slot / kBlockSlots), place = static_cast<int>(slot % kBlockSlots);
      if (place == 0) {
        begin_column(block);
      }
      beam_.refresh = place == 1 && (block & 3) == 3;
    } else {
      const int place = beam_.slot - column_slots;
      if (place == tail().scroll + 5) {
        begin_column(-1);
      }
      beam_.refresh = place == tail().scroll + 6 && !drawing();
    }
    run_dma();
    return slot_clocks();
  }

  int slot_clocks() {
    // Between 320-dot lines most dots take five clocks and not four.
    constexpr std::array<std::uint8_t, 17> kFast = {5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4};
    const int first = beam_.wide ? 0xE6 : 0xEC;
    if (beam_.fast_clock && beam_.h >= first && beam_.h <= first + 0x10) {
      int clocks = 0;
      for (int dot = 0; dot < 4; ++dot) {
        clocks += kFast[static_cast<std::size_t>(beam_.fast_place)];
        beam_.fast_place = (beam_.fast_place + 1) % static_cast<int>(kFast.size());
      }
      return clocks;
    }
    return beam_.wide ? 16 : 20;
  }

  void end_slot() {
    count_across();
    show_colour_write();
    if ((beam_.display_on && !r_.display_on) || fifo_[0].empty()) {
      beam_.display_on = r_.display_on;
    }
    if (beam_.refresh) {
      beam_.refreshing = true;
      if (dma_.active && dma_.preload > 0) {
        dma_.preload = beam_.wide ? 6 : 4;
      }
    } else {
      if (!fifo_[0].empty()) { // else none is in
        for (Slot& slot : fifo_) {
          if (!slot.empty() && slot.latency > 0) {
            --slot.latency;
          }
        }
      }
      if (dma_.active && !beam_.refreshing) {
        fetch_dma();
      }
      beam_.refreshing = false;
      if (dma_.active && dma_.preload > 0) {
        --dma_.preload;
      }
    }
    beam_.ram_busy = true;

    const int column_slots = blocks() * kBlockSlots;
    if (beam_.slot < column_slots) {
      const auto slot = static_cast<unsigned>(beam_.slot);
      column_access(static_cast<int>(slot / kBlockSlots), static_cast<int>(slot % kBlockSlots));
      if (beam_.slot == column_slots - 1) {
        fill_border(kLeftBorder + (beam_.wide ? kWideDots : kNarrowDots), kRightBorder);
      }
    } else {
      tail_access(beam_.slot - column_slots);
    }
    if (++beam_.slot == column_slots + tail().count) {
      end_line();
      begin_line();
    }
  }

  void column_access(int block, int place) {
    switch (place) {
    case 0:
      fetch_mappings(plane_a_, block);
      break;
    case 1:
      if (!beam_.refresh) {
        spare_slot();
      }
      beam_.drawn = drawing() && !beam_.top;
      break;
    case 2:
      fetch_pattern(plane_a_, 0, block + 1);
      break;
    case 3:
      fetch_pattern(plane_a_, 1, block + 1);
      break;
    case 4:
      fetch_mappings(plane_b_, block);
      break;
    case 5:
      fetch_sprite_mapping();
      break;
    case 6:
      fetch_pattern(plane_b_, 0, block + 1);
      break;
    default:
      fetch_pattern(plane_b_, 1, block + 1);
      if (beam_.row != kNoRow) {
        draw_column(block);
      }
      break;
    }
  }

  void tail_access(int place) {
    const Tail& at = tail();
    const int left = place - (at.scroll + 5); // the column left of the first
    if (place < 2 || place == at.spare || place == at.second_spare) {
      spare_slot();
    } else if (place == at.scroll) {
      fetch_line_scroll();
    } else if (left == 0) {
      fetch_mappings(plane_a_, -1);
    } else if (left == 4) {
      fetch_mappings(plane_b_, -1);
    } else if (left == 2 || left == 3) {
      fetch_pattern(plane_a_, left - 2, 0);
      scan_sprites();
    } else if (left == 6 || left == 7) {
      fetch_pattern(plane_b_, left - 6, 0);
      scan_sprites();
    } else if (!beam_.refresh) {
      fetch_sprite_pattern();
      if (place >= at.scan) {
        scan_sprites();
      }
    }
    if (place == 1) {
      if (!r_.columns) {
        plane_a_.v_scroll = scroll_word(0);
        plane_b_.v_scroll = scroll_word(1);
      }
      clear_sprite_line();
    }
    if (place == at.window) {
      r_.line_window_x = r_.window_x;
      r_.line_window_right = r_.window_right;
      r_.line_window_y = r_.window_y;
      r_.line_window_down = r_.window_down;
    }
    if (place == at.planes) {
      plane_a_.pixels.fill({});
      plane_b_.pixels.fill({});
    }
  }

  void end_line() {
    // Sprites that the line had no slots left for
    if (sprites_.mappings[sprites_.pattern_index].valid && drawing()) {
      sprites_.overflow = true;
    }
    if (beam_.v != beam_.bottom_line) {
      return;
    }
    beam_.shown_woven = beam_.woven;
    beam_.shown_tall = beam_.tall;
    beam_.woven = interlaced();
    beam_.tall = r_.tall;
    beam_.field = !beam_.field;
    beam_.frame_done = true;
    set_frame_ends();
  }

  // ---- the counters ----
  // The line count jumps where the picture's sync is.
  void set_frame_ends() {
    if (pal_) {
      beam_.top_line = r_.tall ? 0x1D2 : 0x1CA;
      beam_.bottom_line = r_.tall ? 0x10A : 0x102;
    } else {
      beam_.top_line = r_.tall ? 0x000 : 0x1E5;
      beam_.bottom_line = r_.tall ? 0x1FF : 0x0EA;
    }
  }

  void count_across() {
    ++beam_.h;
    constexpr int kFirstPlain = 0x06, kEndPlain = 0x85; // nothing comes in this part of a line
    if (beam_.h >= kFirstPlain && beam_.h < kEndPlain && irq_.delay == 0) {
      settle_interrupts();
      return;
    }
    const int next_line = beam_.wide ? 0xA5 : 0x85;
    if (beam_.h == 0x100) {
      beam_.h = 0;
      link_.vdp_sound_interrupt(false);
      if (irq_.blank_changed) {
        irq_.blank_changed = false;
        if (beam_.v_blank) {
          link_.vdp_sound_interrupt(true);
          irq_.blank = true;
          irq_.delay = interrupt_delay();
        }
      }
    } else if (beam_.h == 0x05) {
      beam_.h_blank = false;
      link_.vdp_line_blank(false);
    } else if (beam_.h == next_line) {
      count_down();
    } else if (beam_.h == next_line + 0x0E) {
      beam_.h_blank = true;
      link_.vdp_line_blank(true);
    } else if (beam_.wide ? beam_.h == 0xB6 : beam_.h == 0x94) {
      beam_.h = beam_.wide ? 0xE4 : 0xE9;
    }
    if (irq_.delay > 0) {
      --irq_.delay;
    } else {
      settle_interrupts();
    }
  }

  void count_down() {
    if (beam_.v_blank) {
      irq_.counter = r_.line_interval;
    } else if (irq_.counter-- == 0) {
      irq_.counter = r_.line_interval;
      irq_.line = true;
      irq_.delay = interrupt_delay();
    }
    beam_.v = beam_.v == beam_.bottom_line ? beam_.top_line : (beam_.v + 1) & 0x1FF;
    check_blank();
  }

  void check_blank() {
    if (beam_.v == (r_.tall ? 0x0F0 : 0x0E0)) {
      set_blank(true);
    }
    if (beam_.v == 0x1FF) {
      set_blank(false);
    }
  }
  void set_blank(bool on) {
    if (beam_.v_blank != on) {
      irq_.blank_changed = true;
      if (!on) {
        beam_.top_line = beam_.v;
      }
    }
    beam_.v_blank = on;
  }

  void settle_interrupts() {
    irq_.level = static_cast<std::uint8_t>(irq_.blank && r_.blank_interrupt         ? 6
                                           : irq_.line && r_.line_interrupt         ? 4
                                           : irq_.external && r_.external_interrupt ? 2
                                                                                    : 0);
  }

  // ---- the memories ----
  // With 128K chosen but 64K fitted, a word is one byte twice.
  static std::size_t odd_place(std::uint32_t address) {
    return (address >> 1 & 0x7E00) | (address & 0x01FE) | (address >> 9 & 1);
  }
  [[nodiscard]] std::uint16_t read_word(std::uint32_t address) const {
    if (!r_.wide_vram) {
      return vram_[address % kVramWords];
    }
    const std::uint16_t word = vram_[odd_place(address)];
    const unsigned byte = (address & 1) != 0 ? word >> 8 : word & 0xFFU;
    return static_cast<std::uint16_t>(byte << 8 | byte);
  }
  void write_word(std::uint32_t address, std::uint16_t value) {
    if (!r_.wide_vram) {
      vram_[address % kVramWords] = value;
    } else {
      std::uint16_t& word = vram_[odd_place(address)];
      word = static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0x00FF) | value << 8
                                                           : (word & 0xFF00) | (value & 0x00FF));
    }
    keep_sprite(address, value);
  }
  [[nodiscard]] std::uint8_t read_byte(std::uint32_t address) const {
    const std::uint16_t word = read_word((address & kAddressMask) >> 1);
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  void write_byte(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    const std::uint16_t word = read_word(address >> 1);
    write_word(address >> 1,
               static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0x00FF) | value << 8));
  }
  [[nodiscard]] std::uint16_t scroll_word(std::uint32_t address) const {
    address &= 0x3F;
    return vsram_[address < kScrollWords ? address : 0];
  }
  void write_scroll(std::uint32_t address, std::uint16_t value) {
    address &= 0x3F;
    if (address < kScrollWords) {
      vsram_[address] = value & 0x7FF;
    }
  }
  void write_colour(std::uint32_t address, std::uint16_t value) {
    const auto colour = static_cast<std::uint16_t>((value >> 1 & 0x007) | (value >> 2 & 0x038) | (value >> 3 & 0x1C0));
    cram_[address & 0x3F] = colour;
    beam_.dot_colour = colour;
    beam_.dot_active = true;
  }
  [[nodiscard]] std::uint16_t colour_word(std::uint32_t address) const {
    const unsigned colour = cram_[address & 0x3F];
    return static_cast<std::uint16_t>((colour & 0x007) << 1 | (colour & 0x038) << 2 | (colour & 0x1C0) << 3);
  }

  // ---- the queue of writes, the word read ahead, and DMA ----
  void spare_slot() { beam_.ram_busy = run_queue() || run_prefetch(); }

  void queue(std::uint8_t target, std::uint32_t address, std::uint16_t data) {
    for (Slot& slot : fifo_) {
      if (slot.empty()) {
        slot = {target, address, data, true, true, 2};
        return;
      }
    }
  }

  void advance_queue() {
    if (command_.pending && dma_.mode == kFill) {
      // A fill begins with the write; into the other two memories it takes the next one's word.
      dma_.data = fifo_[0].target == kWriteVram ? fifo_[0].data : fifo_[1].data;
      dma_.loaded = true;
      dma_.wait = false;
    }
    std::ranges::rotate(fifo_, fifo_.begin() + 1);
  }

  bool run_queue() {
    Slot& slot = fifo_[0];
    if (slot.empty() || slot.latency > 0 || (dma_.active && dma_.preload > 0)) {
      return false;
    }
    if ((slot.target == kWriteVram || slot.target == kReadVram) && !r_.wide_vram) {
      const bool writes = slot.target == kWriteVram;
      if (slot.lower) {
        slot.lower = false;
        if (writes) {
          write_byte(slot.address ^ 1, static_cast<std::uint8_t>(slot.data));
        }
        return true;
      }
      slot.upper = false;
      if (writes) {
        write_byte(slot.address, static_cast<std::uint8_t>(slot.data >> 8));
      }
      advance_queue();
      return true;
    }
    if (slot.target == kWriteVram) {
      write_byte(slot.address | 1, static_cast<std::uint8_t>(slot.data));
    } else if (slot.target == kWriteCram) {
      write_colour(slot.address >> 1, slot.data);
    } else if (slot.target == kWriteVsram) {
      write_scroll(slot.address >> 1, slot.data);
    }
    slot.lower = false;
    slot.upper = false;
    advance_queue();
    return true;
  }

  void prefetch(std::uint8_t target) {
    if ((target & 1) == 0) {
      prefetch_.upper = false;
      prefetch_.lower = false;
    }
  }

  bool run_prefetch() {
    if (prefetch_.full()) {
      return false;
    }
    const std::uint32_t address = command_.address;
    if (command_.target == kReadVram && !r_.wide_vram) {
      if (!prefetch_.lower) {
        prefetch_.lower = true;
        prefetch_.data = static_cast<std::uint16_t>((prefetch_.data & 0xFF00) | read_byte(address | 1));
        return true;
      }
      prefetch_.data = static_cast<std::uint16_t>((prefetch_.data & 0x00FF) | read_byte(address & ~1U) << 8);
    } else if (command_.target == kReadVram) {
      const std::uint8_t byte = read_byte(address | 1);
      prefetch_.data = static_cast<std::uint16_t>(byte << 8 | byte);
    } else if (command_.target == kReadVsram) {
      prefetch_.data = static_cast<std::uint16_t>(scroll_word(address >> 1) | (fifo_[0].data & 0xF800));
    } else if (command_.target == kReadCram) {
      prefetch_.data = static_cast<std::uint16_t>(colour_word(address >> 1) | (fifo_[0].data & ~0x0EEEU));
    } else if (command_.target == kReadByte) {
      prefetch_.data = static_cast<std::uint16_t>((fifo_[0].data & 0xFF00) | read_byte(address ^ 1));
    }
    prefetch_.lower = true;
    prefetch_.upper = true;
    command_.ready = true;
    return true;
  }

  // From the 68000's memory the chip takes its bus at once.
  void dma_claim_bus() { dma_.active = command_.pending && !dma_.wait && dma_.mode < kFill; }

  void fetch_dma() {
    if (!dma_.loaded) {
      dma_.data = link_.vdp_read((dma_.mode & 1U) << 23 | dma_.source << 1);
      dma_.loaded = true;
    }
  }

  void run_dma() {
    if (!command_.pending || dma_.wait) {
      return;
    }
    if (dma_.mode < kFill) {
      if (!queue_full() && dma_.loaded) {
        dma_.loaded = false;
        queue(command_.target, command_.address, dma_.data);
        dma_step();
      }
    } else if (dma_.mode == kFill) {
      if (fifo_[0].empty() && !beam_.ram_busy) {
        if (command_.target == kWriteVram) {
          write_byte(command_.address ^ 1, static_cast<std::uint8_t>(dma_.data >> 8));
        } else if (command_.target == kWriteCram) {
          write_colour(command_.address >> 1, dma_.data);
        } else if (command_.target == kWriteVsram) {
          write_scroll(command_.address >> 1, dma_.data);
        }
        beam_.ram_busy = true;
        dma_step();
      }
    } else if (!beam_.ram_busy) {
      beam_.ram_busy = true;
      if (!dma_.loaded) {
        dma_.loaded = true;
        dma_.data = read_byte(dma_.source ^ 1);
        return;
      }
      dma_.loaded = false;
      write_byte(command_.address ^ 1, static_cast<std::uint8_t>(dma_.data));
      dma_step();
    }
  }

  void dma_step() {
    dma_.source = (dma_.source & 0x3F0000) | ((dma_.source + 1) & 0xFFFF); // it stays in its 128K
    command_.address = (command_.address + r_.increment) & kAddressMask;
    if (--dma_.length == 0) {
      command_.pending = false;
      dma_.wait = true;
      dma_.preload = 0;
      dma_claim_bus();
    }
  }

  // ---- the planes ----
  void begin_column(int block) {
    if (r_.columns) {
      if (block < 0) {
        // No word is kept for the column that fine scrolling lets in at the left: what is on the bus is taken.
        plane_a_.v_scroll = plane_b_.v_scroll = beam_.wide ? scroll_word(38) & scroll_word(39) & 0x3FF : 0;
      } else {
        const auto at = static_cast<std::uint32_t>(block) * 2;
        plane_a_.v_scroll = scroll_word(at) & 0x3FF;
        plane_b_.v_scroll = scroll_word(at + 1) & 0x3FF;
      }
    }
    begin_column(plane_a_);
    begin_column(plane_b_);

    if (block < 0) {
      plane_a_.windowed = {false, false};
      return;
    }
    plane_a_.windowed[0] = plane_a_.windowed[1];
    plane_a_.windowed[1] =
        (block * 16 < r_.line_window_x) != r_.line_window_right || (beam_.v < r_.line_window_y) != r_.line_window_down;
    if (plane_a_.windowed[1]) {
      plane_a_.column_table = beam_.wide ? r_.window_table & ~0x400U : r_.window_table;
      plane_a_.column_h_mask = beam_.wide ? 63 : 31;
      plane_a_.column_v_mask = 31;
      plane_a_.column_h_scroll = 0;
      plane_a_.column_v_scroll = 0;
    }
  }
  void begin_column(Plane& plane) const {
    plane.column_table = plane.table;
    plane.column_h_mask = 32 * (1 + r_.table_width) - 1;
    plane.column_v_mask = 32 * (1 + r_.table_height) - 1;
    plane.column_h_scroll = plane.h_scroll;
    plane.column_v_scroll = plane.v_scroll;
    // The size that isn't allowed, 2
    if (r_.table_height == 2) {
      plane.column_v_mask = 0x7F & ~(1 << 6);
    }
    if (r_.table_width == 2) {
      plane.column_h_mask = 31;
      plane.column_v_mask = 0;
    }
  }

  void fetch_line_scroll() {
    if (!drawing()) {
      spare_slot();
      return;
    }
    constexpr std::array<unsigned, 4> kLines = {0x00, 0x07, 0xF8, 0xFF};
    const std::uint32_t address =
        r_.h_scroll_table + ((static_cast<unsigned>(beam_.v) & kLines[r_.h_scroll_mode]) << 1);
    plane_a_.h_scroll = read_word(address) & 0x3FF;
    plane_b_.h_scroll = read_word(address + 1) & 0x3FF;
  }

  static void add_word(std::array<std::uint32_t, 4>& words, std::uint32_t newest) {
    words = {words[1], words[2], words[3], newest};
  }
  void fetch_mappings(Plane& plane, int block) {
    if (!drawing()) {
      spare_slot();
      return;
    }
    const int doubled = double_height() ? 1 : 0;
    const int last_line = 7 + doubled * 8;
    const int x = block * 16 - (plane.column_h_scroll & ~15);
    const int y = (doubled != 0 ? beam_.v << 1 | (beam_.field ? 1 : 0) : beam_.v) + plane.column_v_scroll;
    const int tile_x = x >> 3 & plane.column_h_mask;
    const int tile_y = y >> (3 + doubled) & plane.column_v_mask;
    std::uint32_t address =
        plane.column_table + (static_cast<unsigned>(tile_y * (1 + plane.column_h_mask) + tile_x) & 0xFFF);
    for (Mapping& mapping : plane.mappings) {
      const std::uint16_t word = read_word(address++);
      const int row = (word & 0x1000) != 0 ? (y & last_line) ^ last_line : y & last_line;
      mapping.address = ((word & 0x7FFU) << (4 + doubled)) + static_cast<unsigned>(row << 1);
      mapping.flipped = (word & 0x0800) != 0;
      add_word(plane.extras, (word >> 13 & 7U) * 0x11111111U);
    }
  }

  // The eight dots the other way round
  static std::uint32_t flip(std::uint32_t dots) {
    dots = dots >> 16 | dots << 16;
    dots = (dots >> 8 & 0x00FF00FFU) | (dots << 8 & 0xFF00FF00U);
    return (dots >> 4 & 0x0F0F0F0FU) | (dots << 4 & 0xF0F0F0F0U);
  }
  [[nodiscard]] std::uint32_t read_pattern(std::uint32_t base, std::uint32_t address, bool flipped) const {
    const std::uint32_t dots = static_cast<std::uint32_t>(read_word(base | (address & 0x7FFF))) << 16 |
                               read_word(base | ((address + 1) & 0x7FFF));
    return flipped ? flip(dots) : dots;
  }

  // Sixteen of the last 32 dots, all but the newest `after`.
  static std::uint64_t last_dots(const std::array<std::uint32_t, 4>& words, int after) {
    const std::uint64_t older = std::uint64_t{words[0]} << 32 | words[1];
    const std::uint64_t newer = std::uint64_t{words[2]} << 32 | words[3];
    return after == 0 ? newer : newer >> (after * 4) | older << (64 - after * 4);
  }
  // Four bits of each word are a dot, the upper ones the first: its colour, and its palette with the priority.
  static void spread(std::uint32_t colours, std::uint32_t extras, Pixel* to) {
    constexpr std::uint64_t kOnes = 0x0101010101010101U;
    const auto bytes = [](std::uint64_t value) {
      value = (value | value << 16) & 0x0000FFFF0000FFFFU;
      value = (value | value << 8) & 0x00FF00FF00FF00FFU;
      return (value | value << 4) & 0x0F0F0F0F0F0F0F0FU;
    };
    const std::uint64_t dots = bytes(colours), extra = bytes(extras);
    const std::uint64_t solid = ((dots + kOnes * 0x0F) >> 4 & kOnes) * 0xFF;
    const std::uint64_t whole = (dots | (extra & kOnes * 3) << 4) & solid;
    for (int dot = 0; dot < 8; ++dot) {
      const int shift = 56 - dot * 8;
      to[dot] = {static_cast<std::uint8_t>(whole >> shift), (extra >> shift & 4) != 0};
    }
  }

  // `column` is the pair of tiles, the one left of the picture being the first.
  void fetch_pattern(Plane& plane, int half, int column) {
    if (!drawing()) {
      spare_slot();
      return;
    }
    const Mapping& mapping = plane.mappings[static_cast<std::size_t>(half)];
    add_word(plane.colours, read_pattern(plane.patterns, mapping.address, mapping.flipped));
    if (half == 0) {
      return;
    }
    const int fine = plane.column_h_scroll & 15;
    const int line_fine = plane.h_scroll & 15;
    // Right of a window at the left, fine scrolling lets the next column in and not the one before.
    const bool window_ends = plane.windowed[0] && !plane.windowed[1] && line_fine != 0;
    if (!window_ends) {
      const std::uint64_t dots = last_dots(plane.colours, fine), extras = last_dots(plane.extras, fine);
      Pixel* const to = &plane.pixels[static_cast<std::size_t>(column * 16)];
      spread(static_cast<std::uint32_t>(dots >> 32), static_cast<std::uint32_t>(extras >> 32), to);
      spread(static_cast<std::uint32_t>(dots), static_cast<std::uint32_t>(extras), to + 8);
      return;
    }
    for (int dot = 0; dot < 16; ++dot) {
      int back = 15 - dot + fine; // how long ago it was read
      if (dot < line_fine) {
        back -= 16;
      }
      const std::size_t word = 3 - static_cast<std::size_t>(back >> 3);
      const int shift = (back & 7) * 4;
      const unsigned colour = plane.colours[word] >> shift & 0xF;
      const unsigned extra = plane.extras[word] >> shift & 7;
      plane.pixels[static_cast<std::size_t>(column * 16 + dot)] = {
          static_cast<std::uint8_t>(colour != 0 ? colour | (extra & 3) << 4 : 0), (extra & 4) != 0};
    }
  }

  // ---- the sprites ----
  [[nodiscard]] int most_sprites() const { return beam_.wide ? 80 : 64; }
  [[nodiscard]] int most_on_line() const { return beam_.wide ? 20 : 16; }
  [[nodiscard]] std::uint32_t sprite_table() const { return beam_.wide ? sprites_.table & ~0x1FFU : sprites_.table; }
  // The line that the sprites are being found or fetched for, as the table counts them.
  [[nodiscard]] int sprite_line() const {
    const int line = 129 + (beam_.v >= 0x100 ? beam_.v - 0x200 : beam_.v);
    return double_height() ? line << 1 | (beam_.field ? 1 : 0) : line;
  }

  // The chip has the first half of every entry in a memory of its own, which only writes to the table reach.
  void keep_sprite(std::uint32_t address, std::uint16_t value) {
    const std::uint32_t mask = r_.wide_vram ? 0xFFFF : 0x7FFF;
    const std::uint32_t at = ((address & mask) - (sprite_table() & mask)) & 0xFFFF;
    if (at >= static_cast<std::uint32_t>(most_sprites()) * 4) {
      return;
    }
    SpriteEntry& entry = sprites_.cache[at >> 2];
    if ((at & 3) == 0) {
      entry.y = value & 0x3FF;
    } else if ((at & 3) == 1) {
      entry.link = value & 0x7F;
      entry.height = value >> 8 & 3;
      entry.width = value >> 10 & 3;
    }
  }

  void clear_sprite_line() {
    for (Pixel& pixel : sprites_.pixels) {
      pixel.colour = 0;
    }
    sprites_.link = 0;
    sprites_.visible_count = 0;
    sprites_.stop = false;
    sprites_.pattern_index = 0;
    sprites_.pattern_slice = 0;
    sprites_.mask_active = false;
  }

  // Two entries a slot, along the table's links.
  void scan_sprites() {
    if (!drawing()) {
      return;
    }
    const int doubled = double_height() ? 1 : 0;
    const int y = sprite_line();
    if (r_.no_scan) {
      sprites_.stop = true;
    }
    for (int entry = 0; entry < 2 && !sprites_.stop; ++entry) {
      const std::uint8_t id = sprites_.link;
      const SpriteEntry& sprite = sprites_.cache[id];
      sprites_.link = sprite.link;
      if (sprite.link == 0 || sprite.link >= most_sprites()) {
        sprites_.stop = true;
      }
      const int first = sprite.y & (doubled != 0 ? 0x3FF : 0x1FF);
      const int height = (1 + sprite.height) << (3 + doubled);
      if (y < first || y >= first + height) {
        continue;
      }
      if (sprites_.visible_count == most_on_line()) {
        sprites_.overflow = true;
        sprites_.stop = true;
      } else {
        sprites_.visible[sprites_.visible_count++] = id;
      }
    }
  }

  void fetch_sprite_mapping() {
    if (!drawing()) {
      spare_slot();
      return;
    }
    // Those that were found come last: the slots of the missing ones pass first.
    if (r_.no_mapping || sprites_.visible_count++ < most_on_line()) {
      return;
    }
    const int doubled = double_height() ? 1 : 0;
    const std::uint8_t id = sprites_.visible[sprites_.mapping_count];
    const SpriteEntry& sprite = sprites_.cache[id];
    SpriteMapping& mapping = sprites_.mappings[sprites_.mapping_count++];
    const std::uint32_t address = sprite_table() + id * 4U + 2;
    const std::uint16_t pattern = read_word(address);
    mapping.valid = true;
    mapping.width = sprite.width;
    mapping.height = sprite.height;
    mapping.flipped = (pattern & 0x0800) != 0;
    mapping.palette = pattern >> 13 & 3;
    mapping.priority = (pattern & 0x8000) != 0;
    mapping.x = read_word(address + 1) & 0x1FF;

    int row = sprite_line() - (sprite.y & (doubled != 0 ? 0x3FF : 0x1FF));
    if ((pattern & 0x1000) != 0) {
      row = ((1 + sprite.height) << (3 + doubled)) - 1 - row;
    }
    row &= doubled != 0 ? 63 : 31;
    mapping.address = ((pattern & 0x7FFU) << (4 + doubled)) +
                      static_cast<unsigned>((row >> (3 + doubled)) << (4 + doubled)) +
                      static_cast<unsigned>((row & (7 + doubled * 8)) << 1);
  }

  void fetch_sprite_pattern() {
    if (!drawing()) {
      spare_slot();
      return;
    }
    SpriteMapping& sprite = sprites_.mappings[sprites_.pattern_index];
    if (r_.no_patterns) {
      sprite.valid = false;
    }
    if (!sprite.valid) {
      sprites_.mask_check = false;
      return;
    }
    if (!sprites_.mask_active) {
      if (sprites_.mask_check && sprite.x == 0) {
        sprites_.mask_active = true; // one at the very left hides those after it
      } else {
        draw_sprite_slice(sprite);
        if (sprite.x != 0) {
          sprites_.mask_check = true;
        }
      }
    }
    if (++sprites_.pattern_slice > sprite.width) {
      sprites_.pattern_slice = 0;
      ++sprites_.pattern_index;
    }
  }

  void draw_sprite_slice(const SpriteMapping& sprite) {
    const int doubled = double_height() ? 1 : 0;
    const int tile = sprite.flipped ? sprite.width - sprites_.pattern_slice : sprites_.pattern_slice;
    const std::uint32_t address = sprite.address + (static_cast<unsigned>(tile * (1 + sprite.height)) << (4 + doubled));
    std::uint32_t dots = read_pattern(sprites_.patterns, address, sprite.flipped);
    const unsigned left = sprite.x + sprites_.pattern_slice * 8U - 128U;
    for (unsigned index = 0; index < 8; ++index) {
      Pixel& pixel = sprites_.pixels[(left + index) & 0x1FF];
      const auto colour = static_cast<std::uint8_t>(dots >> 28);
      dots <<= 4;
      if (pixel.solid()) {
        sprites_.collision = sprites_.collision || colour != 0;
      } else {
        // An empty dot of a later sprite takes the place too, with its palette and priority.
        pixel = {static_cast<std::uint8_t>(colour | sprite.palette << 4), sprite.priority};
      }
    }
  }

  // ---- the dots ----
  // The row of the picture that a line is on.
  [[nodiscard]] int row_of(int line) const {
    int row = line;
    if (pal_) {
      const int end = beam_.tall ? 0x108 : 0x100;
      const int begin = beam_.tall ? 0x1E2 : 0x1DA;
      if (line >= end && line < begin) {
        return kNoRow;
      }
      row = (line >= 0x108 ? line - (0x1E2 - 0x108) : line) + kPalTopRow - (beam_.tall ? 8 : 0);
    } else {
      if (line >= 0x0E8 && line < 0x1F5) {
        return kNoRow;
      }
      row = (line >= 0x0E8 ? line - (0x1F5 - 0x0E8) : line) + kNtscTopRow;
    }
    row %= rows_shown();
    return beam_.woven ? row * 2 + (beam_.field ? 1 : 0) : row;
  }

  static constexpr int kShadow = 0;
  static constexpr int kNormal = 1;
  static constexpr int kHighlight = 2;
  // As the converters give them, measured: the steps are uneven.
  static constexpr std::array<std::array<std::uint8_t, 8>, 3> kLevels = {{{0, 29, 52, 70, 87, 101, 116, 130},
                                                                          {0, 52, 87, 116, 144, 172, 206, 255},
                                                                          {130, 144, 158, 172, 187, 206, 228, 255}}};
  static constexpr std::array<std::uint32_t, 3 * 512> kColours = [] {
    std::array<std::uint32_t, 3 * 512> colours{};
    for (std::size_t index = 0; index < colours.size(); ++index) {
      const auto& levels = kLevels[index >> 9];
      colours[index] = kBlack | static_cast<std::uint32_t>(levels[index & 7]) << 16 |
                       static_cast<std::uint32_t>(levels[index >> 3 & 7]) << 8 | levels[index >> 6 & 7];
    }
    return colours;
  }();
  static std::uint32_t shade(std::uint16_t colour, int mode) {
    return kColours[static_cast<std::size_t>(mode) << 9 | colour];
  }

  [[nodiscard]] std::uint32_t backdrop() const { return shade(cram_[r_.backdrop], kNormal) & backdrop_mask_; }

  [[nodiscard]] std::uint32_t* row_dots() { return &picture_[static_cast<std::size_t>(beam_.row) * kRowDots]; }
  void fill_border(int first, int count) {
    if (beam_.row != kNoRow) {
      std::fill_n(row_dots() + first, count, backdrop());
    }
  }

  // A colour that a program writes while the beam is in the picture shows as a dot there.
  void show_colour_write() {
    if (!beam_.dot_active) {
      return;
    }
    put_dot(beam_.h * 2 + 1);
    if (drawing() || fifo_[0].empty() || fifo_[0].target != kWriteCram) {
      beam_.dot_active = false;
      return;
    }
    if (fifo_[0].latency > 1 || beam_.refreshing) {
      beam_.dot_colour = cram_[r_.backdrop];
    }
    put_dot(beam_.h * 2 + 2);
  }
  void put_dot(int place) {
    const int dot = place - (beam_.wide ? 0x0D : 0x0B);
    const int most = kLeftBorder + (beam_.wide ? kWideDots : kNarrowDots) + kRightBorder;
    if (beam_.row != kNoRow && dot >= 0 && dot < most) {
      row_dots()[dot] = shade(beam_.dot_colour, kNormal);
    }
  }

  void draw_column(int block) {
    std::uint32_t* out = row_dots() + kLeftBorder + block * 16;
    if (!beam_.drawn) {
      std::fill_n(out, 16, backdrop());
      return;
    }
    if (!r_.shadows && !r_.planes_off && r_.forced_plane == 0) {
      mix_column(static_cast<std::size_t>(block * 16), out);
      if (r_.left_blank && block == 0) {
        std::fill_n(out, 8, backdrop());
      }
      return;
    }
    for (int dot = 0; dot < 16; ++dot) {
      const auto x = static_cast<std::size_t>(block * 16 + dot);
      out[dot] = r_.left_blank && x < 8 ? backdrop()
                                        : mix(plane_a_.pixels[16 + x], plane_b_.pixels[16 + x], sprites_.pixels[x]);
    }
  }

  // As mix(), where there is no more to it than which of the three is on top: the sprite, then A, then B, but first
  // those with priority.
  void mix_column(std::size_t x, std::uint32_t* out) const {
    const auto ranked = [](const Pixel& pixel, unsigned rank) {
      const unsigned place = rank + (pixel.priority ? 4U : 0U);
      return static_cast<std::uint16_t>((pixel.colour & 0xF) != 0 ? place << 8 | pixel.colour : 0U);
    };
    const Pixel* const a = &plane_a_.pixels[16 + x];
    const Pixel* const b = &plane_b_.pixels[16 + x];
    const Pixel* const s = &sprites_.pixels[x];
    const std::uint32_t behind = backdrop();
    for (std::size_t dot = 0; dot < 16; ++dot) {
      const std::uint16_t top = greatest(ranked(s[dot], 3), ranked(a[dot], 2), ranked(b[dot], 1));
      out[dot] = top != 0 ? shade(cram_[top & 0x3F], kNormal) : behind;
    }
  }

  [[nodiscard]] std::uint32_t mix(Pixel a, Pixel b, Pixel s) const {
    Pixel ground = {r_.backdrop, false};
    const std::array<Pixel, 4> forced = {ground, s, a, b};
    if (r_.planes_off) {
      ground = forced[r_.forced_plane];
      a = b = s = {};
    }
    bool is_backdrop = false;
    Pixel behind = ground;
    if (a.above() || (a.solid() && !b.above())) {
      behind = a;
    } else if (b.solid()) {
      behind = b;
    } else {
      is_backdrop = !r_.planes_off || r_.forced_plane == 0;
    }
    const bool sprite = s.above() || (s.solid() && !b.above() && !a.above());
    Pixel shown = sprite ? s : behind;
    int mode = kNormal;
    if (r_.shadows) {
      mode = a.priority || b.priority ? kNormal : kShadow;
      if (sprite) {
        switch (s.colour) {
        case 0x0E:
        case 0x1E:
        case 0x2E:
          mode = kNormal;
          break;
        case 0x3E: // it lights what is behind it
          ++mode;
          shown = behind;
          break;
        case 0x3F: // and this one darkens it
          mode = kShadow;
          shown = behind;
          break;
        default:
          mode = s.priority ? kNormal : mode;
          break;
        }
      }
    }
    if (!r_.planes_off && r_.forced_plane != 0) {
      const Pixel with = forced[r_.forced_plane];
      if (is_backdrop && !sprite) {
        shown = with;
      }
      shown.colour &= with.colour;
    }
    return shade(cram_[shown.colour & 0x3F], mode) & (is_backdrop && !sprite ? backdrop_mask_ : 0xFFFFFFFFU);
  }

  // ---- the registers ----
  void write_register(int index, std::uint8_t value) {
    if (!r_.mode5 && index > 0x0A) {
      return;
    }
    const auto bit = [value](int number) { return (value >> number & 1) != 0; };
    switch (index) {
    case 0x00:
      if (!r_.latch_counters && bit(1)) {
        r_.latched_counters = counters();
      }
      r_.latch_counters = bit(1);
      r_.line_interrupt = bit(4);
      irq_.delay = interrupt_delay();
      r_.left_blank = bit(5);
      break;
    case 0x01:
      r_.mode5 = bit(2);
      if (r_.tall != bit(3)) {
        r_.tall = bit(3);
        check_blank();
      }
      r_.dma_on = bit(4);
      r_.blank_interrupt = bit(5);
      irq_.delay = interrupt_delay();
      r_.display_on = bit(6);
      r_.wide_vram = bit(7);
      break;
    case 0x02:
      plane_a_.table = (value >> 3 & 0xFU) << 12;
      break;
    case 0x03:
      r_.window_table = (value >> 1 & 0x3FU) << 10;
      break;
    case 0x04:
      plane_b_.table = (value & 0xFU) << 12;
      break;
    case 0x05:
      sprites_.table = value * 0x100U;
      break;
    case 0x06:
      sprites_.patterns = bit(5) ? 0x8000 : 0;
      break;
    case 0x07:
      r_.backdrop = value & 0x3F;
      break;
    case 0x0A:
      r_.line_interval = value;
      break;
    case 0x0B:
      r_.h_scroll_mode = value & 3;
      r_.columns = bit(2);
      r_.external_interrupt = bit(3);
      break;
    case 0x0C:
      r_.wide = bit(0);
      r_.interlace = value >> 1 & 3;
      r_.shadows = bit(3);
      r_.fast_clock = bit(7);
      break;
    case 0x0D:
      r_.h_scroll_table = (value & 0x7FU) << 9;
      break;
    case 0x0E:
      plane_a_.patterns = bit(0) ? 0x8000 : 0;
      plane_b_.patterns = bit(0) && bit(4) ? 0x8000 : 0;
      break;
    case 0x0F:
      r_.increment = value;
      break;
    case 0x10:
      r_.table_width = value & 3;
      r_.table_height = value >> 4 & 3;
      break;
    case 0x11:
      r_.window_x = (value & 0x1F) << 4;
      r_.window_right = bit(7);
      break;
    case 0x12:
      r_.window_y = (value & 0x1F) << 3;
      r_.window_down = bit(7);
      break;
    case 0x13:
      dma_.length = static_cast<std::uint16_t>((dma_.length & 0xFF00) | value);
      break;
    case 0x14:
      dma_.length = static_cast<std::uint16_t>((dma_.length & 0x00FF) | value << 8);
      break;
    case 0x15:
      dma_.source = (dma_.source & 0x3FFF00) | value;
      break;
    case 0x16:
      dma_.source = (dma_.source & 0x3F00FF) | value * 0x100U;
      break;
    case 0x17:
      dma_.source = (dma_.source & 0x00FFFF) | (value & 0x3FU) << 16;
      dma_.mode = value >> 6 & 3;
      break;
    default:
      break;
    }
  }

  // ---- the state ----
  void sync_registers(emu::StateArchive& archive) {
    archive.section("registers", 1, [&] {
      archive.sync("left_blank", r_.left_blank);
      archive.sync("line_interrupt", r_.line_interrupt);
      archive.sync("latch_counters", r_.latch_counters);
      archive.sync("latched_counters", r_.latched_counters);
      archive.sync("mode5", r_.mode5);
      archive.sync("tall", r_.tall);
      archive.sync("dma_on", r_.dma_on);
      archive.sync("blank_interrupt", r_.blank_interrupt);
      archive.sync("display_on", r_.display_on);
      archive.sync("wide_vram", r_.wide_vram);
      archive.sync("window_table", r_.window_table);
      archive.sync("backdrop", r_.backdrop);
      archive.sync("line_interval", r_.line_interval);
      archive.sync("h_scroll_mode", r_.h_scroll_mode);
      archive.sync("columns", r_.columns);
      archive.sync("external_interrupt", r_.external_interrupt);
      archive.sync("wide", r_.wide);
      archive.sync("interlace", r_.interlace);
      archive.sync("shadows", r_.shadows);
      archive.sync("fast_clock", r_.fast_clock);
      archive.sync("h_scroll_table", r_.h_scroll_table);
      archive.sync("increment", r_.increment);
      archive.sync("table_width", r_.table_width);
      archive.sync("table_height", r_.table_height);
      archive.sync("window_x", r_.window_x);
      archive.sync("window_right", r_.window_right);
      archive.sync("window_y", r_.window_y);
      archive.sync("window_down", r_.window_down);
      archive.sync("line_window_x", r_.line_window_x);
      archive.sync("line_window_right", r_.line_window_right);
      archive.sync("line_window_y", r_.line_window_y);
      archive.sync("line_window_down", r_.line_window_down);
      archive.sync("test_address", r_.test_address);
      archive.sync("forced_plane", r_.forced_plane);
      archive.sync("planes_off", r_.planes_off);
      archive.sync("no_scan", r_.no_scan);
      archive.sync("no_mapping", r_.no_mapping);
      archive.sync("no_patterns", r_.no_patterns);
    });
  }

  // Dots as a colour with the priority above it.
  template <std::size_t Count>
  static void sync_dots(emu::StateArchive& archive, std::array<Pixel, Count>& pixels) {
    std::array<std::uint8_t, Count> packed{};
    for (std::size_t index = 0; index < Count; ++index) {
      packed[index] = static_cast<std::uint8_t>(pixels[index].colour | (pixels[index].priority ? 0x80 : 0));
    }
    archive.sync_array("dots", std::span(packed));
    if (archive.is_reading()) {
      for (std::size_t index = 0; index < Count; ++index) {
        pixels[index] = {static_cast<std::uint8_t>(packed[index] & 0x3F), (packed[index] & 0x80) != 0};
      }
    }
  }

  static void sync_plane(emu::StateArchive& archive, Plane& plane) {
    archive.sync("table", plane.table);
    archive.sync("patterns", plane.patterns);
    archive.sync("h_scroll", plane.h_scroll);
    archive.sync("v_scroll", plane.v_scroll);
    archive.sync("column_table", plane.column_table);
    archive.sync("column_h_mask", plane.column_h_mask);
    archive.sync("column_v_mask", plane.column_v_mask);
    archive.sync("column_h_scroll", plane.column_h_scroll);
    archive.sync("column_v_scroll", plane.column_v_scroll);
    archive.sync("windowed0", plane.windowed[0]);
    archive.sync("windowed1", plane.windowed[1]);
    archive.sync("address0", plane.mappings[0].address);
    archive.sync("flipped0", plane.mappings[0].flipped);
    archive.sync("address1", plane.mappings[1].address);
    archive.sync("flipped1", plane.mappings[1].flipped);
    archive.sync_array("colours", std::span(plane.colours));
    archive.sync_array("extras", std::span(plane.extras));
    sync_dots(archive, plane.pixels);
  }

  void sync_sprites(emu::StateArchive& archive) {
    archive.section("sprites", 1, [&] {
      archive.sync("patterns", sprites_.patterns);
      archive.sync("table", sprites_.table);
      archive.sync("collision", sprites_.collision);
      archive.sync("overflow", sprites_.overflow);
      sync_dots(archive, sprites_.pixels);
      for (SpriteEntry& entry : sprites_.cache) {
        archive.sync("y", entry.y);
        archive.sync("link", entry.link);
        archive.sync("height", entry.height);
        archive.sync("width", entry.width);
      }
      for (SpriteMapping& mapping : sprites_.mappings) {
        archive.sync("valid", mapping.valid);
        archive.sync("width", mapping.width);
        archive.sync("height", mapping.height);
        archive.sync("address", mapping.address);
        archive.sync("flipped", mapping.flipped);
        archive.sync("palette", mapping.palette);
        archive.sync("priority", mapping.priority);
        archive.sync("x", mapping.x);
      }
      archive.sync("mapping_count", sprites_.mapping_count);
      archive.sync("mask_check", sprites_.mask_check);
      archive.sync("mask_active", sprites_.mask_active);
      archive.sync("pattern_index", sprites_.pattern_index);
      archive.sync("pattern_slice", sprites_.pattern_slice);
      archive.sync_array("visible", std::span(sprites_.visible));
      archive.sync("link", sprites_.link);
      archive.sync("visible_count", sprites_.visible_count);
      archive.sync("stop", sprites_.stop);
    });
  }

  static void sync_slot(emu::StateArchive& archive, Slot& slot) {
    archive.sync("target", slot.target);
    archive.sync("address", slot.address);
    archive.sync("data", slot.data);
    archive.sync("upper", slot.upper);
    archive.sync("lower", slot.lower);
    archive.sync("latency", slot.latency);
  }

  void sync_access(emu::StateArchive& archive) {
    archive.section("access", 1, [&] {
      for (Slot& slot : fifo_) {
        sync_slot(archive, slot);
      }
      sync_slot(archive, prefetch_);
      archive.sync("dma_active", dma_.active);
      archive.sync("dma_mode", dma_.mode);
      archive.sync("dma_source", dma_.source);
      archive.sync("dma_length", dma_.length);
      archive.sync("dma_data", dma_.data);
      archive.sync("dma_wait", dma_.wait);
      archive.sync("dma_loaded", dma_.loaded);
      archive.sync("dma_preload", dma_.preload);
      archive.sync("second", command_.second);
      archive.sync("target", command_.target);
      archive.sync("ready", command_.ready);
      archive.sync("pending", command_.pending);
      archive.sync("address", command_.address);
    });
  }

  void sync_beam(emu::StateArchive& archive) {
    archive.section("beam", 1, [&] {
      archive.sync("external", irq_.external);
      archive.sync("line", irq_.line);
      archive.sync("blank", irq_.blank);
      archive.sync("blank_changed", irq_.blank_changed);
      archive.sync("counter", irq_.counter);
      archive.sync("delay", irq_.delay);
      archive.sync("level", irq_.level);
      archive.sync("slot", beam_.slot);
      archive.sync("under_way", beam_.under_way);
      archive.sync("refresh", beam_.refresh);
      archive.sync("drawn", beam_.drawn);
      archive.sync("top", beam_.top);
      archive.sync("h", beam_.h);
      archive.sync("v", beam_.v);
      archive.sync("top_line", beam_.top_line);
      archive.sync("bottom_line", beam_.bottom_line);
      archive.sync("fast_place", beam_.fast_place);
      archive.sync("row", beam_.row);
      archive.sync("field", beam_.field);
      archive.sync("h_blank", beam_.h_blank);
      archive.sync("v_blank", beam_.v_blank);
      archive.sync("refreshing", beam_.refreshing);
      archive.sync("ram_busy", beam_.ram_busy);
      archive.sync("dot_active", beam_.dot_active);
      archive.sync("dot_colour", beam_.dot_colour);
      archive.sync("frame_done", beam_.frame_done);
      archive.sync("wide", beam_.wide);
      archive.sync("fast_clock", beam_.fast_clock);
      archive.sync("display_on", beam_.display_on);
      archive.sync("woven", beam_.woven);
      archive.sync("tall", beam_.tall);
      archive.sync("shown_woven", beam_.shown_woven);
      archive.sync("shown_tall", beam_.shown_tall);
    });
  }

  Link& link_;
  const bool pal_;
  std::array<std::uint16_t, kVramWords> vram_{};
  std::array<std::uint16_t, kScrollWords> vsram_{};
  std::array<std::uint16_t, 64> cram_{};
  Registers r_;
  Plane plane_a_;
  Plane plane_b_;
  Sprites sprites_;
  std::array<Slot, 4> fifo_{};
  Slot prefetch_;
  Dma dma_;
  Command command_;
  Interrupts irq_;
  Beam beam_;
  std::uint32_t backdrop_mask_ = 0xFFFFFFFF;
  std::vector<std::uint32_t> picture_;
  std::array<std::uint8_t, static_cast<std::size_t>(kPalRows) * 2> wide_rows_{};
};

} // namespace vitrine::devices
