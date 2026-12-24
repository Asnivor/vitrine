// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The latch and the chip's wiring follow MAME's src/mame/apf/apf.cpp (BSD-3-Clause, Robbbert).

#include "cores/apf/video.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::apf {
namespace {

using devices::Vdg6847Colour;

// The data sheet's colours, as the MC-10's core has them.
constexpr std::array<std::uint32_t, devices::kVdgColours> kColours = {
    0xFF00C000u, 0xFFFFFF00u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFFFFFFu, 0xFF00FFFFu,
    0xFFFF00FFu, 0xFFFF8000u, 0xFF000000u, 0xFF008000u, 0xFF804000u, 0xFFFFC000u};

constexpr int kLeft = devices::vdg::kLeftBorderStart + 8;
constexpr int kTop = 14;
constexpr int kColumns = 32;
constexpr std::size_t kUpperHalf = 0x200;

// The chip's inputs. GM2 and GM1 are tied high.
constexpr unsigned kGraphics = 0x80;
constexpr unsigned kFixedMode = 0x60;
constexpr unsigned kFine = 0x10; // GM0: 256 dots of two colours for 128 of four
// What comes with a byte.
constexpr unsigned kInvert = 0x100;
constexpr unsigned kSemigraphics = 0x200;
constexpr unsigned kColourSet = 0x800;

} // namespace

void VdgLink::vdg_hs(bool level) {
  if (!level) {
    video_->horizontal_sync();
  }
}
void VdgLink::vdg_fs(bool level) {
  video_->field_sync_ = level;
  if (!level) {
    video_->line_address_ = 0;
  }
}
void VdgLink::vdg_fetch(int count, std::uint16_t* destination) {
  for (int index = 0; index < count; ++index) {
    destination[index] = video_->fetch(video_->column_);
    ++video_->column_;
  }
}
void VdgLink::vdg_render_line(unsigned /*burst*/, const std::uint8_t* colours) { video_->draw_line(colours); }

Video::Video(std::span<const std::uint8_t> ram)
    : ram_(ram), link_{this}, vdg_(link_),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, kColours[static_cast<std::size_t>(Vdg6847Colour::Black)]) {}

void Video::power_on(std::int64_t now) {
  vdg_.reset(now);
  line_address_ = 0;
  column_ = 0;
  latch_ = 0;
  field_sync_ = true;
  set_mode(graphics_, fine_, now);
}

void Video::set_mode(bool graphics, bool fine, std::int64_t now) {
  draw_to(now);
  graphics_ = graphics;
  fine_ = fine;
  vdg_.set_mode(kFixedMode | (graphics ? kGraphics : 0) | (fine ? kFine : 0), now);
}

void Video::set_latch_open(bool open, std::int64_t now) {
  if (open != latch_open_) {
    draw_to(now);
    latch_open_ = open;
  }
}

// A line has ended. The chip's address moves on by a line's bytes after the last line of a row: 12 lines in text, and
// one in the two graphics modes wired here. A game that starts the frame in text and changes to graphics therefore
// begins its picture where the text's rows left the address, not where the line is.
void Video::horizontal_sync() {
  column_ = 0;
  const auto line = static_cast<int>(vdg_.scanline()) - 1;
  const bool in_picture = line >= devices::vdg::kActiveAreaStart && line < devices::vdg::kActiveAreaEnd;
  if (in_picture && (graphics_ || vdg_.row == 0)) {
    line_address_ += kColumns;
  }
}

std::uint16_t Video::fetch(int column) {
  if (column >= kColumns) {
    return 0; // the chip's address stands still in the border
  }
  const int address = line_address_ + column;
  if (!graphics_) {
    const std::uint8_t character = ram_[kUpperHalf | static_cast<std::size_t>(address & 0x1FF)];
    if (latch_open_) {
      latch_ = character;
    }
    return static_cast<std::uint16_t>(character | ((character & 0x40) != 0 ? kInvert : 0) |
                                      ((character & 0x80) != 0 ? kSemigraphics : 0) |
                                      ((latch_ & 0x40) != 0 ? kColourSet : 0));
  }
  if (latch_open_) {
    latch_ = ram_[static_cast<std::size_t>(((address >> 4) & 0x1E0) | column)];
  }
  const int pattern = (latch_ & 0x1F) << 4 | ((address >> 5) & 0x0F);
  return static_cast<std::uint16_t>(ram_[kUpperHalf | static_cast<std::size_t>(pattern)] |
                                    ((latch_ & 0x40) != 0 ? kColourSet : 0));
}

void Video::draw_line(const std::uint8_t* colours) {
  const int row = static_cast<int>(vdg_.scanline()) - kTop;
  if (row < 0 || row >= kHeight) {
    return;
  }
  auto* pixels = pixels_.data() + static_cast<std::ptrdiff_t>(row) * kWidth;
  std::transform(colours + kLeft, colours + kLeft + kWidth, pixels,
                 [](std::uint8_t colour) { return kColours[colour]; });
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("apf_video", 1, [&] {
    archive.sync("line_address", line_address_);
    archive.sync("column", column_);
    archive.sync("latch", latch_);
    archive.sync("latch_open", latch_open_);
    archive.sync("graphics", graphics_);
    archive.sync("fine", fine_);
    archive.sync("field_sync", field_sync_);
    vdg_.sync_state(archive);
  });
}

} // namespace vitrine::cores::apf
