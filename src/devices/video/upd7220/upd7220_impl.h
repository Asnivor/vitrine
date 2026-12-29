// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Miodrag Milanovic, Carl, Brian Johnson
// Derived from: MAME @ db241df3f0 src/devices/video/upd7220.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/upd7220/upd7220.h"

#include <algorithm>

namespace vitrine::devices {

// A power-on: the RESET command leaves the parameters alone.
template <class Memory>
void Upd7220<Memory>::reset() {
  fifo_head_ = 0;
  fifo_count_ = 0;
  reading_ = false;
  command_ = 0;
  parameter_count_ = 0;
  parameters_.fill(0);
  parameter_ram_.fill(0);
  partitions_.fill(0);
  parameter_ram_at_ = 0;
  display_enabled_ = false;
  master_ = false;
  lines_per_row_ = 1;
  display_zoom_ = 0;
  character_zoom_ = 0;
  cursor_displayed_ = false;
  address_ = 0;
  mask_ = 0;
  pattern_ = 0;
  figure_ = Figure::None;
  reset_figure_parameters();
}

template <class Memory>
void Upd7220<Memory>::reset_figure_parameters() {
  dc_ = 0;
  d_ = 8;
  d1_ = -1;
  d2_ = 8;
  dm_ = -1;
  graphics_drawing_ = false;
  figure_type_ = 0;
  pattern_ = static_cast<std::uint16_t>(parameter_ram_[8] | parameter_ram_[9] << 8);
}

// ---- time ----

template <class Memory>
std::int64_t Upd7220<Memory>::drawing_time(std::int64_t clock) const {
  const bool only_in_blank = (timing_.mode & 0x10) != 0;
  if (!only_in_blank || vertical_blank_ || !display_enabled_) {
    return clock;
  }
  const std::int64_t active_end = line_clock_ + timing_.active_words * std::int64_t{2};
  return std::max(clock, active_end);
}

template <class Memory>
void Upd7220<Memory>::run_to(std::int64_t clock) {
  while (true) {
    if (figure_ != Figure::None) {
      const std::int64_t start = drawing_time(clock_);
      if (start + kDrawClocks > clock) {
        return;
      }
      clock_ = start + kDrawClocks;
      draw_step();
      continue;
    }
    if (reading_ || fifo_count_ == 0) {
      break;
    }
    if (clock_ + entry_clocks > clock) {
      return;
    }
    clock_ += entry_clocks;
    const std::uint16_t entry = fifo_[static_cast<std::size_t>(fifo_head_)];
    fifo_head_ = (fifo_head_ + 1) % kFifoSize;
    --fifo_count_;
    process(entry);
  }
  clock_ = std::max(clock_, clock);
}

// ---- the bus ----

template <class Memory>
void Upd7220<Memory>::push(std::uint16_t entry) {
  if (reading_ && (entry & kCommandFlag) != 0) {
    // A command turns the FIFO round, and what was in it is lost.
    reading_ = false;
    fifo_count_ = 0;
  }
  if (reading_ || fifo_count_ == kFifoSize) {
    return;
  }
  fifo_[static_cast<std::size_t>((fifo_head_ + fifo_count_) % kFifoSize)] = entry;
  ++fifo_count_;
}

template <class Memory>
std::uint8_t Upd7220<Memory>::status() const {
  int value = 0;
  if (reading_ && fifo_count_ != 0) {
    value |= kDataReady;
  }
  if (fifo_count_ == kFifoSize) {
    value |= kFifoFull;
  }
  if (fifo_count_ == 0) {
    value |= kFifoEmpty;
  }
  if (figure_ != Figure::None) {
    value |= kDrawing;
  }
  return static_cast<std::uint8_t>(value);
}

template <class Memory>
std::uint8_t Upd7220<Memory>::read_data() {
  if (!reading_ || fifo_count_ == 0) {
    return 0xFF;
  }
  const auto value = static_cast<std::uint8_t>(fifo_[static_cast<std::size_t>(fifo_head_)]);
  fifo_head_ = (fifo_head_ + 1) % kFifoSize;
  --fifo_count_;
  if ((command_ & 0xE4) == 0xA0) {
    read_words();
  }
  return value;
}

template <class Memory>
void Upd7220<Memory>::queue_read(int value) {
  fifo_[static_cast<std::size_t>((fifo_head_ + fifo_count_) % kFifoSize)] = static_cast<std::uint16_t>(value & 0xFF);
  ++fifo_count_;
}

// ---- commands ----

template <class Memory>
void Upd7220<Memory>::process(std::uint16_t entry) {
  if ((entry & kCommandFlag) != 0) {
    command(static_cast<std::uint8_t>(entry));
  } else {
    parameter(static_cast<std::uint8_t>(entry));
  }
}

template <class Memory>
void Upd7220<Memory>::command(std::uint8_t value) {
  command_ = value;
  parameter_count_ = 0;
  switch (value) {
  case 0x00: // RESET
    display_enabled_ = false;
    address_ = 0;
    mask_ = 0;
    fifo_count_ = 0;
    return;
  case 0x0C: // BCTRL
  case 0x0D:
    display_enabled_ = (value & 1) != 0;
    return;
  case 0x0E: // SYNC
  case 0x0F:
    display_enabled_ = (value & 1) != 0;
    return;
  case 0x6B:
    display_enabled_ = true;
    return;  // START
  case 0x6C: // FIGD
    switch (figure_type_) {
    case 0:
      begin_figure(Figure::Dots);
      break;
    case 1:
      begin_figure(Figure::Line);
      break;
    case 4:
      begin_figure(Figure::Arc);
      break;
    case 8:
      begin_figure(Figure::Rectangle);
      break;
    default:
      reset_figure_parameters();
      break;
    }
    return;
  case 0x68: // GCHRD
    if ((figure_type_ & 15) == 2) {
      begin_figure(Figure::Characters);
    } else {
      reset_figure_parameters();
    }
    return;
  case 0x6E: // VSYNC
  case 0x6F:
    master_ = (value & 1) != 0;
    return;
  case 0xE0: // CURD
    reading_ = true;
    fifo_count_ = 0;
    queue_read(static_cast<int>(address_));
    queue_read(static_cast<int>(address_ >> 8));
    queue_read(static_cast<int>(address_ >> 16));
    queue_read(mask_);
    queue_read(mask_ >> 8);
    return;
  case 0xC0: // LPRD: no light pen
    reading_ = true;
    fifo_count_ = 0;
    queue_read(0);
    queue_read(0);
    queue_read(0);
    return;
  default:
    break;
  }
  if ((value & 0xF0) == 0x70) { // PRAM
    parameter_ram_at_ = value & 15;
  } else if ((value & 0xE4) == 0x20) { // WDAT
    operation_ = value & 3;
  } else if ((value & 0xE4) == 0xA0) { // RDAT
    reading_ = true;
    fifo_count_ = 0;
    read_words();
  }
}

template <class Memory>
void Upd7220<Memory>::parameter(std::uint8_t value) {
  if ((command_ & 0xF0) == 0x70) {
    if (parameter_ram_at_ < 16) {
      parameter_ram_[static_cast<std::size_t>(parameter_ram_at_)] = value;
      if (parameter_ram_at_ == 8) {
        pattern_ = static_cast<std::uint16_t>((pattern_ & 0xFF00) | value);
      } else if (parameter_ram_at_ == 9) {
        pattern_ = static_cast<std::uint16_t>((pattern_ & 0x00FF) | value << 8);
      }
      ++parameter_ram_at_;
    }
    return;
  }
  if (parameter_count_ < static_cast<int>(parameters_.size())) {
    parameters_[static_cast<std::size_t>(parameter_count_)] = value;
    ++parameter_count_;
  }
  const auto& p = parameters_;
  if ((command_ & 0xE4) == 0x20) { // WDAT
    if (parameter_count_ == ((command_ & 0x10) != 0 ? 1 : 2)) {
      begin_words();
      parameter_count_ = 0;
    }
    return;
  }
  switch (command_) {
  case 0x00:
  case 0x0E:
  case 0x0F:
    if (parameter_count_ == 8) {
      set_timing();
    }
    break;
  case 0x4B: // CCHAR
    if (parameter_count_ == 1) {
      lines_per_row_ = (value & 0x1F) + 1;
      cursor_displayed_ = (value & 0x80) != 0;
    } else if (parameter_count_ == 2) {
      cursor_top_ = value & 0x1F;
      steady_cursor_ = (value & 0x20) != 0;
      blink_rate_ = (blink_rate_ & 0x1C) | value >> 6;
    } else if (parameter_count_ == 3) {
      cursor_bottom_ = value >> 3;
      blink_rate_ = (value & 7) << 2 | p[1] >> 6;
    }
    break;
  case 0x46: // ZOOM
    character_zoom_ = value & 15;
    display_zoom_ = value >> 4;
    break;
  case 0x49: // CURS
    if (parameter_count_ == 2) {
      address_ = static_cast<std::uint32_t>(p[1] << 8 | p[0]);
    } else if (parameter_count_ == 3) {
      address_ = static_cast<std::uint32_t>((p[2] & 3) << 16 | p[1] << 8 | p[0]);
      mask_ = static_cast<std::uint16_t>(1 << (p[2] >> 4));
    }
    break;
  case 0x47: // PITCH
    // Only the first: Burai writes another during its introduction.
    if (parameter_count_ == 1) {
      pitch_ = value;
    }
    break;
  case 0x4A: // MASK
    if (parameter_count_ == 2) {
      mask_ = static_cast<std::uint16_t>(p[1] << 8 | p[0]);
    }
    break;
  case 0x4C: // FIGS
    switch (parameter_count_) {
    case 1:
      direction_ = value & 7;
      figure_type_ = value >> 3;
      break;
    case 2:
      dc_ = (dc_ & 0x3F00) | value;
      break;
    case 3:
      dc_ = (value & 0x3F) << 8 | p[1];
      graphics_drawing_ = (value & 0x40) != 0;
      break;
    case 5:
      d_ = (value & 0x3F) << 8 | p[3];
      break;
    case 7:
      d2_ = (value & 0x3F) << 8 | p[5];
      break;
    case 9:
      d1_ = (value & 0x3F) << 8 | p[7];
      break;
    case 11:
      dm_ = (value & 0x3F) << 8 | p[9];
      break;
    default:
      break;
    }
    break;
  default:
    break;
  }
}

template <class Memory>
void Upd7220<Memory>::set_timing() {
  const auto& p = parameters_;
  timing_.mode = p[0];
  timing_.active_words = p[1] + 2;
  timing_.horizontal_sync = (p[2] & 0x1F) + 1;
  timing_.vertical_sync = (p[3] & 3) << 3 | p[2] >> 5;
  timing_.horizontal_front = (p[3] >> 2) + 1;
  timing_.horizontal_back = (p[4] & 0x3F) + 1;
  timing_.vertical_front = p[5] & 0x3F;
  timing_.active_lines = (p[7] & 3) << 8 | p[6];
  if (timing_.active_lines == 0) {
    timing_.active_lines = 1024;
  }
  timing_.vertical_back = p[7] >> 2;
  pitch_ = timing_.active_words;
  ++timing_changes_;
}

// ---- the display's addresses ----

template <class Memory>
void Upd7220<Memory>::begin_field() {
  // A new start address waits for the next field.
  partitions_ = parameter_ram_;
  raster_ = 0;
  set_partition(0);
}

// The manual gives a graphics display two partitions, with the rest of the parameter RAM its pattern; but the counter
// goes round four whatever the mode, and only the uPD72020 stops at two (Neko Project II, vram/makegrph.c).
template <class Memory>
typename Upd7220<Memory>::Partition Upd7220<Memory>::partition(int index) const {
  const bool characters = (timing_.mode & 0x22) == 0x20;
  const std::uint8_t* p = &partitions_[static_cast<std::size_t>(index) * 4];
  Partition result;
  result.address = characters ? static_cast<std::uint32_t>((p[1] & 0x1F) << 8 | p[0])
                              : static_cast<std::uint32_t>((p[2] & 3) << 16 | p[1] << 8 | p[0]);
  result.lines = (p[3] & 0x3F) << 4 | p[2] >> 4;
  if (result.lines == 0) {
    result.lines = 1024;
  }
  result.image = (p[3] & 0x40) != 0;
  return result;
}

template <class Memory>
void Upd7220<Memory>::set_partition(int index) {
  partition_ = index % partitions();
  const Partition next = partition(partition_);
  row_address_ = next.address;
  partition_lines_ = next.lines;
  image_ = next.image;
}

template <class Memory>
typename Upd7220<Memory>::Line Upd7220<Memory>::next_line() {
  const Line line{row_address_, raster_, image_};
  // In the mixed mode only characters have rows: a line of an image partition is shown once.
  const bool mixed = (timing_.mode & 0x22) == 0;
  if (++raster_ >= (mixed && image_ ? 1 : lines_per_row_)) {
    raster_ = 0;
    // The address advances every second display cycle of an image partition, and so by half as much a line.
    row_address_ = (row_address_ + static_cast<std::uint32_t>(pitch_ >> (image_ ? 1 : 0))) & kAddressMask;
  }
  if (--partition_lines_ <= 0) {
    raster_ = 0;
    set_partition(partition_ + 1);
  }
  return line;
}

// ---- drawing ----

template <class Memory>
void Upd7220<Memory>::begin_words() {
  std::uint16_t data = parameters_[0];
  word_mask_ = mask_;
  switch (command_ & 0x18) {
  case 0x00:
    data = static_cast<std::uint16_t>(data | parameters_[1] << 8);
    break;
  case 0x10:
    word_mask_ &= 0x00FF;
    break;
  case 0x18:
    data = static_cast<std::uint16_t>(data << 8);
    word_mask_ &= 0xFF00;
    break;
  default:
    return;
  }
  pattern_ = data;
  if (figure_type_ == 0) {
    figure_ = Figure::Words;
    step_ = 0;
  }
  // With a figure set, WDAT only chooses its operation.
}

template <class Memory>
void Upd7220<Memory>::read_words() {
  const int type = command_ >> 3 & 3;
  while (dc_ > 0 && fifo_count_ < (type == 0 ? kFifoSize - 1 : kFifoSize)) {
    const std::uint16_t word = memory_.gdc_read(address_);
    if (type != 3) {
      queue_read(word);
    }
    if (type == 0 || type == 3) {
      queue_read(word >> 8);
    }
    static constexpr std::array<int, 8> kAcross{0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr std::array<int, 8> kDown{1, 1, 0, -1, -1, -1, 0, 1};
    const auto direction = static_cast<std::size_t>(direction_);
    address_ += static_cast<std::uint32_t>(kAcross[direction] + kDown[direction] * word_pitch());
    address_ &= kAddressMask;
    if (--dc_ == 0) {
      reset_figure_parameters();
    }
  }
}

template <class Memory>
void Upd7220<Memory>::begin_figure(Figure figure) {
  figure_ = figure;
  step_ = 0;
  octant_ = direction_;
  side_ = 0;
  side_step_ = 0;
  switch (figure) {
  case Figure::Line:
    error_ = sign_extend(d_);
    break;
  case Figure::Arc:
    error_ = -d_;
    radius_ = d_ + 1;
    break;
  case Figure::Rectangle:
    if (d_ == 0 && d2_ == 0) {
      finish_figure();
    }
    break;
  case Figure::Characters:
    row_repeat_ = 0;
    column_ = 0;
    column_repeat_ = 0;
    returning_ = false;
    break;
  default:
    break;
  }
}

template <class Memory>
void Upd7220<Memory>::finish_figure() {
  figure_ = Figure::None;
  reset_figure_parameters();
}

template <class Memory>
void Upd7220<Memory>::plot(int cycle) {
  const bool set = (pattern_ >> (cycle & 15) & 1) != 0;
  const std::uint16_t pattern = !dot_mode() ? pattern_ : set ? std::uint16_t{0xFFFF} : std::uint16_t{0};
  memory_.gdc_modify(address_, static_cast<std::uint16_t>(pattern & mask_), mask_, operation_);
}

// Directions go anticlockwise from down: 0 down, 1 down and right, 2 right, up to 7 down and left.
template <class Memory>
void Upd7220<Memory>::move(int direction) {
  direction &= 7;
  if (direction == 0 || direction == 1 || direction == 7) {
    address_ += static_cast<std::uint32_t>(dot_pitch());
  } else if (direction >= 3 && direction <= 5) {
    address_ -= static_cast<std::uint32_t>(dot_pitch());
  }
  if (direction >= 1 && direction <= 3) {
    if ((mask_ & 0x8000) != 0) {
      ++address_;
    }
    mask_ = static_cast<std::uint16_t>(mask_ << 1 | mask_ >> 15);
  } else if (direction >= 5) {
    if ((mask_ & 1) != 0) {
      --address_;
    }
    mask_ = static_cast<std::uint16_t>(mask_ >> 1 | mask_ << 15);
  }
  address_ &= kAddressMask;
}

template <class Memory>
void Upd7220<Memory>::draw_step() {
  switch (figure_) {
  case Figure::Words: {
    memory_.gdc_modify(address_, static_cast<std::uint16_t>(pattern_ & word_mask_), word_mask_, operation_);
    static constexpr std::array<int, 8> kAcross{0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr std::array<int, 8> kDown{1, 1, 0, -1, -1, -1, 0, 1};
    const auto direction = static_cast<std::size_t>(direction_);
    address_ += static_cast<std::uint32_t>(kAcross[direction] + kDown[direction] * word_pitch());
    address_ &= kAddressMask;
    if (step_++ >= dc_) {
      finish_figure();
    }
    break;
  }
  case Figure::Dots:
    plot(step_);
    move(direction_);
    if (step_++ >= dc_) {
      finish_figure();
    }
    break;
  case Figure::Line: {
    plot(step_);
    // Odd octants start on the diagonal, even ones on an axis; the error says which of the two each step takes.
    const bool diagonal = error_ >= 0;
    const bool turned = (octant_ & 1) != 0 ? !diagonal : diagonal;
    move(octant_ + (turned ? 1 : 0));
    error_ += error_ < 0 ? sign_extend(d1_) : sign_extend(d2_);
    if (step_++ >= dc_) {
      finish_figure();
    }
    break;
  }
  case Figure::Arc: {
    if (step_ >= dm_) {
      plot(step_);
    }
    const bool diagonal = error_ >= 0;
    if (diagonal) {
      --radius_;
      error_ += (step_ - radius_ + 1) * 2;
    } else {
      error_ += (step_ + 1) * 2;
    }
    const bool turned = (octant_ & 1) != 0 ? !diagonal : diagonal;
    move(octant_ + (turned ? 1 : 0));
    if (step_++ >= dc_) {
      finish_figure();
    }
    break;
  }
  case Figure::Rectangle: {
    // A side with no length is passed over.
    while (side_ <= dc_ && side_step_ >= ((side_ & 1) != 0 ? d2_ : d_)) {
      ++side_;
      side_step_ = 0;
    }
    if (side_ > dc_) {
      finish_figure();
      break;
    }
    plot(side_step_);
    if (side_ > 0 && side_step_ == 0) {
      direction_ = (direction_ + 2) & 7;
    }
    move(direction_);
    ++side_step_;
    if (side_ == dc_ && side_step_ >= ((side_ & 1) != 0 ? d2_ : d_)) {
      finish_figure();
    }
    break;
  }
  case Figure::Characters:
    character_step();
    break;
  case Figure::None:
    break;
  }
}

// A character is drawn to and fro, each of its dots and rows repeated by the zoom. `step_` counts its rows.
template <class Memory>
void Upd7220<Memory>::character_step() {
  const std::uint8_t row = parameter_ram_[static_cast<std::size_t>(15 - (step_ & 7))];
  pattern_ = static_cast<std::uint16_t>(row << 8 | row);
  plot(returning_ ? 15 - (column_ & 15) : column_ & 15);
  if (column_repeat_ < character_zoom_ || column_ + 1 < d_) {
    move(direction_);
    if (column_repeat_ < character_zoom_) {
      ++column_repeat_;
    } else {
      column_repeat_ = 0;
      ++column_;
    }
    return;
  }
  column_ = 0;
  column_repeat_ = 0;
  turn_character_row();
  if (row_repeat_ < character_zoom_) {
    ++row_repeat_;
    return;
  }
  row_repeat_ = 0;
  if (step_++ >= dc_) {
    finish_figure();
  }
}

template <class Memory>
void Upd7220<Memory>::turn_character_row() {
  const bool slanted = (figure_type_ & 0x10) != 0;
  const int first = slanted ? 1 : 2;
  const int second = slanted ? 3 : 2;
  direction_ = (direction_ + (returning_ ? -second : first)) & 7;
  move(direction_);
  direction_ = (direction_ + (returning_ ? -first : second)) & 7;
  returning_ = !returning_;
}

// ---- state ----

template <class Memory>
void Upd7220<Memory>::sync_state(emu::StateArchive& archive) {
  archive.section("upd7220", 1, [&] {
    archive.sync("mode", timing_.mode);
    archive.sync("active_words", timing_.active_words);
    archive.sync("horizontal_sync", timing_.horizontal_sync);
    archive.sync("horizontal_front", timing_.horizontal_front);
    archive.sync("horizontal_back", timing_.horizontal_back);
    archive.sync("vertical_sync", timing_.vertical_sync);
    archive.sync("vertical_front", timing_.vertical_front);
    archive.sync("vertical_back", timing_.vertical_back);
    archive.sync("active_lines", timing_.active_lines);
    archive.sync("timing_changes", timing_changes_);
    archive.sync("clock", clock_);
    archive.sync("line_clock", line_clock_);
    archive.sync("vertical_blank", vertical_blank_);
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("fifo_head", fifo_head_);
    archive.sync("fifo_count", fifo_count_);
    archive.sync("reading", reading_);
    archive.sync("command", command_);
    archive.sync("parameter_count", parameter_count_);
    archive.sync_array("parameters", std::span(parameters_));
    archive.sync_array("parameter_ram", std::span(parameter_ram_));
    archive.sync("parameter_ram_at", parameter_ram_at_);
    archive.sync("display_enabled", display_enabled_);
    archive.sync("master", master_);
    archive.sync("pitch", pitch_);
    archive.sync("lines_per_row", lines_per_row_);
    archive.sync("display_zoom", display_zoom_);
    archive.sync("character_zoom", character_zoom_);
    archive.sync("cursor_displayed", cursor_displayed_);
    archive.sync("steady_cursor", steady_cursor_);
    archive.sync("blink_rate", blink_rate_);
    archive.sync("cursor_top", cursor_top_);
    archive.sync("cursor_bottom", cursor_bottom_);
    archive.sync_array("partitions", std::span(partitions_));
    archive.sync("partition", partition_);
    archive.sync("partition_lines", partition_lines_);
    archive.sync("row_address", row_address_);
    archive.sync("raster", raster_);
    archive.sync("image", image_);
    archive.sync("address", address_);
    archive.sync("mask", mask_);
    archive.sync("pattern", pattern_);
    archive.sync("operation", operation_);
    archive.sync("direction", direction_);
    archive.sync("figure_type", figure_type_);
    archive.sync("graphics_drawing", graphics_drawing_);
    archive.sync("dc", dc_);
    archive.sync("d", d_);
    archive.sync("d1", d1_);
    archive.sync("d2", d2_);
    archive.sync("dm", dm_);
    archive.sync("figure", figure_);
    archive.sync("word_mask", word_mask_);
    archive.sync("step", step_);
    archive.sync("error", error_);
    archive.sync("radius", radius_);
    archive.sync("octant", octant_);
    archive.sync("side", side_);
    archive.sync("side_step", side_step_);
    archive.sync("row_repeat", row_repeat_);
    archive.sync("column", column_);
    archive.sync("column_repeat", column_repeat_);
    archive.sync("returning", returning_);
  });
}

} // namespace vitrine::devices
