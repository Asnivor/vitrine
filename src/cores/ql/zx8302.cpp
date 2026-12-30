// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Sylvain Glaize
// Derived from: MAME @ db241df3f0 src/mame/sinclair/zx8302.cpp and zx8302.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/ql/zx8302.h"

#include <algorithm>

namespace vitrine::cores::ql {
namespace {

// The chip's registers, by A5, A1 and A0.
constexpr std::uint32_t kStatus = 0x20;
constexpr std::uint32_t kInterrupts = 0x21;
constexpr std::uint32_t kTrack1 = 0x22;
constexpr std::uint32_t kTrack2 = 0x23;
constexpr std::uint32_t kClockReset = 0x00;
constexpr std::uint32_t kClockStep = 0x01;
constexpr std::uint32_t kTransmitControl = 0x02;
constexpr std::uint32_t kLink = 0x03;

constexpr int kMicrodriveMode = 0x10;
constexpr std::uint8_t kGapMask = 0x20;
constexpr std::uint8_t kTransmitMask = 0x80;

constexpr int kDriveBit = Zx8302::kClock / devices::MicrodriveChain::kBitRate;

// Edges of the clock at four times the baud rate, a second.
int baud_edges(std::uint8_t control) {
  const int rate = control & 7;
  return 2 * 4 * (rate == 7 ? 75 : 19200 >> rate);
}

} // namespace

void Zx8302::reset() {
  pending_ = 0;
  masks_ = 0;
  transmit_control_ = 0;
  link_state_ = Link::Start;
  link_command_ = 1;
  link_busy_ = false;
  link_to_ipc_ = true;
  sync_ = Sync::Idle;
  receive_ready_ = false;
  gap_ = true;
  pair_bytes_ = 0;
  transmit_full_ = false;
  frame_bits_ = 0;
  line_ = {true, true};
  drives.reset();
}

std::uint8_t Zx8302::peek(std::uint32_t address) const {
  switch (address & 0x23) {
  case kStatus:
    return static_cast<std::uint8_t>((transmit_full_ ? 0x02 : 0) | (receive_ready_ ? 0x04 : 0) | (gap_ ? 0x08 : 0) |
                                     (dtr1_ ? 0 : 0x10) | (cts2_ ? 0 : 0x20) | (link_busy_ ? 0x40 : 0) |
                                     (link_read_ ? 0x80 : 0));
  case kInterrupts:
    return pending_;
  case kTrack1:
    return track_[0];
  case kTrack2:
    return track_[1];
  default:
    return static_cast<std::uint8_t>(seconds_ >> (8 * (3 - (address & 3))));
  }
}

std::uint8_t Zx8302::read(std::uint32_t address) {
  const auto value = peek(address);
  if ((address & 0x23) == kTrack2) {
    receive_ready_ = false; // the second track's byte frees the buffer
  }
  return value;
}

void Zx8302::write(std::uint32_t address, std::uint8_t value) {
  switch (address & 0x23) {
  case kClockReset:
    seconds_ = 0;
    second_phase_ = 0;
    break;
  case kClockStep:
    // Bits 1-4, low, each step one byte of the counter, the lowest first: how QDOS sets it.
    for (int byte = 0; byte < 4; ++byte) {
      if ((value & (2 << byte)) == 0) {
        seconds_ += std::uint32_t{1} << (8 * byte);
      }
    }
    break;
  case kTransmitControl:
    transmit_control_ = value;
    break;
  case kLink:
    // Start bit, data bit and stop bits, sent as the 8049 clocks them.
    link_command_ = value;
    link_to_ipc_ = (value & 1) != 0;
    link_busy_ = true;
    link_state_ = Link::Data;
    break;
  case kStatus:
    write_drive_control(value);
    break;
  case kInterrupts:
    acknowledge(value);
    break;
  case kTrack1:
    transmit(value);
    break;
  default:
    break;
  }
}

void Zx8302::link_pulse() {
  if (link_state_ == Link::Data) {
    link_to_ipc_ = (link_command_ & 2) != 0;
    link_state_ = Link::Stop;
  } else if (link_state_ == Link::Stop) {
    link_to_ipc_ = (link_command_ & 4) != 0;
    link_busy_ = false;
  }
  link_read_ = link_from_ipc_;
}

void Zx8302::write_drive_control(std::uint8_t value) {
  drives.set_select_data((value & 1) != 0);
  drives.set_select_clock((value & 2) != 0);
  drives.set_write((value & 4) != 0);
  drives.set_erase((value & 8) != 0);
  if ((value & 2) != 0) {
    // The select clock also starts the search for the preamble's end.
    receive_ready_ = false;
    sync_ = Sync::Search;
    shifted_ = 0;
    shift_ = {};
  }
  if ((value & 4) == 0) {
    pair_bytes_ = 0;
    if (mode() == kMicrodriveMode) {
      transmit_full_ = false;
    }
  }
}

void Zx8302::acknowledge(std::uint8_t value) {
  masks_ = value & 0xe0;
  pending_ &= static_cast<std::uint8_t>(~(value & 0x1f));
  // The gap is a level: it interrupts again for as long as it lasts, which Minerva relies on.
  if ((masks_ & kGapMask) != 0 && gap_) {
    raise(kGapInterrupt);
  }
}

void Zx8302::transmit(std::uint8_t value) {
  if (mode() == kMicrodriveMode) {
    if (pair_bytes_ < 2) {
      pair_[static_cast<std::size_t>(pair_bytes_++)] = value;
    }
    transmit_full_ = pair_bytes_ == 2;
    return;
  }
  transmit_data_ = value;
  transmit_full_ = true;
}

std::uint16_t Zx8302::take_pair() {
  if (pair_bytes_ < 2) {
    return 0;
  }
  pair_bytes_ = 0;
  transmit_full_ = false;
  return static_cast<std::uint16_t>(pair_[0] << 8 | pair_[1]);
}

void Zx8302::run() {
  const int cycles = elapsed_;
  elapsed_ = 0;

  second_phase_ += cycles;
  if (second_phase_ >= kClock) {
    second_phase_ -= kClock;
    ++seconds_;
  }
  drive_phase_ += cycles;
  while (drive_phase_ >= kDriveBit) {
    drive_phase_ -= kDriveBit;
    drive_bit();
  }
  baud_phase_ += cycles * baud_edges(transmit_control_);
  while (baud_phase_ >= kClock) {
    baud_phase_ -= kClock;
    baud_edge();
  }
  const int edges = baud_edges(transmit_control_);
  until_event_ = std::min(kDriveBit - drive_phase_, (kClock - baud_phase_ + edges - 1) / edges);
}

void Zx8302::drive_bit() {
  const auto bit = drives.tick(drives.wants_pair() ? take_pair() : std::uint16_t{0});
  if (bit.gap != gap_) {
    gap_ = bit.gap;
    if (gap_ && (masks_ & kGapMask) != 0) {
      raise(kGapInterrupt);
    }
  }
  if (bit.gap) {
    return;
  }
  shift_[0] = static_cast<std::uint8_t>(shift_[0] << 1 | (bit.left ? 1 : 0));
  shift_[1] = static_cast<std::uint8_t>(shift_[1] << 1 | (bit.right ? 1 : 0));
  if (sync_ == Sync::Search) {
    // The preamble ends with a byte of ones on both tracks, which the chip keeps to itself.
    if (shift_[0] == 0xff && shift_[1] == 0xff) {
      sync_ = Sync::Deliver;
      shifted_ = 0;
    }
  } else if (sync_ == Sync::Deliver && ++shifted_ == 8) {
    shifted_ = 0;
    track_ = shift_;
    receive_ready_ = true;
  }
}

void Zx8302::baud_edge() {
  baud_x4_ = !baud_x4_;
  if (++baud_edges_ < 8) {
    return;
  }
  baud_edges_ = 0;
  if (mode() == kMicrodriveMode) {
    return;
  }
  if (frame_bits_ == 0 && transmit_full_) {
    frame_ = transmit_data_ << 1 | 0x600; // a start bit, the byte and two stop bits
    frame_bits_ = 11;
    transmit_full_ = false;
    if ((masks_ & kTransmitMask) != 0) {
      raise(kTransmitInterrupt);
    }
  }
  if (frame_bits_ > 0) {
    const int port = mode() >> 3;
    if (port < 2) {
      line_[static_cast<std::size_t>(port)] = (frame_ & 1) != 0;
    }
    frame_ >>= 1;
    --frame_bits_;
  }
}

void Zx8302::sync_state(emu::StateArchive& archive) {
  archive.section("ZX8302", 1, [&] {
    archive.sync("Pending", pending_);
    archive.sync("Masks", masks_);
    archive.sync("Seconds", seconds_);
    archive.sync("SecondPhase", second_phase_);
    archive.sync("TransmitControl", transmit_control_);
    archive.sync("LinkState", link_state_);
    archive.sync("LinkCommand", link_command_);
    archive.sync("LinkBusy", link_busy_);
    archive.sync("LinkToIpc", link_to_ipc_);
    archive.sync("LinkFromIpc", link_from_ipc_);
    archive.sync("LinkRead", link_read_);
    archive.sync_array("Track", std::span(track_));
    archive.sync_array("Shift", std::span(shift_));
    archive.sync("Shifted", shifted_);
    archive.sync("Sync", sync_);
    archive.sync("Gap", gap_);
    archive.sync("ReceiveReady", receive_ready_);
    archive.sync_array("Pair", std::span(pair_));
    archive.sync("PairBytes", pair_bytes_);
    archive.sync("TransmitFull", transmit_full_);
    archive.sync("TransmitData", transmit_data_);
    archive.sync("Frame", frame_);
    archive.sync("FrameBits", frame_bits_);
    archive.sync("Line1", line_[0]);
    archive.sync("Line2", line_[1]);
    archive.sync("BaudPhase", baud_phase_);
    archive.sync("BaudEdges", baud_edges_);
    archive.sync("BaudX4", baud_x4_);
    archive.sync("Dtr1", dtr1_);
    archive.sync("Cts2", cts2_);
    archive.sync("Elapsed", elapsed_);
    archive.sync("UntilEvent", until_event_);
    archive.sync("DrivePhase", drive_phase_);
    drives.sync_state(archive);
  });
}

} // namespace vitrine::cores::ql
