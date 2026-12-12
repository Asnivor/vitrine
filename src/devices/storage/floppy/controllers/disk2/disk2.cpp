// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/disk2/disk2.h"

#include <algorithm>

namespace vitrine::devices {

void Disk2::reset() {
  selected_ = clock_ = spin_down_ = hold_ = write_bits_ = 0;
  motor_ = q6_ = q7_ = false;
  shift_ = latch_ = write_ = mode_ = 0;
  for (auto& drive : drives_)
    drive.phases = 0;
}

void Disk2::mount(unsigned index, apple_disk::Image* image) { drives_[index].image = image; }

bool Disk2::protected_disk() const {
  const auto* image = drives_[selected_].image;
  return image == nullptr || image->write_protected();
}

std::uint8_t Disk2::peek(unsigned port, std::uint8_t floating) const {
  if (port & 1)
    return floating;
  if (!q7_ && q6_) {
    const unsigned status = protected_disk() ? 0x80 : 0;
    return static_cast<std::uint8_t>(status | (iwm_ ? mode_ | (motor(selected_) ? 0x20 : 0) : 0));
  }
  if (iwm_ && q7_ && !q6_)
    return write_bits_ == 0 ? 0xc0 : 0x80;
  return hold_ != 0 ? latch_ : shift_;
}

std::uint8_t Disk2::access(unsigned port, std::uint8_t floating, bool writing, std::uint8_t data) {
  if (port < 8) {
    phase(port >> 1, (port & 1) != 0);
  } else {
    switch (port) {
    case 8:
      if (motor_)
        spin_down_ = 14'318'182;
      motor_ = false;
      break;
    case 9:
      motor_ = true;
      spin_down_ = 0;
      break;
    case 10:
      selected_ = 0;
      break;
    case 11:
      selected_ = 1;
      break;
    case 12:
      q6_ = false;
      break;
    case 13:
      q6_ = true;
      break;
    case 14:
      if (q7_) {
        shift_ = latch_ = 0;
        hold_ = write_bits_ = 0;
      }
      q7_ = false;
      break;
    case 15:
      q7_ = true;
      break;
    default:
      break;
    }
  }
  if (q6_ && q7_ && writing) {
    if (iwm_ && !motor_) {
      mode_ = data & 0x1f;
    } else {
      write_ = data;
      write_bits_ = 8;
    }
  }
  const auto value = peek(port, floating);
  if (!writing && port == 12 && !q7_ && !q6_ && (value & 128))
    hold_ = 0;
  return value;
}

void Disk2::phase(unsigned index, bool on) {
  if (!motor(selected_))
    return;
  auto& drive = drives_[selected_];
  const unsigned mask = 1u << index;
  const unsigned previous = drive.phases;
  drive.phases = on ? previous | mask : previous & ~mask;
  if (previous == drive.phases)
    return;
  for (unsigned phase = 0; phase < 4; ++phase) {
    const unsigned single = 1u << phase;
    const unsigned pair = single | (1u << ((phase + 1) & 3));
    if (drive.phases != single && drive.phases != pair)
      continue;
    const int target = static_cast<int>(phase * 2 + (drive.phases == pair));
    const int head = static_cast<int>(drive.quarter_track);
    const int delta = ((target - head + 4) & 7) - 4;
    if (delta == 0 || delta < -2 || delta > 2)
      return;
    const auto next = std::clamp(head + delta, 0, 159);
    if (next == head)
      ++drive.bumps;
    ++drive.steps;
    drive.quarter_track = static_cast<unsigned>(next);
    return;
  }
}

void Disk2::tick(unsigned master_clocks, unsigned cpu_cycles) {
  if (!motor(selected_))
    return;
  spin_down_ -= std::min(spin_down_, master_clocks);
  hold_ -= std::min(hold_, master_clocks);
  const auto* image = drives_[selected_].image;
  // Sector and NIB images have no recorded timing. Their cells track the controller's
  // write clock, four CPU cycles per bit. WOZ stores a physical cell time in 125 ns units.
  const bool recorded = image && image->has_recorded_timing();
  const unsigned threshold = 315 * (recorded ? image->bit_time() : 32);
  clock_ += recorded ? master_clocks * 176 : cpu_cycles * 2520;
  while (clock_ >= threshold) {
    clock_ -= threshold;
    bit_cell();
  }
}

void Disk2::bit_cell() {
  auto& drive = drives_[selected_];
  const auto* track = drive.image ? drive.image->track(drive.quarter_track) : nullptr;
  if (track == nullptr) {
    shift_ = latch_ = 0;
    hold_ = 0;
    return;
  }
  if (track->cells != drive.track_length) {
    drive.cell =
        drive.track_length != 0
            ? static_cast<std::uint32_t>(static_cast<std::uint64_t>(drive.cell) * track->cells / drive.track_length)
            : 0;
    drive.track_length = track->cells;
  }
  const auto position = drive.cell;
  if (++drive.cell == track->cells)
    drive.cell = 0;

  // Q7/Q6 select the four documented sequencer modes. In read mode the data
  // shift register synchronises on its high bit. The completed nibble remains
  // visible across the first part of the next byte while the input shifts on.
  if (!q7_ && !q6_) {
    shift_ = static_cast<std::uint8_t>((shift_ << 1) | static_cast<unsigned>(track->bit(position)));
    if (shift_ & 128) {
      latch_ = shift_;
      hold_ = 100;
      shift_ = 0;
    }
  } else if (!q7_) {
    shift_ = latch_ = 0;
    hold_ = 0;
  } else {
    drive.image->write(drive.quarter_track, position, (write_ & 128) != 0);
    if (write_bits_ != 0) {
      --write_bits_;
      write_ = static_cast<std::uint8_t>(write_ << 1);
    }
  }
}

void Disk2::sync_state(emu::StateArchive& archive) {
  archive.section("DiskII", 1, [&] {
    archive.sync("Selected", selected_);
    archive.sync("CellClock", clock_);
    archive.sync("Motor", motor_);
    archive.sync("SpinDown", spin_down_);
    archive.sync("ReadHold", hold_);
    archive.sync("Q6", q6_);
    archive.sync("Q7", q7_);
    archive.sync("Shift", shift_);
    archive.sync("Latch", latch_);
    archive.sync("Write", write_);
    archive.sync("Mode", mode_);
    archive.sync("WriteBits", write_bits_);
    for (auto& d : drives_) {
      archive.sync("Head", d.quarter_track);
      archive.sync("Phases", d.phases);
      archive.sync("Position", d.cell);
      archive.sync("TrackLength", d.track_length);
      archive.sync("Steps", d.steps);
      archive.sync("Bumps", d.bumps);
      if (archive.is_reading() && (d.quarter_track > 159 || (d.track_length && d.cell >= d.track_length))) {
        throw emu::StateError("Disk II head or rotational position out of range");
      }
    }
    if (archive.is_reading() && selected_ >= drives_.size()) {
      throw emu::StateError("Disk II drive index out of range");
    }
  });
}

} // namespace vitrine::devices
