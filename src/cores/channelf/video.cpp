// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Consoles/Fairchild/ChannelF/ChannelF.IVideoProvider.cs (MIT,
// Asnivor): the eight colours and which of them a row's background brings
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The counters, the blanking and the time at which a dot is written, from the schematics.

#include "cores/channelf/video.h"

#include <algorithm>

namespace vitrine::cores::channelf {
namespace {

constexpr std::uint32_t kBlack = 0xFF101010;
constexpr std::uint32_t kWhite = 0xFFFDFDFD;
constexpr std::uint32_t kRed = 0xFFFF3153;
constexpr std::uint32_t kGreen = 0xFF02CC5D;
constexpr std::uint32_t kBlue = 0xFF4B3FF3;
constexpr std::uint32_t kLightGrey = 0xFFE0E0E0;
constexpr std::uint32_t kLightGreen = 0xFF91FFA6;
constexpr std::uint32_t kLightBlue = 0xFFCED0FF;

// By the row's background, then the dot. On black every dot that is set is white.
constexpr std::array<std::array<std::uint32_t, 4>, 4> kColours = {{{kBlack, kWhite, kWhite, kWhite},
                                                                   {kLightBlue, kBlue, kRed, kGreen},
                                                                   {kLightGrey, kBlue, kRed, kGreen},
                                                                   {kLightGreen, kBlue, kRed, kGreen}}};

// The horizontal counter's places at which the sync pulse begins and ends, and the two dots behind a row's background.
constexpr int kSyncStart = 112;
constexpr int kSyncEnd = 122;
constexpr std::size_t kBackgroundLow = 125;
constexpr std::size_t kBackgroundHigh = 126;

} // namespace

Video::Video(const Timing& timing)
    : timing_(timing), sync_start_(kSyncStart * timing.line_clocks / kColumns),
      sync_end_((kSyncEnd * timing.line_clocks + kColumns - 1) / kColumns),
      pixels_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(kShownRows * timing.row_lines), kBlack) {}

void Video::power_on() {
  // what a dynamic RAM may hold when it is switched on; the console's own program clears it
  for (std::size_t dot = 0; dot < memory_.size(); ++dot) {
    memory_[dot] = static_cast<std::uint8_t>((dot >> 6) & 1 ? 3 : 0);
  }
  write_ = Write::Done;
  colour_ = 0;
  column_ = 0;
  row_ = 0;
}

int Video::row_counter() const { return row_of(line_); }

void Video::run_to(std::int64_t now) {
  while (now_ < now) {
    const std::int64_t sync = line_start_ + sync_start_;
    if (now_ < sync) {
      now_ = std::min(now, sync);
      if (now_ == sync && write_ == Write::Waiting) {
        write_dot();
      }
      continue;
    }
    now_ = std::min(now, next_line());
    if (now_ == next_line()) {
      draw_line();
    }
  }
}

void Video::set_write(bool up) {
  if (up) {
    write_ = Write::Armed;
  } else if (write_ == Write::Armed) {
    write_ = Write::Waiting;
    const std::int64_t place = now_ - line_start_;
    if (place >= sync_start_ && place < sync_end_) {
      write_dot();
    }
  }
}

void Video::write_dot() {
  const auto column = static_cast<std::size_t>(~column_ & (kColumns - 1));
  const auto row = static_cast<std::size_t>(~row_ & (kRows - 1));
  memory_[row * kColumns + column] = static_cast<std::uint8_t>((~colour_ >> 6) & 3);
  write_ = Write::Done;
}

// Goes on to the next line and draws it whole, as nothing can change the memory between here and the sync pulse. The
// background was latched as the last line ended, so a row's first line still has the row's above.
void Video::draw_line() {
  const std::size_t last = static_cast<std::size_t>(row_of(line_) % kRows) * kColumns;
  const int background = (memory_[last + kBackgroundLow] >> 1) | (memory_[last + kBackgroundHigh] & 2);
  line_start_ += timing_.line_clocks;
  ++line_count_;
  line_ = line_ + 1 == timing_.frame_lines ? 0 : line_ + 1;

  const int row = row_of(line_);
  if (row < kFirstRow || row >= kFirstRow + kShownRows) {
    return;
  }
  const int shown = line_ - (kFirstRow - timing_.first_row) * timing_.row_lines;
  const std::uint8_t* dots = &memory_[static_cast<std::size_t>(row) * kColumns + kFirstColumn];
  std::uint32_t* out = &pixels_[static_cast<std::size_t>(shown) * kWidth];
  const auto& colours = kColours[static_cast<std::size_t>(background & 3)];
  for (int x = 0; x < kWidth; ++x) {
    out[x] = colours[dots[x] & 3];
  }
}

// The picture isn't in the state: every line of it is drawn again in the next frame.
void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("line_start", line_start_);
    archive.sync("line_count", line_count_);
    archive.sync("now", now_);
    archive.sync("line", line_);
    archive.sync("colour", colour_);
    archive.sync("column", column_);
    archive.sync("row", row_);
    archive.sync("write", write_);
  });
}

} // namespace vitrine::cores::channelf
