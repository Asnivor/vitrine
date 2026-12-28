// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 vram/maketext.c, io/crtc.c, io/cgrom.c, io/gdc.c and mem/memtram.c
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/video.h"

#include <algorithm>

namespace vitrine::cores::pc98 {
namespace {

// Text attributes; the colour is above them, in the order blue, red, green.
enum Attribute { kVisible = 0x01, kBlink = 0x02, kReverse = 0x04, kUnderline = 0x08, kLineOrBlocks = 0x10 };
constexpr int kColourShift = 5;

// Mode register 1, port 68.
enum Mode1 {
  kBlockGraphics = 0x01, // attribute bit 4 makes a block graphic, not a vertical line
  kMonochrome = 0x02,
  kFortyColumns = 0x04,
  kTallCharacters = 0x08,
  kHideOddLines = 0x10,
  kCodesOnly = 0x20,
  kSwitchesWritable = 0x40,
  kDisplay = 0x80,
};
// Mode register 2, port 6A: the first four are its flip-flops.
constexpr int kSixteenColours = 0x01;
constexpr int kExtended = 0x04;
constexpr int kUnprotected = 0x08;
constexpr int kFastClock = 0x30; // both of 82's and 84's

constexpr std::uint32_t kAttributes = 0x2000;
constexpr std::uint32_t kSwitches = 0x3FE0;
constexpr std::uint32_t kWindow = 0x4000;
constexpr std::uint32_t kWindowEnd = 0x5000;

constexpr std::int64_t kDotClock15 = 14'318'180;
constexpr std::int64_t kDotClock24 = 21'052'600;
constexpr std::int64_t kDotClock31 = 25'175'000;

constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::uint32_t rgb(int red, int green, int blue) {
  return 0xFF000000U | static_cast<std::uint32_t>(red << 16 | green << 8 | blue);
}

// The eight digital colours: blue, red and green from bit 0 up.
constexpr std::uint32_t digital_colour(int value) {
  return rgb((value & 2) != 0 ? 255 : 0, (value & 4) != 0 ? 255 : 0, (value & 1) != 0 ? 255 : 0);
}

// A byte's eight dots, each in its own byte, the leftmost first.
constexpr std::array<std::array<std::uint8_t, 8>, 256> kDots = [] {
  std::array<std::array<std::uint8_t, 8>, 256> table{};
  for (std::size_t value = 0; value < table.size(); ++value) {
    for (std::size_t dot = 0; dot < 8; ++dot) {
      table[value][dot] = static_cast<std::uint8_t>(value >> (7 - dot) & 1);
    }
  }
  return table;
}();

std::uint8_t reverse(std::uint8_t value) {
  int result = 0;
  for (int bit = 0; bit < 8; ++bit) {
    result = result << 1 | (value >> bit & 1);
  }
  return static_cast<std::uint8_t>(result);
}

} // namespace

// ---- the character generator ----

CharacterGenerator::CharacterGenerator(std::span<const std::uint8_t> characters, std::span<const std::uint8_t> kanji)
    : bytes_(kBytes) {
  // The character ROM has each 8x8 character with its block graphic behind it, then the 8x16 ones, with bit 0 leftmost.
  for (std::uint32_t code = 0; code < 256; ++code) {
    for (std::uint32_t line = 0; line < 16; ++line) {
      bytes_[kShort + code * 16 + line] = reverse(characters[code * 16 + line]);
      bytes_[kTall + code * 16 + line] = reverse(characters[0x1000 + code * 16 + line]);
      // A tall block graphic: the code's low four bits go down the left half and the high four down the right.
      const std::uint32_t row = line / 4;
      const int left = (code >> row & 1) != 0 ? 0xF0 : 0;
      const int right = (code >> (row + 4) & 1) != 0 ? 0x0F : 0;
      bytes_[kTallBlocks + code * 16 + line] = static_cast<std::uint8_t>(left | right);
    }
  }
  // The kanji ROMs' address lines, by the first byte of the JIS code: what MAME's init_pc9801vm_kanji found.
  for (std::uint32_t row = 0; row < 0x54; ++row) {
    for (std::uint32_t column = 0x20; column < 0x80; ++column) {
      std::uint32_t tile = 0;
      bool mirrored = false;
      const auto small = [&](std::uint32_t code) { return (code & 0x1F) | (code & 0x700) >> 3 | (code & 0xE0) << 3; };
      if (row < 0x08) {
        tile = small(row << 8 | column);
      } else if (row < 0x10) {
        tile = small((row - 0x08) << 8 | column) + 0x2000;
        mirrored = true;
      } else if (row < 0x50) {
        const std::uint32_t code = (row - 0x10) << 8 | column;
        tile = (code & 0x1F) | (code & 0x1F00) >> 3 | (code & 0x60) << 5 | (code & 0x2000) >> 1 | (code & 0x80) << 6;
      } else {
        tile = small((row - 0x50) << 8 | column) + 0x1000;
      }
      const std::uint32_t glyph = (column << 8 | row) << 4;
      for (std::uint32_t line = 0; line < 32; ++line) {
        const std::uint8_t dots = kanji[tile * 32 + line];
        bytes_[glyph + line / 2 + ((line & 1) != 0 ? kRight : 0)] = mirrored ? reverse(dots) : dots;
      }
    }
  }
}

template <typename Use>
void CharacterGenerator::for_each_user_half(Use&& use) {
  for (std::uint32_t column = 0; column < 0x80; ++column) {
    for (const std::uint32_t row : {0x56U, 0x57U}) {
      const std::uint32_t glyph = (column << 8 | row) << 4;
      use(std::span(bytes_).subspan(glyph, 16));
      use(std::span(bytes_).subspan(glyph + kRight, 16));
    }
  }
}

void CharacterGenerator::reset() {
  for_each_user_half([](std::span<std::uint8_t> half) { std::ranges::fill(half, std::uint8_t{0}); });
  std::ranges::fill(hidden_, std::uint8_t{0});
  kept_shown_ = false;
}

void CharacterGenerator::show_kept(bool shown) {
  if (shown == kept_shown_) {
    return;
  }
  kept_shown_ = shown;
  auto hidden = hidden_.begin();
  for_each_user_half(
      [&](std::span<std::uint8_t> half) { hidden = std::swap_ranges(half.begin(), half.end(), hidden); });
}

void CharacterGenerator::sync_state(emu::StateArchive& archive) {
  archive.section("characters", 2, [&] {
    for_each_user_half([&](std::span<std::uint8_t> half) { archive.sync_array("half", half); });
    archive.sync_array("hidden", std::span(hidden_));
    archive.sync("kept_shown", kept_shown_);
  });
}

// ---- the picture ----

Video::Video(const Options& options, CharacterGenerator& characters)
    : options_(options), characters_(characters), graphics_(options.egc),
      pixels_(static_cast<std::size_t>(kWidth) * kMaxHeight, kBlack) {}

void Video::reset(std::int64_t time) {
  graphics_.reset();
  text_gdc_.reset();
  graphics_gdc_.reset();
  mode1_ = 0;
  mode2_ = 0;
  scroll_registers_ = {0, 15, 16, 0, 0, 0};
  displayed_bank_ = 0;
  digital_palette_ = {0x04, 0x15, 0x26, 0x37};
  for (std::size_t colour = 0; colour < analogue_palette_.size(); ++colour) {
    const int level = colour == 8 ? 7 : colour > 8 ? 10 : 15;
    const auto on = [&](std::size_t bit) {
      return static_cast<std::uint8_t>(colour == 8 || (colour & bit) != 0 ? level : 0);
    };
    analogue_palette_[colour] = {on(4), on(2), on(1)};
  }
  palette_index_ = 0;
  pegc_.reset();
  mode_flags_.fill(0);
  asked_mode_ = 0;
  palette_256_.fill({});
  vsync_armed_ = false;
  vsync_interrupt_ = false;
  scan_15khz_ = options_.scan == Scan::k15kHz;
  scan_31khz_ = false;
  next_scan_31khz_ = false;
  active_lines_ = std::min(active_lines_, scan_15khz_ ? kMaxHeight / 2 : kMaxHeight); // until a program sets them
  window_code_ = 0;
  window_line_ = 0;
  set_graphics_clock(options_.gdc_5mhz, time);
  update_palette();
  if (next_event_ == 0) {
    line_time_ = time;
    next_event_ = time;
  }
}

std::int64_t Video::dot_clock() const { return scan_15khz_ ? kDotClock15 : scan_31khz_ ? kDotClock31 : kDotClock24; }

std::int64_t Video::line_rate() const { return dot_clock() * 100 / line_dots_; }

std::int64_t Video::dots_at(std::int64_t time) const {
  return line_dots_total_ + (time - line_time_) * dot_clock() / kTicksPerSecond;
}

// The two sync bits of either GDC's status.
int Video::sync_status(std::int64_t time) const {
  using Gdc = devices::Upd7220<TextMemory>;
  const std::int64_t dot = dots_at(time) - line_dots_total_;
  return (vertical_sync_ ? Gdc::kVerticalSync : 0) | (dot >= kWidth ? Gdc::kHorizontalBlank : 0);
}

bool Video::take_vsync_interrupt() {
  const bool taken = vsync_interrupt_;
  vsync_interrupt_ = false;
  return taken;
}

void Video::run_to(std::int64_t time) {
  while (next_event_ <= time) {
    start_line();
  }
}

// A line begins with its picture. The last line of one is followed by the front porch, the sync and the back porch.
void Video::start_line() {
  line_dots_total_ += line_time_ == next_event_ ? 0 : line_dots_;
  line_time_ = next_event_;
  if (++line_ >= lines_) {
    line_ = 0;
    start_field();
  }
  const bool blank = line_ >= active_lines_;
  text_gdc_.begin_line(text_clock(line_time_), blank);
  graphics_gdc_.begin_line(graphics_clock(line_time_), blank);
  if (!blank) {
    draw_line(line_);
  }
  if (line_ == active_lines_) {
    ++fields_;
  }
  if (line_ == sync_line_) {
    vertical_sync_ = true;
    if (vsync_armed_) {
      vsync_armed_ = false;
      vsync_interrupt_ = true;
    }
  } else if (line_ == sync_end_) {
    vertical_sync_ = false;
  }
  const std::int64_t length = line_dots_ * kTicksPerSecond + line_remainder_;
  next_event_ = line_time_ + length / dot_clock();
  line_remainder_ = length % dot_clock();
}

void Video::start_field() {
  measure();
  const auto cursor = text_gdc_.cursor();
  if (++blink_fields_ > cursor.blink_rate) {
    blink_fields_ = 0;
    ++blink_count_;
  }
  cursor_on_ = cursor.displayed && (!cursor.blinks || (blink_count_ & 1) != 0);
  // Characters blink at half the cursor's rate, and are on for three quarters of it.
  blink_on_ = (blink_count_ & 3) != 0;
  text_gdc_.begin_field();
  graphics_gdc_.begin_field();
  begin_text_field();
}

// The text GDC makes the syncs, and the graphics GDC follows it; each starts its picture after its own back porch.
void Video::measure() {
  scan_31khz_ = next_scan_31khz_ && !scan_15khz_;
  const auto& text = text_gdc_.timing();
  const auto& graphics = graphics_gdc_.timing();
  line_dots_ = std::clamp(text.words_per_line() * 8, 700, 1000);
  text_start_ = std::max(0, text.vertical_back - graphics.vertical_back);
  graphics_start_ = std::max(0, graphics.vertical_back - text.vertical_back);
  active_lines_ = std::min(std::max(text_start_ + text.active_lines, graphics_start_ + graphics.active_lines),
                           scan_15khz_ ? kMaxHeight / 2 : kMaxHeight);
  sync_line_ = std::max(text_start_ + text.active_lines + text.vertical_front, active_lines_);
  sync_end_ = sync_line_ + std::max(1, text.vertical_sync);
  lines_ = std::max(sync_end_ + 1, text.lines_per_field());
  const int height = std::clamp(scan_15khz_ ? active_lines_ * 2 : active_lines_, 400, kMaxHeight);
  if (height != height_) {
    height_ = height;
    std::ranges::fill(pixels_, kBlack);
  }
}

// ---- the text ----

void Video::begin_text_field() {
  const auto& [first, last, visible, scroll, above, scrolled] = scroll_registers_;
  text_scan_ = {};
  text_scan_.scroll = scroll;
  if (first >= 16) {
    text_scan_.first = first - 32;
    text_scan_.last = last + 1;
  } else {
    text_scan_.first = first;
    text_scan_.last = last + 1 - first;
    if (text_scan_.last <= 0) {
      text_scan_.last += 32;
    }
  }
  text_scan_.raster = text_scan_.first;
  text_scan_.scrolled_rows = -1;
  if (above == 0) {
    text_scan_.skip = scroll;
    text_scan_.scrolled_rows = scrolled + 1;
  } else {
    text_scan_.rows_above = 32 - above;
  }
  const auto partition = text_gdc_.partition(0);
  text_scan_.row_address = partition.address & 0xFFF;
  text_scan_.partition_lines = partition.lines;
}

void Video::scan_text_line() {
  TextScan& scan = text_scan_;
  bool shown = false;
  while (!shown) {
    bool next_row = scan.partition_ended;
    scan.partition_ended = false;
    if (scan.hold != 0) {
      --scan.hold;
    } else if (scan.lines_left-- == 0) {
      scan.lines_left = text_gdc_.lines_per_row() - 1;
      next_row = true;
    }
    if (next_row) {
      fetch_row();
      scan.row_address = (scan.row_address + static_cast<std::uint32_t>(text_gdc_.pitch() & 0xFE)) & 0xFFF;
    }
    if (scan.scrolled_rows == 0 && scan.raster >= scan.first + scan.scroll) {
      // The row after the scrolled ones shows only the lines that they made room for.
      scan.raster = scan.first;
      --scan.scrolled_rows;
      scan.hold = scan.scroll;
    }
    shown = scan.skip == 0;
    if (shown) {
      draw_text_line();
      if (--scan.partition_lines <= 0) {
        scan.partition = (scan.partition + 1) % text_gdc_.partitions();
        const auto partition = text_gdc_.partition(scan.partition);
        scan.row_address = partition.address & 0xFFF;
        scan.partition_lines = partition.lines;
        scan.partition_ended = true;
      }
    } else {
      --scan.skip;
    }
    ++scan.raster;
    if (scan.scrolled_rows != 0 && scan.raster >= scan.last) {
      scan.raster = scan.first;
      --scan.scrolled_rows;
      if (++scan.rows == scan.rows_above) {
        scan.skip = scan.scroll;
        scan.scrolled_rows = scroll_registers_[5] + 1;
      }
    }
  }
}

void Video::fetch_row() {
  const bool wide = (mode1_ & kFortyColumns) != 0;
  const bool tall = (mode1_ & kTallCharacters) != 0;
  const bool blocks = (mode1_ & kBlockGraphics) != 0;
  const bool codes_only = (mode1_ & kCodesOnly) != 0;
  const bool doubled = !tall && !scan_15khz_;
  const std::uint32_t cursor = text_gdc_.cursor().address & 0xFFF;
  std::uint32_t address = text_scan_.row_address;
  bool second_half = false;
  bool second_user_half = false;
  std::uint32_t glyph = 0;
  cursor_cell_ = -1;
  const std::size_t cells = wide ? 40 : 80;
  for (std::size_t x = 0; x < cells; ++x) {
    Cell& cell = cells_[x];
    cell = {};
    cell.attribute = text_[kAttributes + address * 2];
    if (address == cursor && cursor_on_) {
      cursor_cell_ = static_cast<int>(x);
    }
    const std::uint32_t code = text_[address * 2];
    const std::uint32_t column = codes_only ? 0 : text_[address * 2 + 1];
    const bool block = blocks && (cell.attribute & kLineOrBlocks) != 0;
    if (second_half) {
      second_half = false;
      glyph += CharacterGenerator::kRight;
      cells_[x - 1].joined = true;
      cell.halved = cells_[x - 1].halved;
    } else if (column == 0) {
      second_user_half = false;
      cell.halved = doubled;
      glyph = (tall ? CharacterGenerator::kTall : CharacterGenerator::kShort) + (code << 4);
      if (block) {
        glyph += tall ? CharacterGenerator::kTallBlocks - CharacterGenerator::kTall : 8;
      }
    } else {
      const std::uint32_t row = code & 0x7F;
      const std::uint32_t kanji = (column & 0x7F) << 12 | row << 4;
      if (CharacterGenerator::is_user_character(static_cast<int>(row))) {
        // Its halves are whichever of a pair of the same code it is.
        if (second_user_half && kanji == (glyph & ~15U)) {
          cells_[x - 1].joined = true;
        }
        glyph = kanji + (second_user_half ? CharacterGenerator::kRight : 0);
        second_user_half = !second_user_half;
      } else {
        glyph = kanji;
        second_user_half = false;
        // Rows 29 to 2B are half width.
        second_half = row < 0x09 || row >= 0x0C;
      }
      if (block) {
        cell.halved = true;
        glyph += 8;
      } else {
        cell.halved = doubled;
      }
    }
    cell.glyph = glyph;
    cell.hidden = (cell.attribute & kVisible) == 0 || ((cell.attribute & kBlink) != 0 && !blink_on_);
    address = (address + (wide ? 2 : 1)) & 0xFFF;
  }
}

void Video::draw_text_line() {
  const bool wide = (mode1_ & kFortyColumns) != 0;
  const bool lines = (mode1_ & kBlockGraphics) == 0;
  const int cells = wide ? 40 : 80;
  const int width = wide ? 16 : 8;
  const int raster = text_scan_.raster;
  const auto cursor = text_gdc_.cursor();
  const bool in_glyph = raster >= 0 && raster < std::min<int>(scroll_registers_[2], 16);
  const bool in_cursor = raster >= cursor.top && raster <= cursor.bottom;
  const bool last_line = raster + 1 == text_scan_.last;
  text_line_.fill(0);
  for (int x = 0; x < cells; ++x) {
    const Cell& cell = cells_[static_cast<std::size_t>(x)];
    int dots = 0;
    if (in_glyph && !cell.hidden) {
      dots = characters_.at(cell.glyph + static_cast<std::uint32_t>(cell.halved ? raster >> 1 : raster));
    }
    const bool under_cursor =
        in_cursor && cursor_cell_ >= 0 &&
        (x == cursor_cell_ || (x == cursor_cell_ + 1 && cells_[static_cast<std::size_t>(cursor_cell_)].joined));
    if (((cell.attribute & kReverse) != 0) != under_cursor) {
      dots ^= 0xFF;
    }
    const auto colour = static_cast<std::uint8_t>(8 | cell.attribute >> kColourShift);
    const int left = x * width;
    if (dots != 0) {
      const auto& on = kDots[static_cast<std::size_t>(dots)];
      for (int dot = 0; dot < width; ++dot) {
        if (on[static_cast<std::size_t>(wide ? dot >> 1 : dot)] != 0) {
          text_line_[static_cast<std::size_t>(left + dot)] = colour;
        }
      }
    }
    // Both lines are drawn half a character on.
    const int middle = left + width / 2;
    if (last_line && (cell.attribute & kUnderline) != 0) {
      for (int dot = middle; dot < std::min(middle + width, kWidth); ++dot) {
        text_line_[static_cast<std::size_t>(dot)] = colour;
      }
    }
    if (lines && (cell.attribute & kLineOrBlocks) != 0) {
      text_line_[static_cast<std::size_t>(middle)] = colour;
    }
  }
}

void Video::draw_line(int y) {
  const int row = scan_15khz_ ? y * 2 : y;
  std::uint32_t* out = &pixels_[static_cast<std::size_t>(row) * kWidth];
  const bool display = (mode1_ & kDisplay) != 0;
  text_line_.fill(0);
  if (y >= text_start_ && y < text_start_ + text_gdc_.timing().active_lines) {
    scan_text_line();
    if (!display || !text_gdc_.display_enabled()) {
      text_line_.fill(0);
    }
  }
  bool graphics = false;
  std::uint32_t address = 0;
  std::uint32_t first_dot = 0;
  if (y >= graphics_start_ && y < graphics_start_ + graphics_gdc_.timing().active_lines) {
    const auto line = graphics_gdc_.next_line();
    address = line.address & 0x3FFF;
    // At 5 MHz the GDC gives an address for every eight dots, unless its image bit makes each one do for two.
    first_dot = graphics_5mhz_ && !line.image ? line.address * 8 : line.address * 16;
    const bool hidden = (mode1_ & kHideOddLines) != 0 && (y & 1) != 0 && !scan_15khz_ && !fill_gaps_;
    graphics = display && graphics_gdc_.display_enabled() && !hidden;
  }
  if (graphics && colours_256()) {
    draw_256_colours(first_dot, out);
  } else if (graphics) {
    const bool sixteen = sixteen_colours();
    const bool monochrome = (mode1_ & kMonochrome) != 0;
    const int columns = (mode1_ & kFortyColumns) != 0 ? 16 : 8;
    const std::uint8_t* blue = graphics_.plane_data(displayed_bank_, 0);
    const std::uint8_t* red = graphics_.plane_data(displayed_bank_, 1);
    const std::uint8_t* green = graphics_.plane_data(displayed_bank_, 2);
    const std::uint8_t* intensity = graphics_.plane_data(displayed_bank_, 3);
    std::uint32_t at = address * 2;
    for (std::size_t x = 0; x < static_cast<std::size_t>(kWidth); x += 8) {
      const auto& b = kDots[blue[at]];
      const auto& r = kDots[red[at]];
      const auto& g = kDots[green[at]];
      const auto& i = kDots[sixteen ? intensity[at] : 0];
      for (std::size_t dot = 0; dot < 8; ++dot) {
        const auto colour = static_cast<std::size_t>(b[dot] | r[dot] << 1 | g[dot] << 2 | i[dot] << 3);
        const int text = text_line_[x + dot];
        if (text != 0) {
          out[x + dot] = digital_colour(text & 7);
        } else if (monochrome) {
          // Graphics take the colour of the text's cell, where the palette's green is on.
          const Cell& cell = cells_[(x + dot) / static_cast<std::size_t>(columns)];
          out[x + dot] = (colours_[colour] & 0xFF00) != 0 ? digital_colour(cell.attribute >> kColourShift) : kBlack;
        } else {
          out[x + dot] = colours_[colour];
        }
      }
      at = (at + 1) & (GraphicsMemory::kPlaneBytes - 1);
    }
  } else {
    // Without graphics there is still the backdrop, which is colour 0.
    const bool backdrop = display && (y >= graphics_start_) && graphics_gdc_.display_enabled() && sixteen_colours() &&
                          (mode1_ & kHideOddLines) == 0;
    for (std::size_t x = 0; x < static_cast<std::size_t>(kWidth); ++x) {
      const int text = text_line_[x];
      out[x] = text != 0 ? digital_colour(text & 7) : backdrop ? colours_[0] : kBlack;
    }
  }
  if (scan_15khz_) {
    std::copy_n(out, kWidth, out + kWidth);
  }
}

// A line of the PEGC's memory, a byte to a dot.
void Video::draw_256_colours(std::uint32_t first_dot, std::uint32_t* out) const {
  constexpr std::uint32_t kPage = Pegc::kBytes / 2;
  const std::uint32_t page = flag(kPagesJoined) || displayed_bank_ == 0 ? 0 : kPage;
  const std::uint8_t* memory = pegc_.data();
  const std::uint32_t start = page + first_dot;
  for (std::uint32_t x = 0; x < static_cast<std::uint32_t>(kWidth); ++x) {
    const int text = text_line_[x];
    out[x] = text != 0 ? digital_colour(text & 7) : colours_256_[memory[(start + x) & (Pegc::kBytes - 1)]];
  }
}

// ---- memory ----

std::uint8_t Video::read_text(std::uint32_t offset) const {
  if (offset < kAttributes) {
    return text_[offset];
  }
  if (offset < kWindow) {
    // The attributes are on the low half of the bus.
    return (offset & 1) != 0 ? 0xFF : text_[offset];
  }
  if (offset < kWindowEnd) {
    const int glyph = window_glyph((offset & 1) != 0);
    return glyph < 0 ? 0 : characters_.at(static_cast<std::uint32_t>(glyph) + (offset >> 1 & 15));
  }
  return 0xFF;
}

void Video::write_text(std::uint32_t offset, std::uint8_t value) {
  if (offset < kAttributes) {
    text_[offset] = value;
  } else if (offset < kWindow) {
    // The memory switches are every other attribute of the last sixteen, and need unlocking.
    const bool locked = offset >= kSwitches && (offset & 2) != 0 && (mode1_ & kSwitchesWritable) == 0;
    if ((offset & 1) == 0 && !locked) {
      text_[offset] = value;
    }
  } else if (offset < kWindowEnd && (offset & 1) != 0 && CharacterGenerator::is_user_character(window_code_ & 0x7F)) {
    const int glyph = window_glyph(true);
    if (glyph >= 0) {
      characters_.write(static_cast<std::uint32_t>(glyph) + (offset >> 1 & 15), value);
    }
  }
}

int Video::window_glyph(bool odd) const {
  const int row = window_code_ & 0x7F;
  if ((window_code_ & 0xFF00) == 0) {
    const std::uint32_t set = (mode1_ & kTallCharacters) != 0 ? CharacterGenerator::kTall : CharacterGenerator::kShort;
    return odd ? static_cast<int>(set + ((window_code_ & 0xFFU) << 4)) : -1;
  }
  const int glyph = (window_code_ & 0x7F7F) << 4;
  const int chosen = (window_line_ & 0x20) != 0 ? 0 : static_cast<int>(CharacterGenerator::kRight);
  if (CharacterGenerator::is_user_character(row) || (row >= 0x0C && row < 0x10) || (row >= 0x58 && row < 0x60)) {
    return odd ? glyph + chosen : -1;
  }
  if (row >= 0x09 && row < 0x0C) {
    return odd && chosen == 0 ? glyph : -1;
  }
  return odd ? glyph + static_cast<int>(CharacterGenerator::kRight) : glyph;
}

// Port A9: the byte of the glyph that ports A1, A3 and A5 have chosen.
std::uint8_t Video::read_pattern() const {
  const int row = window_code_ & 0xFF;
  const bool right = (window_line_ & 0x20) == 0;
  const auto line = static_cast<std::uint32_t>(window_line_ & 15);
  if ((window_code_ & 0xFF00) != 0) {
    if (row >= 0x09 && row < 0x0C && right) {
      return 0;
    }
    const auto glyph = static_cast<std::uint32_t>(window_code_ & 0x7F7F) << 4;
    return characters_.at(glyph + (right ? CharacterGenerator::kRight : 0) + line);
  }
  return (window_line_ & 0x10) != 0
             ? 0
             : characters_.at(CharacterGenerator::kTall + (static_cast<std::uint32_t>(row) << 4) + line);
}

std::uint16_t Video::TextMemory::gdc_read(std::uint32_t address) const {
  const std::uint32_t offset = (address & 0x1FFF) * 2;
  return static_cast<std::uint16_t>(video.text_[offset] | video.text_[offset + 1] << 8);
}

void Video::TextMemory::gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  using Gdc = devices::Upd7220<TextMemory>;
  int word = gdc_read(address);
  switch (operation) {
  case Gdc::kReplace:
    word = (word & ~mask) | data;
    break;
  case Gdc::kComplement:
    word ^= data;
    break;
  case Gdc::kReset:
    word &= ~data;
    break;
  default:
    word |= data;
    break;
  }
  const std::uint32_t offset = (address & 0x1FFF) * 2;
  video.text_[offset] = static_cast<std::uint8_t>(word);
  video.text_[offset + 1] = static_cast<std::uint8_t>(word >> 8);
}

// ---- ports ----

std::uint8_t Video::read_port(int port, std::int64_t time) {
  switch (port) {
  case 0x60:
    text_gdc_.run_to(text_clock(time));
    return static_cast<std::uint8_t>(text_gdc_.status() | sync_status(time));
  case 0x62:
    text_gdc_.run_to(text_clock(time));
    return text_gdc_.read_data();
  case 0x68:
    return mode1_;
  case 0x6A:
    return static_cast<std::uint8_t>(mode2_ & 15);
  case 0xA0:
    graphics_gdc_.run_to(graphics_clock(time));
    return static_cast<std::uint8_t>(graphics_gdc_.status() | sync_status(time));
  case 0xA2:
    graphics_gdc_.run_to(graphics_clock(time));
    return graphics_gdc_.read_data();
  case 0xA4:
    return static_cast<std::uint8_t>(0xFE | displayed_bank_);
  case 0xA6:
    return static_cast<std::uint8_t>(0xFE | graphics_.access_bank());
  case 0xA9:
    return read_pattern();
  case 0xA8:
    return options_.pegc ? static_cast<std::uint8_t>(palette_index_) : std::uint8_t{0xFF};
  case 0xAA:
  case 0xAC:
  case 0xAE: {
    const auto part = static_cast<std::size_t>((port - 0xAA) / 2);
    const auto index = static_cast<std::size_t>(palette_index_);
    if (!options_.pegc || (!colours_256() && !sixteen_colours())) {
      return 0xFF;
    }
    return colours_256() ? palette_256_[index][part] : analogue_palette_[index & 15][part];
  }
  default:
    return 0xFF;
  }
}

void Video::write_port(int port, std::uint8_t value, std::int64_t time) {
  switch (port) {
  case 0x60:
  case 0x62:
    text_gdc_.run_to(text_clock(time));
    if (port == 0x60) {
      text_gdc_.write_parameter(value);
    } else {
      text_gdc_.write_command(value);
    }
    text_gdc_.run_to(text_clock(time));
    break;
  case 0xA0:
  case 0xA2:
    graphics_gdc_.run_to(graphics_clock(time));
    if (port == 0xA0) {
      graphics_gdc_.write_parameter(value);
    } else {
      graphics_gdc_.write_command(value);
    }
    graphics_gdc_.run_to(graphics_clock(time));
    break;
  case 0x64:
    vsync_armed_ = true;
    break;
  case 0x68:
    if ((value & 0xF0) == 0) {
      const int bit = 1 << (value >> 1);
      mode1_ = static_cast<std::uint8_t>((value & 1) != 0 ? mode1_ | bit : mode1_ & ~bit);
    }
    break;
  case 0x6A:
    write_mode2(value, time);
    break;
  case 0x70:
  case 0x72:
  case 0x74:
  case 0x76:
  case 0x78:
  case 0x7A:
    scroll_registers_[static_cast<std::size_t>((port - 0x70) / 2)] = value & 0x1F;
    break;
  case 0x7C:
    catch_up_drawing(time);
    graphics_.write_grcg_mode(value);
    break;
  case 0x7E:
    catch_up_drawing(time);
    graphics_.write_tile(value);
    break;
  case 0xA4:
    displayed_bank_ = value & 1;
    break;
  case 0xA6:
    catch_up_drawing(time);
    graphics_.select_access_bank(value & 1);
    break;
  case 0xA8:
  case 0xAA:
  case 0xAC:
  case 0xAE:
    write_palette(port, value);
    break;
  case 0xA1:
    window_code_ = static_cast<std::uint16_t>(value << 8 | (window_code_ & 0xFF));
    break;
  case 0xA3:
    window_code_ = static_cast<std::uint16_t>((window_code_ & 0xFF00) | value);
    break;
  case 0xA5:
    window_line_ = value & 0x3F;
    break;
  case 0xA9:
    if (CharacterGenerator::is_user_character(window_code_ & 0x7F)) {
      const std::uint32_t half = (window_line_ & 0x20) != 0 ? 0 : CharacterGenerator::kRight;
      characters_.write((static_cast<std::uint32_t>(window_code_ & 0x7F7F) << 4) + half + (window_line_ & 15U), value);
    }
    break;
  default:
    break;
  }
}

std::uint8_t Video::asked_mode() const {
  // Bit 1 is always whether the graphics GDC has its fast clock.
  bool on = false;
  switch (asked_mode_) {
  case 0x01:
    on = (mode1_ & kMonochrome) != 0;
    break;
  case 0x02:
    on = (mode1_ & kHideOddLines) != 0;
    break;
  case 0x03:
    on = (mode1_ & kDisplay) != 0;
    break;
  case 0x04:
    on = sixteen_colours();
    break;
  case 0x07:
    on = (mode2_ & kExtended) != 0;
    break;
  case 0x08:
    on = (mode2_ & kUnprotected) != 0;
    break;
  case 0x09:
    on = flag(0x82);
    break;
  case 0x0A:
    on = flag(k256Colours);
    break;
  case 0x0B:
    on = flag(0x62);
    break;
  case 0x0D:
    on = flag(kPagesJoined);
    break;
  default:
    break;
  }
  return static_cast<std::uint8_t>((flag(0x84) ? 2 : 0) | (on ? 1 : 0));
}

void Video::write_mode2(std::uint8_t value, std::int64_t time) {
  if (options_.pegc && (value == k256Colours || value == k256Colours + 1) && (mode2_ & kUnprotected) == 0) {
    return;
  }
  mode_flags_[value / 2] = value & 1;
  if ((value & 0xF8) == 0) {
    const int bit = 1 << (value >> 1);
    // The EGC's flip-flop is protected.
    if (bit == kExtended && (mode2_ & kUnprotected) == 0) {
      return;
    }
    catch_up_drawing(time);
    mode2_ = static_cast<std::uint16_t>((value & 1) != 0 ? mode2_ | bit : mode2_ & ~bit);
    graphics_.enable_egc((mode2_ & kExtended) != 0);
    update_palette();
    return;
  }
  if (value >= 0x82 && value <= 0x85) {
    const int bit = value < 0x84 ? 0x10 : 0x20;
    mode2_ = static_cast<std::uint16_t>((value & 1) != 0 ? mode2_ | bit : mode2_ & ~bit);
    set_graphics_clock(options_.gdc_5mhz || (mode2_ & kFastClock) == kFastClock, time);
  }
}

void Video::set_graphics_clock(bool fast, std::int64_t time) {
  if (fast != graphics_5mhz_) {
    const std::int64_t now = graphics_clock(time);
    graphics_dots_base_ = dots_at(time);
    graphics_clock_base_ = now;
    graphics_5mhz_ = fast;
  }
}

void Video::write_palette(int port, std::uint8_t value) {
  if (colours_256()) {
    if (port == 0xA8) {
      palette_index_ = value;
      return;
    }
    const auto index = static_cast<std::size_t>(palette_index_);
    palette_256_[index][static_cast<std::size_t>((port - 0xAA) / 2)] = value;
    const auto& [green, red, blue] = palette_256_[index];
    colours_256_[index] = rgb(red, green, blue);
    return;
  }
  if (sixteen_colours()) {
    if (port == 0xA8) {
      palette_index_ = value & 15;
    } else {
      analogue_palette_[static_cast<std::size_t>(palette_index_ & 15)][static_cast<std::size_t>((port - 0xAA) / 2)] =
          value & 15;
    }
  } else {
    // A8 has colours 3 and 7, AA 1 and 5, AC 2 and 6, AE 0 and 4.
    static constexpr std::array<std::size_t, 4> kPairs{3, 1, 2, 0};
    digital_palette_[kPairs[static_cast<std::size_t>((port - 0xA8) / 2)]] = value;
  }
  update_palette();
}

void Video::update_palette() {
  for (std::size_t colour = 0; colour < colours_256_.size(); ++colour) {
    const auto& [green, red, blue] = palette_256_[colour];
    colours_256_[colour] = rgb(red, green, blue);
  }
  for (std::size_t colour = 0; colour < colours_.size(); ++colour) {
    if (sixteen_colours()) {
      const auto& [green, red, blue] = analogue_palette_[colour];
      colours_[colour] = rgb(red * 17, green * 17, blue * 17);
    } else {
      const int pair = digital_palette_[colour & 3];
      colours_[colour] = digital_colour((colour & 4) != 0 ? pair & 7 : pair >> 4 & 7);
    }
  }
}

// ---- state ----

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    graphics_.sync_state(archive);
    archive.sync_array("text", std::span(text_));
    text_gdc_.sync_state(archive);
    graphics_gdc_.sync_state(archive);
    archive.sync("mode1", mode1_);
    archive.sync("mode2", mode2_);
    archive.sync_array("scroll_registers", std::span(scroll_registers_));
    archive.sync("displayed_bank", displayed_bank_);
    archive.sync_array("digital_palette", std::span(digital_palette_));
    for (auto& colour : analogue_palette_) {
      archive.sync_array("colour", std::span(colour));
    }
    archive.sync("palette_index", palette_index_);
    if (options_.pegc) {
      pegc_.sync_state(archive);
      archive.sync_array("mode_flags", std::span(mode_flags_));
      archive.sync("asked_mode", asked_mode_);
      for (auto& colour : palette_256_) {
        archive.sync_array("colour_256", std::span(colour));
      }
    }
    archive.sync("vsync_armed", vsync_armed_);
    archive.sync("vsync_interrupt", vsync_interrupt_);
    archive.sync("scan_15khz", scan_15khz_);
    archive.sync("scan_31khz", scan_31khz_);
    archive.sync("next_scan_31khz", next_scan_31khz_);
    archive.sync("window_code", window_code_);
    archive.sync("window_line", window_line_);
    archive.sync("line_time", line_time_);
    archive.sync("line_remainder", line_remainder_);
    archive.sync("line_dots_total", line_dots_total_);
    archive.sync("next_event", next_event_);
    archive.sync("line", line_);
    archive.sync("line_dots", line_dots_);
    archive.sync("lines", lines_);
    archive.sync("active_lines", active_lines_);
    archive.sync("sync_line", sync_line_);
    archive.sync("sync_end", sync_end_);
    archive.sync("text_start", text_start_);
    archive.sync("graphics_start", graphics_start_);
    archive.sync("height", height_);
    archive.sync("fields", fields_);
    archive.sync("vertical_sync", vertical_sync_);
    archive.sync("graphics_5mhz", graphics_5mhz_);
    archive.sync("graphics_clock_base", graphics_clock_base_);
    archive.sync("graphics_dots_base", graphics_dots_base_);
    TextScan& scan = text_scan_;
    archive.sync("row_address", scan.row_address);
    archive.sync("partition", scan.partition);
    archive.sync("partition_lines", scan.partition_lines);
    archive.sync("partition_ended", scan.partition_ended);
    archive.sync("first", scan.first);
    archive.sync("last", scan.last);
    archive.sync("scroll", scan.scroll);
    archive.sync("raster", scan.raster);
    archive.sync("lines_left", scan.lines_left);
    archive.sync("hold", scan.hold);
    archive.sync("skip", scan.skip);
    archive.sync("scrolled_rows", scan.scrolled_rows);
    archive.sync("rows_above", scan.rows_above);
    archive.sync("rows", scan.rows);
    for (Cell& cell : cells_) {
      archive.sync("glyph", cell.glyph);
      archive.sync("attribute", cell.attribute);
      archive.sync("halved", cell.halved);
      archive.sync("hidden", cell.hidden);
      archive.sync("joined", cell.joined);
    }
    archive.sync("cursor_cell", cursor_cell_);
    archive.sync("blink_fields", blink_fields_);
    archive.sync("blink_count", blink_count_);
    archive.sync("cursor_on", cursor_on_);
    archive.sync("blink_on", blink_on_);
    if (archive.is_reading()) {
      update_palette();
    }
  });
}

} // namespace vitrine::cores::pc98
