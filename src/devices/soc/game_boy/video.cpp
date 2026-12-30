// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/display.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The picture, a pixel at a time as the chip makes it. A line of 456 periods: 80 in which the OAM is searched for ten
// objects (mode 2), 172 or more in which a fetcher fills a queue of pixels and the panel takes them (mode 3), and the
// rest (mode 0). Ten lines without a picture follow the 144th (mode 1).

#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/registers.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

using namespace gb;

namespace {

// x_ counts from -16, in a byte.
constexpr std::uint8_t kLineStart = 0xF0; // -16
constexpr std::uint8_t kShifted = 0xF8;   // -8
constexpr std::uint8_t kOff = 0xFF;       // for the mode that interrupts
constexpr std::uint8_t kPanelWidth = GameBoyChip::kWidth;
constexpr std::uint8_t kPicture = GameBoyChip::kHeight;
constexpr std::uint8_t kInterruptedLine = 9; // the state after a line that didn't end in time
constexpr std::uint8_t kLastWindow = 166;

constexpr std::uint8_t flipped(std::uint8_t row) {
  unsigned bits = row;
  bits = (bits & 0xF0) >> 4 | (bits & 0x0F) << 4;
  bits = (bits & 0xCC) >> 2 | (bits & 0x33) << 2;
  bits = (bits & 0xAA) >> 1 | (bits & 0x55) << 1;
  return static_cast<std::uint8_t>(bits);
}
constexpr std::uint8_t pixel_of(std::uint8_t low, std::uint8_t high, unsigned column) {
  const unsigned shift = 7 - column;
  return static_cast<std::uint8_t>((low >> shift & 1U) | (high >> shift & 1U) << 1);
}

} // namespace

// ---- the queues ----
GameBoyChip::Pixel GameBoyChip::Fifo::pop() {
  const Pixel pixel = pixels[first];
  first = (first + 1U) % kLength;
  --size;
  return pixel;
}
void GameBoyChip::Fifo::push_row(std::uint8_t low, std::uint8_t high, std::uint8_t palette, bool behind, bool flip) {
  if (flip) {
    low = flipped(low);
    high = flipped(high);
  }
  first = 0;
  size = kLength;
  for (unsigned column = 0; column < kLength; ++column) {
    pixels[column] = {pixel_of(low, high, column), palette, 0, behind};
  }
}
void GameBoyChip::Fifo::overlay_row(std::uint8_t low, std::uint8_t high, std::uint8_t palette, bool behind,
                                    std::uint8_t priority, bool flip) {
  if (flip) {
    low = flipped(low);
    high = flipped(high);
  }
  for (; size < kLength; ++size) {
    pixels[(first + size) % kLength] = {};
  }
  for (unsigned column = 0; column < kLength; ++column) {
    const std::uint8_t color = pixel_of(low, high, column);
    Pixel& target = pixels[(first + column) % kLength];
    if (color != 0 && (target.color == 0 || target.priority > priority)) {
      target = {color, palette, priority, behind};
    }
  }
}

// ---- interrupts and modes ----
bool GameBoyChip::lcdc(unsigned bit) const { return (io_[kLcdc] & bit) != 0; }

bool GameBoyChip::take_picture() { return std::exchange(picture_done_, false); }

void GameBoyChip::set_mode(unsigned mode) { io_[kStat] = low8((io_[kStat] & ~3U) | mode); }

void GameBoyChip::set_blocked(bool oam_read, bool vram_read, bool oam_write, bool vram_write) {
  oam_read_blocked_ = oam_read;
  vram_read_blocked_ = vram_read;
  oam_write_blocked_ = oam_write;
  vram_write_blocked_ = vram_write;
}

void GameBoyChip::update_stat() {
  if (!lcdc(kPanelOn)) {
    return;
  }
  if (dma_active() && (io_[kStat] & 3) == 2) {
    set_mode(0);
  }
  const bool before = stat_line_;
  if (compared_line_ != kNoLine || !is_color()) {
    if (compared_line_ == io_[kLyc]) {
      lyc_line_ = true;
      io_[kStat] |= 4;
    } else {
      if (compared_line_ != kNoLine) {
        lyc_line_ = false;
      }
      io_[kStat] = low8(io_[kStat] & ~4U);
    }
  }
  const std::uint8_t stat = io_[kStat];
  stat_line_ = (interrupt_mode_ < 3 && (stat & (8U << interrupt_mode_)) != 0) || ((stat & 0x40) != 0 && lyc_line_);
  if (stat_line_ && !before) {
    io_[kRequests] |= kStatRequest;
  }
}

void GameBoyChip::check_window_line() {
  if (!lcdc(kPanelOn)) {
    return;
  }
  const std::uint8_t compared = !is_color() || double_speed_ ? static_cast<std::uint8_t>(compared_line_ & 0xFF) : line_;
  if (lcdc(kWindowOn) && io_[kWy] == compared) {
    window_line_reached_ = true;
  }
}

void GameBoyChip::turn_panel_off() {
  line_cycles_ = 0;
  video_state_ = 0;
  video_ticks_ = 0;
  if (video_dma_by_line_ && (io_[kStat] & 3) != 0) {
    video_dma_on_ = true;
  }
  io_[kLy] = 0;
  set_mode(0);
  set_blocked(false, false, false, false);
  palettes_blocked_ = false;
  line_ = 0;
  compared_line_ = 0;
  oam_row_ = kNoRow;
  window_line_reached_ = false;
}

// The panel gets its picture. After it was turned on, the first one isn't shown.
void GameBoyChip::end_picture(bool complete) {
  since_picture_ = 0;
  picture_done_ = true;
  if (is_color() && complete && repeat_countdown_ > 0 && panel_just_on_) {
    return;
  }
  const bool held = !is_color() && stopped_ && lcdc(kPanelOn);
  if (!lcdc(kPanelOn) || held || panel_just_on_) {
    shown_.fill(kPanelOff);
  } else {
    shown_ = drawn_;
  }
}

void GameBoyChip::tell_partner_of_line() {
  if (partner_ != nullptr) {
    partner_->line(std::span(drawn_).subspan(line_ * std::size_t{kWidth}).first<kWidth>());
  }
}

// ---- objects ----
std::uint8_t GameBoyChip::video_oam_read(unsigned address) const {
  if (video_oam_blocked_) {
    return 0xFF;
  }
  if (dma_to_ <= 0xA0 && dma_to_ > 0) {
    if (video_dma_running_) {
      const unsigned at = (video_dma_from_ & 0xFEU) | (address & 1);
      return at < oam_.size() ? oam_[at] : low8((at & 0xF0) | at >> 4);
    }
    if (dma_to_ != 0xA0) {
      return oam_[(dma_to_ & ~1U) | (address & 1)];
    }
  }
  return oam_[address];
}

// The ten first on the line, sorted: the last is the one that comes next.
void GameBoyChip::find_object(unsigned index) {
  if (!dma_active() || halted_ || stopped_) {
    oam_bus_ = {video_oam_read(index * 4), video_oam_read(index * 4 + 1)};
  }
  if (object_count_ == object_x_.size() || video_oam_blocked_ ||
      (!is_color() && dma_active() && (halted_ || stopped_))) {
    return;
  }
  const int y = oam_bus_[0] - 16;
  if (y > line_ || y + (lcdc(kObjTall) ? 16 : 8) <= line_) {
    return;
  }
  std::size_t at = 0;
  while (at < object_count_ && object_x_[at] > oam_bus_[1]) {
    ++at;
  }
  for (std::size_t to = object_count_; to > at; --to) {
    object_index_[to] = object_index_[to - 1];
    object_x_[to] = object_x_[to - 1];
    object_y_[to] = object_y_[to - 1];
  }
  object_index_[at] = low8(index);
  object_x_[at] = oam_bus_[1];
  object_y_[at] = oam_bus_[0];
  ++object_count_;
}

std::uint8_t GameBoyChip::object_match() const {
  const std::uint8_t at = low8(x_ + 8U);
  return at > kLineStart ? std::uint8_t{0} : at;
}
bool GameBoyChip::object_waits() const {
  return object_count_ != 0 && (lcdc(kObjOn) || is_color()) && object_x_[object_count_ - 1U] == object_match();
}

// oam_bus_ holds the tile and its attributes by now.
std::uint16_t GameBoyChip::object_address() const {
  const bool tall = lcdc(kObjTall);
  const unsigned last = tall ? 15 : 7;
  unsigned row = (line_ - unsigned{object_y_[object_count_ - 1U]}) & last;
  if ((oam_bus_[1] & 0x40) != 0) {
    row ^= last;
  }
  const unsigned bank = color_mode_ && (oam_bus_[1] & 0x08) != 0 ? 0x2000 : 0;
  return low16((tall ? oam_bus_[0] & 0xFEU : oam_bus_[0]) * 16 + row * 2 + bank);
}

// ---- the video memory, as the picture reads it ----
void GameBoyChip::sync_dma() {
  if (!dma_active()) {
    return;
  }
  auto passed = static_cast<unsigned>(video_run_ - video_ticks_);
  if (passed != 0) {
    video_run_ = video_ticks_;
    if (!double_speed_) {
      passed /= 2;
    }
    const unsigned before = dma_cycles_;
    dma_cycles_ = low16(passed);
    run_dma();
    dma_cycles_ = low16(before - passed);
  }
}

std::uint8_t GameBoyChip::video_read(std::uint16_t address) {
  if (video_vram_blocked_) {
    return 0xFF;
  }
  if (video_dma_running_) {
    video_dma_conflict_ = address;
    return 0;
  }
  if (dma_to_ <= 0xA0 && dma_to_ > 0 && (dma_from_ & 0xE000) == 0x8000) { // a transfer from the same memory
    const unsigned behind = halted_ || stopped_ ? 0 : 1;
    const unsigned from = (dma_from_ - behind) & 0x1FFF;
    if (!is_color()) {
      address = low16(address | from);
    } else if (dma_conflict_) {
      address = low16((dma_conflict_address_ & 0x1FFFU) | (address & 0x2000U));
    } else if (dma_part_ != 0 && behind != 0) {
      address = low16((address & 0x2000U) | from);
    } else {
      address = low16(address & (0x2000 | from));
      dma_conflict_address_ = address;
      dma_conflict_ = behind != 0;
    }
    const std::size_t to = dma_to_ - behind;
    if (to < oam_.size()) {
      oam_[to] = vram_[(address & 0x1FFFU) | (vram_bank_ ? 0x2000U : 0U)];
    }
  }
  return vram_[address];
}

// ---- the background's fetcher ----
std::uint8_t GameBoyChip::fetch_line() const {
  return window_active_ ? window_line_ : low8(unsigned{line_} + io_[kScy]);
}

// A window that starts at the moment of a fetch spoils it, on the Color.
void GameBoyChip::update_window_fault() {
  if (!is_color()) {
    return;
  }
  if (!lcdc(kWindowOn) || !window_line_reached_) {
    window_fault_ = false;
  } else if (io_[kWx] == 0) {
    window_fault_ = low8(x_ + 16U) <= 8 || (x_ == 0xF9 && fine_scrolled_);
  } else {
    window_fault_ = low8(x_ + 7U + (window_starts_ ? 1U : 0U)) == io_[kWx];
  }
}

void GameBoyChip::fetch_tile_index() {
  update_window_fault();
  if (!lcdc(kWindowOn)) {
    window_active_ = false;
  }
  const unsigned map = lcdc(window_active_ ? kWindowMap : kBgMap) ? 0x1C00 : 0x1800;
  const std::uint8_t y = fetch_line();
  unsigned x = 0;
  if (window_active_) {
    x = window_x_;
  } else if (low8(x_ + 16U) < 8) {
    x = io_[kScx] >> 3U;
  } else {
    x = ((unsigned{io_[kScx]} + x_ + 8 - (is_color() && !object_fetching_ ? 1 : 0)) / 8) & 0x1F;
  }
  tile_line_ = y;
  tile_index_address_ = low16(map + x + y / 8U * 32);
}

void GameBoyChip::set_tile_address(unsigned plane) {
  update_window_fault();
  const std::uint8_t y = is_color() ? tile_line_ : fetch_line();
  tile_low_area_ = lcdc(kTileSelect);
  const unsigned base = tile_low_area_ || tile_ >= 0x80 ? 0 : 0x1000;
  const unsigned row = (y & 7U) ^ ((tile_attributes_ & 0x40) != 0 ? 7U : 0U);
  const unsigned bank = (tile_attributes_ & 0x08) != 0 ? 0x2000 : 0;
  tile_address_ = low16(base + tile_ * 16U + row * 2 + plane + bank);
}

// The area of the tiles changed in the middle of a read.
std::uint8_t GameBoyChip::selected_tile_data(bool& use) {
  if (tile_low_area_) {
    use = (tile_ & 0x80) == 0;
    return tile_;
  }
  use = true;
  return select_fault_data_;
}

void GameBoyChip::read_tile_data(unsigned plane) {
  if (window_fault_) {
    tile_data_[plane] = tile_data_[plane ^ 1U];
    return;
  }
  sync_dma();
  bool faulty = false;
  if (select_fault_) {
    tile_data_[plane] = selected_tile_data(faulty);
  }
  if (!faulty) {
    tile_data_[plane] = video_read(tile_address_);
    if (plane == 1) {
      select_fault_data_ = tile_data_[plane];
    }
  }
  if (tile_low_area_ && select_fault_) {
    select_fault_data_ = video_read(tile_address_);
  }
}

void GameBoyChip::fetch_background() {
  switch (fetch_state_) {
  case kTile1:
    fetch_tile_index();
    fetch_state_ = kTile2;
    return;
  case kTile2:
    if (!window_fault_) {
      sync_dma();
      tile_ = video_read(tile_index_address_);
      if (is_color()) {
        tile_attributes_ = video_read(low16(tile_index_address_ + 0x2000U));
      }
    }
    fetch_state_ = kLow1;
    return;
  case kLow1:
    set_tile_address(0);
    fetch_state_ = kLow2;
    return;
  case kLow2:
    read_tile_data(0);
    fetch_state_ = kHigh1;
    return;
  case kHigh1:
    set_tile_address(1);
    fetch_state_ = kHigh2;
    return;
  case kHigh2: {
    const bool faulty = window_fault_;
    read_tile_data(1);
    if (window_active_) {
      window_x_ = (window_x_ + 1U) & 0x1F;
    }
    fetch_state_ = kPush;
    if (faulty) {
      return;
    }
    break;
  }
  default:
    break;
  }

  if (background_.size > 0) {
    return;
  }
  if (window_line_reached_ && !lcdc(kWindowOn) && !is_color() && !no_window_pixel_) {
    // Where the window would start there is one pixel more, though it is off.
    const unsigned position = low8(x_ + 7U);
    if (io_[kWx] == (position > 167 ? 0 : position)) {
      background_.first = (background_.first - 1U) % Fifo::kLength;
      background_.pixels[background_.first] = {};
      background_.size = 1;
      return;
    }
  }
  background_.push_row(tile_data_[0], tile_data_[1], tile_attributes_ & 7U, (tile_attributes_ & 0x80) != 0,
                       (tile_attributes_ & 0x20) != 0);
  fetch_state_ = kTile1;
}

// ---- the window ----
bool GameBoyChip::try_window() {
  window_166_ = false;
  bool starts = false;
  const std::uint8_t wx = io_[kWx];
  if (window_just_checked_) {
    window_just_checked_ = false;
  } else if (!window_active_ && window_line_reached_ && lcdc(kWindowOn)) {
    if (wx == 0) {
      starts = x_ == 0xF9 || (x_ == kLineStart && (io_[kScx] & 7) != 0) || (x_ > kLineStart && x_ <= kShifted);
    } else if (wx < kLastWindow + (is_color() ? 1 : 0)) {
      if (wx == low8(x_ + 7U)) {
        starts = true;
      } else if (!is_color() && wx == low8(x_ + 6U) && !wx_just_changed_) {
        starts = true;
        if (model_ == Model::Dmg && panel_x_ > 0) { // the panel falls a pixel behind the chip
          --panel_x_;
        }
      }
    }
    if (starts) {
      ++window_line_;
      window_x_ = 0;
      background_.clear();
      window_166_ = wx == kLastWindow;
      window_active_ = true;
      fetch_state_ = kTile1;
      window_starts_ = true;
    } else if (!is_color() && wx == kLastWindow && wx == low8(x_ + 7U)) {
      ++window_line_;
    }
  }
  if (wx == low8(x_ + 7U) && (!is_color() || wx == 0) && window_active_ && !window_starts_ && fetch_state_ == kTile1 &&
      background_.size == 8) {
    extra_pixel_ = true;
  }
  return starts;
}

// ---- a pixel ----
void GameBoyChip::render_pixel() {
  if (object_count_ != 0 && (lcdc(kObjOn) || is_color()) && object_x_[object_count_ - 1U] == 0) {
    return; // an object at the left edge comes first
  }
  if (background_.size == 0) {
    return;
  }
  Pixel pixel;
  if (extra_pixel_) {
    extra_pixel_ = false;
  } else {
    pixel = background_.pop();
  }
  Pixel object;
  if (objects_.size != 0) {
    object = objects_.pop();
  }
  const bool has_object = object.color != 0 && lcdc(kObjOn);
  bool behind = pixel.behind || (has_object && object.behind);

  // The first pixels go, as many as the scrolling asks for.
  if (low8(x_ + 16U) < 8) {
    const unsigned fine = io_[kScx] & 7U;
    if (x_ == 0xEF) {
      x_ = kLineStart;
    } else if ((x_ & 7U) == fine || (window_starts_ && (x_ & 7) == 6 && fine == 7)) {
      x_ = kShifted;
    } else if (x_ == 0xF7) {
      x_ = kLineStart;
      return;
    } else {
      fine_scrolled_ = true;
    }
  }
  window_starts_ = false;
  if (x_ >= kPanelWidth) {
    ++x_;
    return;
  }

  bool background = true;
  if (!lcdc(kBgOn)) {
    if (color_mode_) {
      behind = false;
    } else {
      background = false;
    }
  }
  const unsigned below = background ? pixel.color : 0U;
  const bool in_front = has_object && !(below != 0 && behind);
  const Pixel& top = in_front ? object : pixel;
  unsigned color = in_front ? object.color : below;
  if (!color_mode_) {
    const std::uint8_t map = io_[in_front ? (object.palette != 0 ? kObp1 : kObp0) : kBgp];
    color = map >> (color * 2) & 3U;
  }
  std::uint16_t out = 0;
  if (!is_color()) {
    out = low16(color | (!in_front ? 0U : object.palette != 0 ? 8U : 4U));
  } else if (!video_palettes_blocked_) {
    const auto& palettes = in_front ? object_palettes_ : background_palettes_;
    const std::size_t at = (top.palette * 4U + color) * 2;
    out = low16((palettes[at] | unsigned{palettes[at + 1]} << 8) & 0x7FFF);
  }
  if (panel_x_ < kPanelWidth && line_ < kPicture) {
    drawn_[line_ * std::size_t{kWidth} + panel_x_] = out;
  }
  ++x_;
  ++panel_x_;
}

// ---- time ----
void GameBoyChip::run_video(unsigned ticks) {
  if (window_line_reached_) {
    window_check_due_ = false;
  } else if (window_check_due_) {
    const unsigned phase = window_check_phase_ + (double_speed_ ? 6U : is_color() ? 0U : 2U);
    const unsigned before = 8 - (phase & 7);
    if (ticks >= before) {
      window_check_due_ = false;
      run_video(before);
      check_window_line();
      if (video_state_ == 21 && is_color() && !double_speed_) {
        window_just_checked_ = true;
      }
      ticks -= before;
    }
  }
  if (lcdc(kPanelOn) && line_cycles_ * 2 + static_cast<int>(ticks) + video_ticks_ > static_cast<int>(kLineCycles * 2)) {
    // The line's time is over before its picture is.
    const int before = static_cast<int>(kLineCycles * 2) - line_cycles_ * 2 + video_ticks_;
    if (before >= 0 && before < static_cast<int>(ticks)) {
      run_video(static_cast<unsigned>(before));
      ticks -= static_cast<unsigned>(before);
    }
    if (video_state_ == 22) {
      set_mode(0);
      interrupt_mode_ = 0;
      update_stat();
    }
    video_state_ = kInterruptedLine;
    video_ticks_ = 0;
  }
  if (late_hblank_interrupt_ && ticks != 0 && line_ < kPicture) {
    late_hblank_interrupt_ = false;
    interrupt_mode_ = 0;
    update_stat();
    interrupt_mode_ = 3;
  }
  since_picture_ += ticks / 2;
  window_check_phase_ = low8(window_check_phase_ + ticks);
  repeat_countdown_ -= std::min(repeat_countdown_, ticks);
  if (stopped_ && !is_color()) { // the picture stands still
    if (since_picture_ >= kFrameCycles) {
      end_picture(false);
    }
    return;
  }
  run_video_states(ticks);
}

// The chip's states, each a case; WAIT leaves the function until its periods have passed and goes on from there.
#define VITRINE_WAIT(state, periods)                                                                                   \
  video_ticks_ -= static_cast<std::int32_t>(periods) * 2;                                                              \
  if (video_ticks_ <= 0) {                                                                                             \
    video_state_ = state;                                                                                              \
    return;                                                                                                            \
  }                                                                                                                    \
  [[fallthrough]];                                                                                                     \
  case state

void GameBoyChip::run_video_states(unsigned ticks) {
  video_run_ = static_cast<std::int32_t>(ticks);
  video_ticks_ += video_run_;
  if (video_ticks_ <= 0) {
    return;
  }
  switch (video_state_) {
  default:
    window_check_phase_ = low8(ticks);
    window_just_checked_ = false;
    if (!lcdc(kPanelOn)) {
      while (true) {
        if (since_picture_ < kFrameCycles) {
          VITRINE_WAIT(1, kFrameCycles - since_picture_) :;
        }
        end_picture(false);
      }
    }

    // The first line after the panel was turned on has no search.
    if (!is_color()) {
      VITRINE_WAIT(23, 1) :;
    }
    line_ = 0;
    window_line_ = 0xFF;
    window_line_reached_ = false;
    x_ = kLineStart;
    fine_scrolled_ = false;
    compared_line_ = 0;
    set_mode(0);
    interrupt_mode_ = kOff;
    set_blocked(false, false, false, false);
    palettes_blocked_ = false;
    line_cycles_ = kSearchCycles - 4;
    update_stat();
    VITRINE_WAIT(2, kSearchCycles - 4) :;
    oam_write_blocked_ = true;
    line_cycles_ += 2;
    update_stat();
    VITRINE_WAIT(34, 2) :;
    object_count_ = line_objects_ = 0;
    line_cycles_ += 8;
    set_mode(3);
    interrupt_mode_ = 3;
    set_blocked(true, !is_color() || double_speed_, true, !is_color() || double_speed_);
    line_cycles_ += 2;
    VITRINE_WAIT(37, 2) :;
    palettes_blocked_ = true;
    line_cycles_ += 3;
    VITRINE_WAIT(38, 3) :;
    vram_read_blocked_ = vram_write_blocked_ = true;
    window_active_ = false;
    goto pixels;

  case kInterruptedLine:
  interrupted:
    if (line_ < kPicture) {
      for (; panel_x_ < kPanelWidth; ++panel_x_) {
        drawn_[line_ * std::size_t{kWidth} + panel_x_] = kPanelOff;
      }
      tell_partner_of_line();
    }
    object_count_ = line_objects_;
    ++line_;
    check_window_line();
    late_hblank_interrupt_ = late_hblank_interrupt_ || (line_ == kPicture && x_ >= 156 && x_ < kLineStart);
    line_cycles_ = 0;
    if (line_ != kPicture) {
      line_cycles_ = 2;
      VITRINE_WAIT(28, 2) :;
      io_[kLy] = line_;
      if (x_ >= 156 && x_ < kLineStart) {
        late_hblank_interrupt_ = true;
      }
      update_stat();
      x_ = kLineStart + 1;
      goto pixels;
    }
    x_ = kLineStart;
    fine_scrolled_ = false;

    while (true) {
      for (; line_ < kPicture; ++line_) {
        // ---- the search ----
        check_window_line();
        oam_write_blocked_ = is_color() && !double_speed_;
        oam_row_ = 0;
        VITRINE_WAIT(35, 2) :;
        oam_write_blocked_ = is_color();
        VITRINE_WAIT(6, 1) :;
        io_[kLy] = line_;
        oam_read_blocked_ = true;
        compared_line_ = line_ != 0 ? kNoLine : 0;
        if (line_ != 0) { // the interrupt comes a period before the mode
          interrupt_mode_ = 2;
          set_mode(0);
        } else if (!is_color()) {
          set_mode(0);
        }
        update_stat();
        VITRINE_WAIT(7, 1) :;
        oam_read_blocked_ = oam_write_blocked_ = true;
        set_mode(2);
        interrupt_mode_ = 2;
        compared_line_ = line_;
        check_window_line();
        update_stat();
        interrupt_mode_ = kOff;
        update_stat();
        object_count_ = line_objects_ = 0;
        for (search_ = 0; search_ < 40; ++search_) {
          if (is_color()) {
            find_object(search_);
          }
          VITRINE_WAIT(8, 2) :;
          if (!is_color()) {
            find_object(search_);
            oam_row_ = low8((search_ & ~1U) * 4 + 8);
          }
          if (search_ == 37) {
            vram_read_blocked_ = !is_color();
            vram_write_blocked_ = palettes_blocked_ = false;
            oam_write_blocked_ = is_color();
          }
        }
        line_cycles_ = kSearchCycles + 4;
        line_objects_ = object_count_;
        oam_row_ = kNoRow;
        set_mode(3);
        interrupt_mode_ = 3;
        set_blocked(true, true, true, true);
        palettes_blocked_ = false;
        update_stat();
        line_cycles_ += 3;
        VITRINE_WAIT(10, 3) :;
        palettes_blocked_ = true;
        line_cycles_ += 2;
        VITRINE_WAIT(32, 2) :;

        // ---- the pixels ----
      pixels:
        no_window_pixel_ = false;
        background_.clear();
        objects_.clear();
        background_.push_row(0, 0, 0, false, false);
        panel_x_ = 0;
        fetch_state_ = kTile1;
        while (true) {
          if (try_window() && io_[kWx] == 0 && (io_[kScx] & 7) != 0 && !is_color()) {
            ++line_cycles_;
            VITRINE_WAIT(42, 1) :;
          }
          while (object_count_ != 0 && object_x_[object_count_ - 1U] < object_match()) {
            --object_count_;
          }
          object_fetching_ = true;
          while (object_waits()) {
            while (fetch_state_ < kHigh2 || background_.size == 0) {
              fetch_background();
              ++line_cycles_;
              VITRINE_WAIT(27, 1) :;
              if (object_aborted_) {
                goto aborted;
              }
            }
            fetch_background();
            ++line_cycles_;
            VITRINE_WAIT(41, 1) :;
            if (object_aborted_) {
              goto aborted;
            }
            fetch_background();
            sync_dma();
            oam_bus_ = {video_oam_read(object_index_[object_count_ - 1U] * 4U + 2),
                        video_oam_read(object_index_[object_count_ - 1U] * 4U + 3)};
            line_cycles_ += 2;
            VITRINE_WAIT(20, 2) :;
            if (object_aborted_) {
              goto aborted;
            }
            sync_dma();
            object_address_ = object_address();
            object_data_[0] = video_read(object_address_);
            line_cycles_ += 2;
            VITRINE_WAIT(39, 2) :;
            if (object_aborted_) {
              goto aborted;
            }
            object_fetching_ = false;
            ++line_cycles_;
            object_address_ = object_address();
            sync_dma();
            object_data_[1] = video_read(low16(object_address_ + 1U));
            VITRINE_WAIT(40, 1) :;
            objects_.overlay_row(object_data_[0], object_data_[1],
                                 color_mode_ ? oam_bus_[1] & 7U : oam_bus_[1] >> 4U & 1U, (oam_bus_[1] & 0x80) != 0,
                                 objects_by_index_ ? object_index_[object_count_ - 1U] : std::uint8_t{0},
                                 (oam_bus_[1] & 0x20) != 0);
            select_fault_data_ = video_vram_blocked_ ? std::uint8_t{0xFF} : vram_[object_address_ + 1U];
            --object_count_;
          }
        aborted:
          object_aborted_ = false;
          object_fetching_ = false;
          render_pixel();
          fetch_background();
          if (x_ == kPanelWidth) {
            break;
          }
          ++line_cycles_;
          VITRINE_WAIT(21, 1) :;
          if (window_166_) {
            interrupt_mode_ = 0;
            update_stat();
          }
        }

        // ---- the rest of the line ----
        x_ = kLineStart;
        fine_scrolled_ = false;
        if (fetch_state_ == kHigh1 || fetch_state_ == kHigh2) {
          tile_data_[1] = tile_data_[0];
        }
        for (; panel_x_ < kPanelWidth && line_ < kPicture; ++panel_x_) { // the panel is behind: its last pixel stays
          const std::size_t at = line_ * std::size_t{kWidth} + panel_x_;
          drawn_[at] = panel_x_ == 0 ? std::uint16_t{0} : drawn_[at - 1];
        }
        if (line_ == kPicture - 1) {
          window_line_ = 0xFF;
        }
        window_active_ = !is_color() && window_line_reached_ && lcdc(kWindowOn) && io_[kWx] == kLastWindow;
        if (window_active_) {
          window_x_ = 1;
          ++window_line_;
        }
        if (!double_speed_) {
          set_mode(0);
          interrupt_mode_ = 0;
          set_blocked(is_color(), false, false, false);
        }
        ++line_cycles_;
        VITRINE_WAIT(22, 1) :;
        set_mode(0);
        interrupt_mode_ = 0;
        set_blocked(false, false, false, false);
        update_stat();
        line_cycles_ += 2;
        VITRINE_WAIT(33, 2) :;
        palettes_blocked_ = !double_speed_;
        if (video_dma_by_line_ && !halted_ && !stopped_) {
          video_dma_on_ = true;
        }
        line_cycles_ += 2;
        VITRINE_WAIT(36, 2) :;
        palettes_blocked_ = false;
        if (line_cycles_ > kLineCycles - 2) {
          line_cycles_ = 0;
          VITRINE_WAIT(43, kLineCycles) :;
          goto interrupted;
        }
        rest_ = low16(kLineCycles - line_cycles_ - 2U);
        line_cycles_ = 0;
        VITRINE_WAIT(11, rest_) :;
        line_cycles_ = 0;
        VITRINE_WAIT(31, 2) :;
        tell_partner_of_line();
        if (line_ != kPicture - 1) {
          interrupt_mode_ = 2;
        }
      }

      // ---- the lines without a picture ----
      for (; line_ < kLines - 1; ++line_) {
        compared_line_ = kNoLine;
        update_stat();
        VITRINE_WAIT(26, 2) :;
        io_[kLy] = line_;
        if (line_ == kPicture && !stat_line_ && (io_[kStat] & 0x20) != 0) {
          io_[kRequests] |= kStatRequest;
        }
        VITRINE_WAIT(12, 2) :;
        if (late_hblank_interrupt_) {
          late_hblank_interrupt_ = false;
          interrupt_mode_ = 0;
        }
        compared_line_ = line_;
        update_stat();
        VITRINE_WAIT(24, 1) :;
        if (line_ == kPicture) {
          set_mode(1);
          io_[kRequests] |= kVblankRequest;
          if (!stat_line_ && (io_[kStat] & 0x20) != 0) { // the search's interrupt comes here too
            io_[kRequests] |= kStatRequest;
          }
          interrupt_mode_ = 1;
          update_stat();
          end_picture(true);
          panel_just_on_ = false;
        }
        repeat_countdown_ = kPicture * kLineCycles * 2 + 3640;
        repeat_countdown_ -= std::min(repeat_countdown_, static_cast<std::uint32_t>(video_ticks_));
        VITRINE_WAIT(13, kLineCycles - 5) :;
      }

      // The last one, whose number soon reads as nought.
      compared_line_ = kNoLine;
      update_stat();
      VITRINE_WAIT(19, 2) :;
      io_[kLy] = low8(line_);
      VITRINE_WAIT(14, is_color() ? 2 : 4) :;
      if (!is_color()) {
        io_[kLy] = 0;
      }
      compared_line_ = kLines - 1;
      update_stat();
      VITRINE_WAIT(15, is_color() ? 4 : 2) :;
      io_[kLy] = 0;
      compared_line_ = is_color() ? static_cast<int>(kLines - 1) : kNoLine;
      update_stat();
      VITRINE_WAIT(16, 4) :;
      compared_line_ = 0;
      update_stat();
      VITRINE_WAIT(29, 12) :;
      VITRINE_WAIT(17, kLineCycles - 24) :;
      line_ = 0;
      window_line_reached_ = false;
      if (partner_ != nullptr) {
        partner_->picture();
      }
    }
  }
}

#undef VITRINE_WAIT

} // namespace vitrine::devices
