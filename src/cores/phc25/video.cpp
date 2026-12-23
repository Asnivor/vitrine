// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The chip's wiring follows MAME's src/mame/sanyo/phc25.cpp (BSD-3-Clause, Curt Coder, Robbbert).

#include "cores/phc25/video.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::phc25 {
namespace {

using devices::Vdg6847Colour;

// The data sheet's colours, as the MC-10's core has them.
constexpr std::array<std::uint32_t, devices::kVdgColours> kColours = {
    0xFF00C000u, 0xFFFFFF00u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFFFFFFu, 0xFF00FFFFu,
    0xFFFF00FFu, 0xFFFF8000u, 0xFF000000u, 0xFF008000u, 0xFF804000u, 0xFFFFC000u};
constexpr auto kBlack = kColours[static_cast<std::size_t>(Vdg6847Colour::Black)];

constexpr int kLeft = devices::vdg::kLeftBorderStart + 8;
constexpr int kHeight60 = 240;
constexpr int kHeight50 = 280;
constexpr int kFirstLine60 = 14; // of the chip's lines
constexpr int kFirstLine50 = -6; // the lines put in before the chip's first

// Where a 50 Hz machine stops its chip, and for how many lines: under the picture and above it, half of the 50 each.
constexpr unsigned kStopBelow = 254;
constexpr int kStoppedLines = 25;

constexpr int kColumns = 32;
constexpr int kTextLines = 12;
constexpr std::size_t kAttributes = 0x800;
constexpr std::size_t kCharacterLines = 16;
constexpr std::uint8_t kInverse = 0x01;
constexpr std::uint8_t kBlocks = 0x02;
constexpr std::uint8_t kOtherColours = 0x04;

// The chip's inputs.
constexpr unsigned kGraphics = 0x80;
constexpr unsigned kHighMode = 0x40; // GM2 is tied high
constexpr unsigned kModeShift = 4;
constexpr unsigned kColourSet = 0x08;
// What comes with a byte.
constexpr unsigned kFetchInverse = 0x100;
constexpr unsigned kFetchBlocks = 0x200;
constexpr unsigned kFetchExternal = 0x400;
constexpr unsigned kFetchColourSet = 0x800;

// The four graphics modes: 128x96 and 128x192 dots of four colours at 0 and 2, 128x192 and 256x192 of two at 1 and 3.
struct GraphicsMode {
  int bytes;
  int lines;
};
constexpr std::array<GraphicsMode, 4> kGraphicsModes = {{{32, 2}, {16, 1}, {32, 1}, {32, 1}}};

} // namespace

void VdgLink::vdg_hs(bool level) {
  video_->line_sync_ = level;
  if (!level) {
    video_->line_ended();
  }
}
void VdgLink::vdg_fs(bool level) {
  video_->field_sync_ = level;
  if (!level) {
    video_->field_ended_ = true;
  }
}
void VdgLink::vdg_fetch(int count, std::uint16_t* destination) {
  const int line = static_cast<int>(video_->vdg_.scanline()) - devices::vdg::kActiveAreaStart;
  for (int index = 0; index < count; ++index) {
    destination[index] = video_->fetch(line, video_->column_);
    ++video_->column_;
  }
}
void VdgLink::vdg_render_line(unsigned /*burst*/, const std::uint8_t* colours) { video_->draw_line(colours); }

Video::Video(std::span<const std::uint8_t> memory, std::span<const std::uint8_t> characters, bool fifty_hertz)
    : memory_(memory), characters_(characters), fifty_hertz_(fifty_hertz),
      height_(fifty_hertz ? kHeight50 : kHeight60), link_{this}, vdg_(link_),
      pixels_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(height_), kBlack) {}

void Video::power_on(std::int64_t now) {
  vdg_.reset(now);
  stopped_lines_ = 0;
  column_ = 0;
  output_line_ = 0;
  field_sync_ = true;
  line_sync_ = true;
  field_ended_ = false;
  set_mode(false, 0, false, now);
}

void Video::set_mode(bool graphics, int mode, bool other_colours, std::int64_t now) {
  draw_to(now);
  graphics_ = graphics;
  mode_ = mode;
  other_colours_ = other_colours;
  vdg_.set_mode((graphics ? kGraphics : 0) | kHighMode | static_cast<unsigned>(mode) << kModeShift |
                    (other_colours ? kColourSet : 0),
                now);
}

void Video::run_event(std::int64_t at) {
  event_at_ = at;
  if (stopped_lines_ == 0) {
    vdg_.run_event(at);
  } else if (at == rise_at_) {
    line_sync_ = true;
    rise_at_ = kNever;
  } else {
    end_stopped_line(at);
  }
}

// The chip has begun a line. On a 50 Hz machine this is where it may have to wait.
void Video::line_ended() {
  column_ = 0;
  const unsigned line = vdg_.scanline();
  if (fifty_hertz_ && (line == kStopBelow || line == 0)) {
    vdg_.pause();
    stopped_lines_ = kStoppedLines;
    rise_at_ = event_at_ + devices::vdg::kHsRisingEdge;
    fall_at_ = event_at_ + kLineTicks;
  }
}

void Video::end_stopped_line(std::int64_t at) {
  static constexpr std::array<std::uint8_t, devices::vdg::kLineDuration + 8> kBlank = [] {
    std::array<std::uint8_t, devices::vdg::kLineDuration + 8> line{};
    line.fill(static_cast<std::uint8_t>(Vdg6847Colour::Black));
    return line;
  }();
  draw_line(kBlank.data());
  line_sync_ = false;
  --stopped_lines_;
  if (stopped_lines_ == 0) {
    vdg_.unpause(at);
    return;
  }
  rise_at_ = at + devices::vdg::kHsRisingEdge;
  fall_at_ = at + kLineTicks;
}

std::uint16_t Video::fetch(int line, int column) const {
  if (line < 0 || column >= kColumns) {
    return kFetchExternal;
  }
  if (graphics_) {
    const GraphicsMode& mode = kGraphicsModes[static_cast<std::size_t>(mode_)];
    const auto address = static_cast<std::size_t>(line / mode.lines * mode.bytes + column);
    const unsigned data = address < memory_.size() ? memory_[address] : 0xFFu;
    return static_cast<std::uint16_t>(data | (other_colours_ ? kFetchColourSet : 0));
  }
  const auto address = static_cast<std::size_t>(line / kTextLines * kColumns + column);
  const std::uint8_t character = memory_[address];
  const std::uint8_t attributes = memory_[kAttributes + address];
  const bool blocks = (attributes & kBlocks) != 0;
  const std::size_t glyph = character * kCharacterLines + static_cast<std::size_t>(line % kTextLines);
  const unsigned data = blocks ? character : characters_[glyph];
  return static_cast<std::uint16_t>(data | kFetchExternal | ((attributes & kInverse) != 0 ? kFetchInverse : 0) |
                                    (blocks ? kFetchBlocks : 0) |
                                    ((attributes & kOtherColours) != 0 ? kFetchColourSet : 0));
}

void Video::draw_line(const std::uint8_t* colours) {
  const int lines = fifty_hertz_ ? kLines50 : kLines60;
  const int first = fifty_hertz_ ? kFirstLine50 : kFirstLine60;
  const int row = (output_line_ - first + lines) % lines;
  output_line_ = (output_line_ + 1) % lines;
  if (row >= height_) {
    return;
  }
  auto* pixels = pixels_.data() + static_cast<std::ptrdiff_t>(row) * kWidth;
  std::transform(colours + kLeft, colours + kLeft + kWidth, pixels,
                 [](std::uint8_t colour) { return kColours[colour]; });
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("phc25_video", 1, [&] {
    archive.sync("column", column_);
    archive.sync("output_line", output_line_);
    archive.sync("graphics", graphics_);
    archive.sync("mode", mode_);
    archive.sync("other_colours", other_colours_);
    archive.sync("field_sync", field_sync_);
    archive.sync("line_sync", line_sync_);
    archive.sync("field_ended", field_ended_);
    archive.sync("stopped_lines", stopped_lines_);
    archive.sync("rise_at", rise_at_);
    archive.sync("fall_at", fall_at_);
    vdg_.sync_state(archive);
  });
}

} // namespace vitrine::cores::phc25
