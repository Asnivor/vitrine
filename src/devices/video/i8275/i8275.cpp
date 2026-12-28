// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, AJR
// Derived from: MAME @ db241df3f0 src/devices/video/i8275.cpp and i8275.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "devices/video/i8275/i8275.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

// The character attribute code's interpretation per line position (above, at and below the
// underline), from MAME's i8275_device::character_attribute (MAME, BSD-3-Clause).
constexpr int kCharacterAttribute[3][16] = {
    {2, 2, 4, 4, 2, 4, 4, 4, 2, 4, 4, 0, 2, 0, 0, 0},
    {8, 0xc, 8, 0xc, 1, 0xc, 8, 1, 1, 4, 1, 0, 2, 0, 0, 0},
    {4, 4, 2, 2, 4, 4, 4, 2, 2, 4, 4, 0, 2, 0, 0, 0},
};

} // namespace

void I8275::reset() {
  set_drq_line(false);
  set_irq_line(false);
  status_ = 0;
  params_.fill(0);
  param_index_ = 0;
  param_end_ = kRegScn4;
  for (auto& row : buffer_) {
    row.fill(0);
  }
  for (auto& row : fifo_) {
    row.fill(0);
  }
  buffer_dma_ = 0;
  buffer_index_ = 0;
  fifo_index_ = 0;
  fifo_out_index_ = 0;
  dma_index_ = 0;
  dma_last_char_ = 0;
  drq_time_ = 0;
  drq_delay_ = -1;
  hrtc_ = false;
  vrtc_ = false;
  line_counter_ = 0;
  light_pen_ = false;
  scanline_ = 0;
  line_pos_ = 0;
  char_time_ = 0;
  started_ = false;
  dma_stop_ = true;
  dma_begun_ = false;
  end_of_screen_ = false;
  preset_ = false;
  cursor_blink_ = 0;
  char_blink_ = 0;
  stored_attr_ = 0;
  field_attr_ = 0;
  recompute_parameters();
}

void I8275::recompute_parameters() {
  const int rows = std::max(1, character_rows_per_frame());
  const int scanlines = std::max(1, scanlines_per_row());
  irq_scanline_ = (rows - 1) * scanlines;
  vrtc_scanline_ = rows * scanlines;
  vrtc_drq_scanline_ = std::max(0, lines_total() - scanlines);
  const int columns = std::max(1, columns_total());
  const int lines = std::max(1, lines_total());
  scanline_ %= lines;
  line_pos_ %= columns;
}

void I8275::set_drq_line(bool asserted) {
  if (drq_ == asserted) {
    return;
  }
  drq_ = asserted;
  if (asserted) {
    drq_time_ = char_time_;
  }
  host_.crtc_drq(asserted);
}

void I8275::set_irq_line(bool asserted) {
  if (irq_ == asserted) {
    return;
  }
  irq_ = asserted;
  host_.crtc_irq(asserted);
}

void I8275::service_drq() {
  if (!drq_ && drq_delay_ == 0) {
    drq_delay_ = -1;
    set_drq_line(true);
  }
}

void I8275::run_to(std::int64_t char_clock) {
  if (!started_ && char_clock > char_time_) {
    started_ = true;
    scanline_tick();
  }
  while (char_time_ < char_clock) {
    tick_char();
  }
}

void I8275::tick_char() {
  ++char_time_;
  if (preset_) {
    return; // counters held at the preset until the next command
  }
  if (drq_delay_ > 0) {
    --drq_delay_;
    if (drq_delay_ == 0) {
      service_drq();
    }
  }
  ++line_pos_;
  const int columns = std::max(1, columns_total());
  if (line_pos_ >= columns) {
    line_pos_ = 0;
    scanline_tick();
  } else if (line_pos_ == characters_per_row()) {
    hrtc_ = true;
  }
  service_drq();
}

void I8275::vrtc_start() {
  field_attr_ = 0;
  buffer_index_ = characters_per_row();
  dma_stop_ = !dma_begun_;
  end_of_screen_ = (status_ & kStVe) == 0;
  cursor_blink_ = (cursor_blink_ + 1) & 0x1F;
  char_blink_ = (char_blink_ + 1) & 0x3F;
  stored_attr_ = 0;
}

void I8275::dma_start() {
  buffer_index_ = 0;
  fifo_index_ = 0;
  dma_index_ = 0;
  dma_last_char_ = 0;
  drq_delay_ = 0;
  service_drq();
}

void I8275::scanline_tick() {
  const int scanlines = std::max(1, scanlines_per_row());
  const int scanline = scanline_;
  const int rc = scanline / scanlines;
  const int lc = scanline % scanlines;
  const int line_counter = offset_line_counter() ? ((lc - 1) % scanlines) : lc;
  line_counter_ = line_counter;
  hrtc_ = false;

  if (scanline == 0) {
    vrtc_ = false;
  }

  if (lc == 0 && scanline < vrtc_scanline_) {
    if (!dma_stop_ && buffer_index_ < characters_per_row()) {
      // The row's characters were not all fetched: data underrun.
      status_ |= kStDu;
      dma_stop_ = true;
      end_of_screen_ = true;
      drq_delay_ = -1;
      set_drq_line(false);
    }
    if (!dma_stop_) {
      buffer_dma_ = !buffer_dma_;
      if (scanline < (vrtc_scanline_ - scanlines)) {
        dma_start();
      }
    }
  }

  if (scanline == irq_scanline_) {
    if ((status_ & kStIe) != 0 && (status_ & kStIr) == 0) {
      status_ |= kStIr;
      set_irq_line(true);
    }
  }

  if (scanline == vrtc_scanline_) {
    vrtc_ = true;
    vrtc_start();
  }

  if (scanline == vrtc_drq_scanline_) {
    if (!dma_stop_) {
      buffer_dma_ = !buffer_dma_;
      dma_start();
    }
  }

  if (scanline < vrtc_scanline_) {
    int end_of_row = 0;
    int blank_row = 0;
    if (end_of_screen_ || (status_ & kStVe) == 0) {
      end_of_row |= 1;
    }
    if (underline() >= 8 && (lc == 0 || lc == scanlines - 1)) {
      blank_row |= 1;
    }
    fifo_out_index_ = 0;
    field_attr_ = stored_attr_;
    const int columns = std::min(characters_per_row(), kMaxCharacters);
    for (int sx = 0; sx < columns; ++sx) {
      auto [data, attr] = char_from_buffer(sx, rc, lc, end_of_row, blank_row);
      host_.crtc_draw_character(sx * character_width_, scanline, line_counter, data, attr);
    }
    if ((scanlines - lc) == 1) {
      stored_attr_ = field_attr_;
    }
  }

  ++scanline_;
  const int lines = std::max(1, lines_total());
  if (scanline_ >= lines) {
    scanline_ = 0;
  }
}

std::pair<std::uint8_t, std::uint8_t> I8275::char_from_buffer(int sx, int rc, int lc, int& end_of_row,
                                                               int blank_row) {
  const int read_buffer = !buffer_dma_;
  const int index = std::min(sx, kMaxCharacters - 1);
  std::uint8_t data = (end_of_row & 1) != 0 ? 0 : buffer_[static_cast<std::size_t>(read_buffer)]
                                                             [static_cast<std::size_t>(index)];
  std::uint8_t attr = field_attr_;
  int lineattr = 0;

  if ((data & 0xC0) == 0x80) {
    // Field attribute code: changes the attributes of the characters that follow (the characters
    // themselves come from the FIFO when the field attribute is not to be displayed).
    field_attr_ = static_cast<std::uint8_t>(data & (kFach | kFacb | kFacg | kFacr | kFacu));
    if (!visible_field_attribute()) {
      attr = field_attr_;
      data = fifo_[static_cast<std::size_t>(read_buffer)][static_cast<std::size_t>(fifo_out_index_)];
      fifo_out_index_ = (fifo_out_index_ + 1) & 0x0F;
      if ((blank_row & 1) != 0) {
        attr |= kFacb;
      } else if (!(char_blink_ < 32)) {
        attr = static_cast<std::uint8_t>(attr & ~kFacb);
      }
      if (lc != underline()) {
        attr = static_cast<std::uint8_t>(attr & ~kFacu);
      }
    } else {
      attr = kFacb;
    }
  } else if (data >= 0xF0 || (end_of_row & 1) != 0) {
    switch (data) {
    case kSccEndOfRow:
    case kSccEndOfRowDma: end_of_row |= 1; break;
    case kSccEndOfScreen:
    case kSccEndOfScreenDma: end_of_screen_ = true; break;
    default: break;
    }
    attr = kFacb;
  } else if (data >= 0xC0) {
    // Character attribute code.
    attr = static_cast<std::uint8_t>(data & (char_blink_ < 32 ? (kCaH | kCaB) : kCaH));
    const int cccc = (data >> 2) & 0x0F;
    std::uint8_t ca = 0;
    if (lc < underline()) {
      ca = static_cast<std::uint8_t>(kCharacterAttribute[0][cccc]);
    } else if (lc == underline()) {
      ca = static_cast<std::uint8_t>(kCharacterAttribute[1][cccc]);
    } else {
      ca = static_cast<std::uint8_t>(kCharacterAttribute[2][cccc]);
    }
    if ((ca & kCaLten) != 0) {
      attr |= kFacu;
    }
    if ((ca & kCaVsp) != 0) {
      attr |= kFacb;
    }
    lineattr = ca >> 2;
  } else {
    if ((blank_row & 1) != 0) {
      attr |= kFacb;
    } else if (!(char_blink_ < 32)) {
      attr = static_cast<std::uint8_t>(attr & ~kFacb);
    }
    if (lc != underline()) {
      attr = static_cast<std::uint8_t>(attr & ~kFacu);
    }
  }

  if (rc == params_[kRegCurRow] && sx == params_[kRegCurCol]) {
    if ((cursor_format() & 0x02) != 0 || cursor_blink_ < 16) {
      if ((cursor_format() & 0x01) != 0) {
        if (lc == underline()) {
          attr |= kFacu;
        }
      } else {
        attr ^= kFacr;
      }
    }
  }
  return {static_cast<std::uint8_t>(data & 0x7F), static_cast<std::uint8_t>(attr | (lineattr << 6))};
}

std::uint8_t I8275::read(int offset) {
  if ((offset & 1) != 0) {
    const std::uint8_t status = status_;
    if ((status_ & kStIr) != 0) {
      set_irq_line(false);
    }
    status_ = static_cast<std::uint8_t>(status_ & ~(kStIr | kStLp | kStIc | kStDu | kStFo));
    return status;
  }
  const std::uint8_t data = param_index_ >= 0 && param_index_ < kParamCount ? params_[static_cast<std::size_t>(param_index_)] : 0;
  if (param_index_ < kParamCount) {
    ++param_index_;
  }
  if (param_index_ > param_end_) {
    status_ |= kStIc;
  }
  return data;
}

void I8275::write(int offset, std::uint8_t data) {
  if ((offset & 1) != 0) {
    if (preset_) {
      preset_ = false;
      scanline_ = vrtc_drq_scanline_;
      line_pos_ = 0;
      hrtc_ = false;
      drq_delay_ = -1;
    }
    switch ((data >> 5) & 0x07) {
    case kCmdReset:
      status_ = static_cast<std::uint8_t>(status_ & ~(kStIe | kStIr | kStVe));
      set_irq_line(false);
      set_drq_line(false);
      drq_delay_ = -1;
      dma_stop_ = true;
      dma_begun_ = false;
      param_index_ = kRegScn1;
      param_end_ = kRegScn4;
      break;
    case kCmdStartDisplay:
      params_[kRegDma] = data;
      dma_begun_ = true; // the requests come with the next frame's first row
      status_ |= kStIe | kStVe;
      break;
    case kCmdStopDisplay: status_ = static_cast<std::uint8_t>(status_ & ~kStVe); break;
    case kCmdReadLightPen:
      param_index_ = kRegLpenCol;
      param_end_ = kRegLpenRow;
      break;
    case kCmdLoadCursor:
      param_index_ = kRegCurCol;
      param_end_ = kRegCurRow;
      break;
    case kCmdEnableInterrupt: status_ |= kStIe; break;
    case kCmdDisableInterrupt: status_ = static_cast<std::uint8_t>(status_ & ~kStIe); break;
    case kCmdPresetCounters: preset_ = true; break;
    default: break;
    }
    return;
  }
  if (param_index_ >= 0 && param_index_ < kParamCount) {
    params_[static_cast<std::size_t>(param_index_)] = data;
    if (param_index_ == kRegScn4) {
      recompute_parameters();
    }
    ++param_index_;
  }
}

void I8275::dack_write(std::uint8_t data) {
  set_drq_line(false);

  if (!visible_field_attribute() && (dma_last_char_ & 0xC0) == 0x80) {
    if (fifo_index_ == 16) {
      fifo_index_ = 0;
      status_ |= kStFo;
    }
    fifo_[static_cast<std::size_t>(buffer_dma_)][static_cast<std::size_t>(fifo_index_)] =
        static_cast<std::uint8_t>(data & 0x7F);
    ++fifo_index_;
    data = 0;
  } else if (buffer_index_ < characters_per_row()) {
    const int index = std::min(buffer_index_, kMaxCharacters - 1);
    buffer_[static_cast<std::size_t>(buffer_dma_)][static_cast<std::size_t>(index)] = data;
    ++buffer_index_;
  }

  ++dma_index_;

  switch (dma_last_char_) {
  case kSccEndOfRowDma: buffer_index_ = characters_per_row(); break;
  case kSccEndOfScreenDma:
    dma_stop_ = true;
    buffer_index_ = characters_per_row();
    break;
  default:
    if (buffer_index_ == characters_per_row()) {
      drq_delay_ = -1;
    } else if ((dma_index_ % dma_burst_count()) == 0) {
      // The burst space is in character clocks from the request, not from the acknowledge.
      const int elapsed = static_cast<int>(std::max<std::int64_t>(0, char_time_ - drq_time_));
      const int wait = std::max(0, dma_burst_space() - elapsed);
      if (wait == 0) {
        drq_delay_ = 0;
        service_drq();
      } else {
        drq_delay_ = wait;
      }
    } else {
      drq_delay_ = 0;
      service_drq();
    }
    break;
  }

  dma_last_char_ = data;
}

void I8275::set_light_pen(bool state) {
  if (!light_pen_ && state) {
    params_[kRegLpenCol] = static_cast<std::uint8_t>(std::min(line_pos_, 255));
    params_[kRegLpenRow] = static_cast<std::uint8_t>(std::min(scanline_ / std::max(1, scanlines_per_row()), 255));
    status_ |= kStLp;
  }
  light_pen_ = state;
}

void I8275::sync_state(emu::StateArchive& ar) {
  ar.section("I8275", 2, [&] {
    ar.sync("status", status_);
    ar.sync_array("params", std::span(params_));
    ar.sync("param_index", param_index_);
    ar.sync("param_end", param_end_);
    ar.sync_array("buffer0", std::span(buffer_[0]));
    ar.sync_array("buffer1", std::span(buffer_[1]));
    ar.sync_array("fifo0", std::span(fifo_[0]));
    ar.sync_array("fifo1", std::span(fifo_[1]));
    ar.sync("buffer_dma", buffer_dma_);
    ar.sync("buffer_index", buffer_index_);
    ar.sync("fifo_index", fifo_index_);
    ar.sync("fifo_out_index", fifo_out_index_);
    ar.sync("dma_index", dma_index_);
    ar.sync("dma_last_char", dma_last_char_);
    ar.sync("drq", drq_);
    ar.sync("irq", irq_);
    ar.sync("hrtc", hrtc_);
    ar.sync("vrtc", vrtc_);
    ar.sync("line_counter", line_counter_);
    ar.sync("drq_time", drq_time_);
    ar.sync("drq_delay", drq_delay_);
    ar.sync("light_pen", light_pen_);
    ar.sync("scanline", scanline_);
    ar.sync("line_pos", line_pos_);
    ar.sync("char_time", char_time_);
    ar.sync("started", started_);
    ar.sync("irq_scanline", irq_scanline_);
    ar.sync("vrtc_scanline", vrtc_scanline_);
    ar.sync("vrtc_drq_scanline", vrtc_drq_scanline_);
    ar.sync("dma_stop", dma_stop_);
    if (ar.section_version() >= 2) {
      ar.sync("dma_begun", dma_begun_);
    } else {
      dma_begun_ = true;
    }
    ar.sync("end_of_screen", end_of_screen_);
    ar.sync("preset", preset_);
    ar.sync("cursor_blink", cursor_blink_);
    ar.sync("char_blink", char_blink_);
    ar.sync("stored_attr", stored_attr_);
    ar.sync("field_attr", field_attr_);
  });
}

} // namespace vitrine::devices
