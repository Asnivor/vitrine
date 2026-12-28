// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: apple2js @ ee0aed25f7 js/cards/drivers/WozDiskDriver.ts
// (MIT, Copyright (c) 2010-2021 Will Scullin and contributors)

#include "devices/storage/floppy/controllers/disk2/disk2.h"

#include <algorithm>

namespace vitrine::devices {

void Disk2::set_sequencer(std::span<const std::uint8_t, 256> prom) {
  std::copy(prom.begin(), prom.end(), prom_.begin());
  has_prom_ = true;
}

void Disk2::reset() {
  selected_ = clock_ = spin_down_ = hold_ = write_bits_ = 0;
  motor_ = q6_ = q7_ = false;
  shift_ = latch_ = write_ = mode_ = 0;
  lss_state_ = 2;
  lss_data_ = bus_ = 0;
  zero_run_ = 0;
  random_ = kRandomSeed;
  pulse_ = write_level_ = false;
  for (auto& drive : drives_)
    drive.phases = 0;
}

void Disk2::mount(unsigned index, apple_disk::Image* image) { drives_[index].image = image; }

std::uint32_t Disk2::random() {
  random_ ^= random_ << 13;
  random_ ^= random_ >> 17;
  random_ ^= random_ << 5;
  return random_;
}

bool Disk2::protected_disk() const {
  const auto* image = drives_[selected_].image;
  return image == nullptr || image->write_protected();
}

std::uint8_t Disk2::peek(unsigned port, std::uint8_t floating) const {
  if (port & 1)
    return floating;
  if (lss())
    return lss_data_;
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
      // Q6H is also the data register's load line in write mode: the write strobe loads it at once
      // rather than waiting for the sequencer to reach a LOAD command.
      if (writing && q7_ && lss())
        lss_data_ = data;
      break;
    case 14:
      if (q7_ && !lss()) {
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
  // Every access puts the CPU's data bus on the card's bus, which a LOAD command reads. A read leaves
  // it alone, so it keeps the last value written.
  if (writing) {
    bus_ = data;
    if (q6_ && q7_) {
      if (iwm_ && !motor_) {
        mode_ = data & 0x1f;
      } else if (!lss()) {
        write_ = data;
        write_bits_ = 8;
      }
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
  if (!motor(selected_)) {
    // The sequencer's clock comes from the card, not the drive, so it keeps running with the motor off.
    if (lss())
      lss_clock(cpu_cycles);
    return;
  }
  spin_down_ -= std::min(spin_down_, master_clocks);
  hold_ -= std::min(hold_, master_clocks);
  const auto* image = drives_[selected_].image;
  // Sector and NIB images have no recorded timing: four CPU cycles per cell, the card's write clock,
  // which is exactly eight sequencer ticks. WOZ stores a physical cell time in 125 ns units.
  const bool recorded = image && image->has_recorded_timing();
  const unsigned threshold = 315 * (recorded ? image->bit_time() : 32);
  clock_ += recorded ? master_clocks * 176 : cpu_cycles * 2520;
  while (clock_ >= threshold) {
    clock_ -= threshold;
    if (lss())
      lss_cell();
    else
      bit_cell();
  }
  if (lss())
    lss_clock(cpu_cycles);
}

void Disk2::lss_clock(unsigned cpu_cycles) {
  // The sequencer is clocked by the bus's Q3: two ticks every CPU cycle, about 2.045 MHz. The scanline's
  // long cycle stretches Q3 with it, so it carries two ticks as well (Sather, Understanding the Apple II,
  // chapter 9); a written byte, RWTS's 32 cycles, is exactly eight bit periods.
  for (unsigned i = 0; i < cpu_cycles * 2; ++i)
    lss_tick();
}

void Disk2::lss_tick() {
  const unsigned index = (static_cast<unsigned>(lss_state_) << 4) | (q7_ ? 8u : 0u) | (q6_ ? 4u : 0u) |
                         (static_cast<unsigned>(lss_data_ >> 7) << 1) | (pulse_ ? 0u : 1u);
  pulse_ = false;
  const std::uint8_t command = prom_[index];
  switch (command & 15) {
  case 8: // NOP
  case 12: // NOP
  case 14: // not in the 16-sector PROM's table; no effect, as apple2js has it
    break;
  case 9: // SL0
    lss_data_ = static_cast<std::uint8_t>(lss_data_ << 1);
    break;
  case 10: // SR, with the write-protect tab shifted in
    lss_data_ = static_cast<std::uint8_t>((lss_data_ >> 1) | (protected_disk() ? 0x80 : 0));
    break;
  case 11: // LOAD
  case 15: // LOAD
    lss_data_ = bus_;
    break;
  case 13: // SL1
    lss_data_ = static_cast<std::uint8_t>((lss_data_ << 1) | 1);
    break;
  default: // 0-7: CLR
    lss_data_ = 0;
    break;
  }
  lss_state_ = command >> 4;
}

void Disk2::lss_cell() {
  auto& drive = drives_[selected_];
  const auto* track = drive.image ? drive.image->track(drive.quarter_track) : nullptr;
  if (track == nullptr) {
    pulse_ = false;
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

  // A cell holding a 1 is a flux transition, which presents one pulse to the sequencer. After two zero
  // cells the MC3470 read amplifier can no longer find the clock, so it delivers noise.
  bool pulse = track->bit(position);
  if (pulse) {
    zero_run_ = 0;
  } else {
    zero_run_ = std::min(zero_run_ + 1, 3u);
    if (zero_run_ > 2 && ((random() >> 16) & 1) != 0)
      pulse = true;
  }
  pulse_ = pulse;

  // In write mode the sequencer's state bit 3 drives the head: a change of level records a transition.
  if (q7_) {
    const bool level = (lss_state_ & 8) != 0;
    if (!protected_disk())
      drive.image->write(drive.quarter_track, position, level != write_level_);
    write_level_ = level;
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
  archive.section("DiskII", 2, [&] {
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
    archive.sync("LssState", lss_state_);
    archive.sync("LssData", lss_data_);
    archive.sync("Bus", bus_);
    archive.sync("Pulse", pulse_);
    archive.sync("ZeroRun", zero_run_);
    archive.sync("Random", random_);
    archive.sync("WriteLevel", write_level_);
    for (auto& d : fitted()) {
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
    if (archive.is_reading() && selected_ >= drive_count_) {
      throw emu::StateError("Disk II drive index out of range");
    }
    if (archive.is_reading() &&
        (lss_state_ > 15 || zero_run_ > 3 || random_ == 0)) {
      throw emu::StateError("Disk II sequencer state out of range");
    }
  });
}

} // namespace vitrine::devices
