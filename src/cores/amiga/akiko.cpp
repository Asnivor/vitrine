// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Minimig-AGA (MiSTer) @ cae1196083
//               rtl/akiko.v (GPL-3.0-or-later, Copyright 2021 Alexey Melnikov, 2026 CD32
// native-mode extensions); Main_MiSTer support/minimig/akiko_cd32.cpp (GPL-3.0-or-later); MAME
// src/mame/amiga/akiko.cpp (BSD-3-Clause, Mariusz Wojcieszek) for the chunky-to-planar converter. See akiko.h.

#include "cores/amiga/akiko.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace vitrine::cores::amiga {

namespace {

using devices::optical::kRawSectorBytes;

// the interrupt bits (akiko.v)
constexpr std::uint32_t kIntSubcode = 0x80000000u;
constexpr std::uint32_t kIntDriveXmit = 0x40000000u; // the drive can take another command byte
constexpr std::uint32_t kIntDriveRecv = 0x20000000u; // an answer is waiting
constexpr std::uint32_t kIntRxDmaDone = 0x10000000u; // the receive ring reached its compare index
constexpr std::uint32_t kIntTxDmaDone = 0x08000000u; // the transmit ring reached its compare index
constexpr std::uint32_t kIntPbx = 0x04000000u;       // a sector buffer was filled
constexpr std::uint32_t kIntOverflow = 0x02000000u;
// the flags (configuration) register
constexpr std::uint32_t kFlagTxd = 1u << 30;    // commands go out by DMA from the transmit ring
constexpr std::uint32_t kFlagRxd = 1u << 29;    // answers come in by DMA to the receive ring
constexpr std::uint32_t kFlagPbx = 1u << 27;    // sectors are delivered to the buffers asked for
constexpr std::uint32_t kFlagEnable = 1u << 26; // the data transfer is on

constexpr std::int64_t kSectorNs = 13'333'333;      // a sector at single speed
constexpr std::int64_t kTurnaroundNs = 1'000'000;   // the drive's pause before a complete command
constexpr std::int64_t kTocPacketNs = 1'666'667;    // between TOC packets while the lead-in is read
constexpr int kTocRepeat = 3;                       // each TOC point is read three times
constexpr std::int64_t kSpinColdNs = 8'800'000'000; // spin-up from rest, the first time
constexpr std::int64_t kSpinWarmNs = 3'500'000'000; // and after a disc change
constexpr std::int64_t kPlayNotifyNs = 640'000;     // a play's first notice

// The bytes a command takes, its checksum included, by its opcode (akiko.v's expected_total_len).
constexpr std::array<int, 16> kCommandBytes = {2, 3, 2, 2, 13, 3, 2, 2, 5, 2, 3, 1, 1, 1, 1, 1};

constexpr char kFirmware[] = "CHINON  O-658-2 24";

std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(((value / 10) << 4) | (value % 10)); }
int from_bcd(std::uint8_t value) { return (value >> 4) * 10 + (value & 0x0F); }

void put_msf(std::uint8_t* out, std::int32_t lba) {
  const std::int32_t frames = lba + devices::optical::kLeadInFrames;
  out[0] = to_bcd(frames / 75 / 60);
  out[1] = to_bcd(frames / 75 % 60);
  out[2] = to_bcd(frames % 75);
}

int highest_bit(std::uint16_t mask) {
  int bit = 0;
  for (int i = 0; i < 16; ++i) {
    if ((mask & (1u << i)) != 0) {
      bit = i;
    }
  }
  return bit;
}

} // namespace

Akiko::Akiko(Bus bus, std::int64_t line_ns) : bus_(bus), line_ns_(line_ns) { reset(); }

void Akiko::reset() {
  intreq_ = kIntSubcode;
  intena_ = 0;
  address_data_ = address_misc_ = flags_ = 0;
  pbx_ = 0;
  subcode_offset_ = 0;
  tx_index_ = rx_index_ = tx_compare_ = rx_compare_ = 0;
  tx_fifo_.clear();
  command_length_ = 0;
  turnaround_ns_ = 0;
  waiting_reply_ = false;
  result_length_ = result_offset_ = 0;
  result_held_ = false;
  sector_counter_ = 0;
  sector_tick_ns_ = 0;
  sector_owed_ = false;
  initialized_ = 0;
  playing_ = paused_ = false;
  led_ = 0;
  data_base_ = data_end_ = -1;
  seek_wait_ns_ = 0;
  toc_push_ = -1;
  toc_wait_ns_ = 0;
  toc_tail_ = false;
  hold_ns_ = 0;
  media_push_ = 0;
  audio_timeout_ = 0;
  cdda_next_ = cdda_end_ = -1;
  audio_.clear();
  audio_phase_ = 0;
  c2p_in_ = {};
  c2p_out_ = {};
  c2p_in_index_ = c2p_out_index_ = 0;
  nvram_io_ = nvram_dir_ = 0;
  scl_ = sda_ = sda_in_ = true;
  i2c_state_ = 0;
}

void Akiko::insert(std::shared_ptr<const devices::optical::CdImage> disc) {
  disc_ = std::move(disc);
  build_toc();
  playing_ = false;
  cdda_next_ = -1;
  data_base_ = -1;
  // the drive tells the program, and spins the new disc up before its TOC can be read
  media_push_ = present() ? 1 : 2;
}

// The TOC as the drive reads it from the lead-in: the first and last track (A0, A1) and the lead-out (A2), then each
// track's start; the control (4 for data) in the high nibble, the ADR (1) in the low.
void Akiko::build_toc() {
  toc_.clear();
  if (!disc_ || disc_->tracks().empty()) {
    return;
  }
  const auto& tracks = disc_->tracks();
  const auto control = [](const devices::optical::CdTrack& track) {
    return static_cast<std::uint8_t>(track.kind == devices::optical::TrackKind::Audio ? 0x00 : 0x04);
  };
  const auto entry = [&](int point, std::uint8_t ctrl, std::int32_t value, bool track_number) {
    std::array<std::uint8_t, 13> d{};
    d[1] = static_cast<std::uint8_t>(0x01 | (ctrl << 4));
    d[3] = point < 100 ? to_bcd(point) : static_cast<std::uint8_t>(point);
    if (track_number) {
      d[8] = to_bcd(value);
    } else {
      put_msf(&d[8], value);
    }
    toc_.push_back(d);
  };
  const std::uint8_t first = control(tracks.front());
  entry(0xA0, first, tracks.front().number, true);
  entry(0xA1, first, tracks.back().number, true);
  entry(0xA2, first, disc_->leadout(), false);
  for (const auto& track : tracks) {
    entry(track.number, control(track), track.start, false);
  }
}

// ---- registers ----

std::uint16_t Akiko::read16(std::uint32_t address) {
  const std::uint32_t at = address & 0x3E;
  switch (at) {
  case 0x00:
    return 0x0000;
  case 0x02:
    return 0xCAFE;
  case 0x04:
    return static_cast<std::uint16_t>(intreq_ >> 16);
  case 0x06:
    return static_cast<std::uint16_t>(intreq_);
  case 0x08:
  case 0x0C:
    return static_cast<std::uint16_t>(intena_ >> 16);
  case 0x0A:
  case 0x0E:
    return static_cast<std::uint16_t>(intena_);
  case 0x10:
  case 0x14:
  case 0x18:
  case 0x1C:
    run_rings();
    return static_cast<std::uint16_t>((subcode_offset_ << 8) | tx_index_);
  case 0x12:
  case 0x16:
  case 0x1A:
  case 0x1E:
    run_rings();
    return static_cast<std::uint16_t>(rx_index_ << 8);
  case 0x20:
    return pbx_;
  case 0x24:
    return static_cast<std::uint16_t>(flags_ >> 16);
  case 0x26:
    return static_cast<std::uint16_t>(flags_);
  case 0x28: {
    // a byte of the answer, read by the program itself while the receive DMA is off
    if ((flags_ & kFlagRxd) == 0 && !result_held_ && result_offset_ < result_length_) {
      const std::uint8_t byte = result_[static_cast<std::size_t>(result_offset_++)];
      if (result_offset_ == result_length_) {
        result_length_ = result_offset_ = 0;
        intreq_ = (intreq_ & ~kIntDriveRecv) | kIntDriveXmit;
      }
      return static_cast<std::uint16_t>(byte << 8);
    }
    intreq_ &= ~kIntDriveRecv;
    return 0;
  }
  case 0x30: {
    const bool scl = (nvram_dir_ & 0x80) != 0 ? (nvram_io_ & 0x80) != 0 : true;
    const bool sda = ((nvram_dir_ & 0x40) != 0 ? (nvram_io_ & 0x40) != 0 : true) && sda_in_;
    return static_cast<std::uint16_t>((scl ? 0x8000 : 0) | (sda ? 0x4000 : 0));
  }
  case 0x32:
    return static_cast<std::uint16_t>(nvram_dir_ << 8);
  case 0x38: {
    // the converter: a long read in two halves, the eight planar longs in turn
    if (c2p_out_index_ == 0) {
      c2p_convert();
    }
    c2p_in_index_ = 0;
    const std::uint32_t value = c2p_out_[static_cast<std::size_t>(c2p_out_index_)];
    c2p_out_index_ = (c2p_out_index_ + 1) & 7;
    c2p_read_low_ = static_cast<std::uint16_t>(value);
    return static_cast<std::uint16_t>(value >> 16);
  }
  case 0x3A:
    return c2p_read_low_;
  default:
    return 0;
  }
}

std::uint8_t Akiko::read8(std::uint32_t address) {
  const std::uint16_t word = read16(address & ~1u);
  return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
}

void Akiko::write16(std::uint32_t address, std::uint16_t value) {
  const std::uint32_t at = address & 0x3E;
  if (at == 0x38 || at == 0x3A) {
    // the converter takes a long in two halves
    if (at == 0x38) {
      c2p_high_ = value;
    } else {
      c2p_in_[static_cast<std::size_t>(c2p_in_index_)] = (std::uint32_t{c2p_high_} << 16) | value;
      c2p_in_index_ = (c2p_in_index_ + 1) & 7;
      c2p_out_index_ = 0;
    }
    return;
  }
  write_byte(at, static_cast<std::uint8_t>(value >> 8));
  write_byte(at + 1, static_cast<std::uint8_t>(value));
  run_rings();
}

void Akiko::write8(std::uint32_t address, std::uint8_t value) {
  write_byte(address & 0x3F, value);
  run_rings();
}

void Akiko::write_byte(std::uint32_t at, std::uint8_t value) {
  const auto set_byte = [&](std::uint32_t& reg, int shift, std::uint32_t mask) {
    reg = ((reg & ~(0xFFu << shift)) | (std::uint32_t{value} << shift)) & mask;
  };
  switch (at) {
  case 0x08:
    set_byte(intena_, 24, 0xFF000000u);
    break;
  case 0x09:
    set_byte(intena_, 16, 0xFF000000u);
    break;
  case 0x0A:
    set_byte(intena_, 8, 0xFF000000u);
    break;
  case 0x0B:
    set_byte(intena_, 0, 0xFF000000u);
    break;
  case 0x10:
    set_byte(address_data_, 24, 0x00FFF000u);
    break;
  case 0x11:
    set_byte(address_data_, 16, 0x00FFF000u);
    break;
  case 0x12:
    set_byte(address_data_, 8, 0x00FFF000u);
    break;
  case 0x13:
    set_byte(address_data_, 0, 0x00FFF000u);
    break;
  case 0x14:
    set_byte(address_misc_, 24, 0x00FFFC00u);
    break;
  case 0x15:
    set_byte(address_misc_, 16, 0x00FFFC00u);
    break;
  case 0x16:
    set_byte(address_misc_, 8, 0x00FFFC00u);
    break;
  case 0x17:
    set_byte(address_misc_, 0, 0x00FFFC00u);
    break;
  case 0x18:
    intreq_ &= ~kIntSubcode;
    break;
  case 0x1D:
    tx_compare_ = value;
    intreq_ &= ~kIntTxDmaDone;
    break;
  case 0x1F:
    rx_compare_ = value;
    intreq_ &= ~kIntRxDmaDone;
    break;
  case 0x20:
  case 0x21:
    pbx_ = static_cast<std::uint16_t>(pbx_ | (at == 0x20 ? value << 8 : value));
    if ((flags_ & kFlagPbx) == 0) {
      pbx_ = 0;
    }
    intreq_ &= ~kIntPbx;
    break;
  case 0x24:
  case 0x25: {
    const std::uint32_t old = flags_;
    set_byte(flags_, at == 0x24 ? 24 : 16, 0xFF800000u);
    if ((flags_ & kFlagEnable) != 0 && (old & kFlagEnable) == 0) {
      // the data transfer starts afresh
      intreq_ &= ~kIntOverflow;
      sector_counter_ = 0;
      sector_owed_ = false;
    }
    if ((flags_ & kFlagPbx) == 0) {
      pbx_ = 0;
    }
    break;
  }
  case 0x28:
    // a command byte written by the program itself while the transmit DMA is off
    if ((flags_ & kFlagTxd) == 0 && tx_fifo_.size() < 1024) {
      intreq_ &= ~kIntDriveXmit;
      tx_fifo_.push_back(value);
    }
    break;
  case 0x30:
    nvram_io_ = value;
    i2c_update();
    break;
  case 0x32:
    nvram_dir_ = value;
    i2c_update();
    break;
  default:
    break;
  }
}

// Eight longs of chunky pixels (four bytes each) as eight longs of bitplanes: plane p's long holds bit p of all 32.
void Akiko::c2p_convert() {
  c2p_out_ = {};
  for (int i = 0; i < 8 * 32; ++i) {
    if ((c2p_in_[static_cast<std::size_t>(7 - (i >> 5))] & (1u << (i & 31))) != 0) {
      c2p_out_[static_cast<std::size_t>(i & 7)] |= 1u << (i >> 3);
    }
  }
}

// ---- the command and answer rings ----

void Akiko::run_rings() {
  // commands out: the transmit ring up to its compare index, while the data transfer is off
  while ((flags_ & kFlagTxd) != 0 && (flags_ & kFlagEnable) == 0 && tx_index_ != tx_compare_ &&
         tx_fifo_.size() < 1024) {
    tx_fifo_.push_back(mem8((address_misc_ | 0x200) + tx_index_));
    ++tx_index_;
    if (tx_index_ == tx_compare_) {
      intreq_ |= kIntTxDmaDone;
    }
  }
  // the drive gathers a command, a byte at a time, while it isn't answering one
  const auto complete = [&] {
    return command_length_ != 0 &&
           (command_length_ >= kCommandBytes[static_cast<std::size_t>(command_[0] & 0x0F)] || command_length_ == 32);
  };
  while (!complete() && !waiting_reply_ && rx_idle() && !tx_fifo_.empty()) {
    command_[static_cast<std::size_t>(command_length_++)] = tx_fifo_.front();
    tx_fifo_.erase(tx_fifo_.begin());
    if (complete()) {
      turnaround_ns_ = kTurnaroundNs;
    }
  }
  // an answer held back goes once the program has seen its command go out
  const bool txdone_wait = (intreq_ & intena_ & kIntTxDmaDone) != 0;
  if (result_held_ && !txdone_wait) {
    result_held_ = false;
    intreq_ |= kIntDriveRecv;
  }
  // answers in: the receive ring up to its compare index
  while ((flags_ & kFlagRxd) != 0 && !result_held_ && result_length_ != 0 && rx_index_ != rx_compare_) {
    mem8(address_misc_ + rx_index_, result_[static_cast<std::size_t>(result_offset_++)]);
    ++rx_index_;
    if (result_offset_ == result_length_) {
      result_length_ = result_offset_ = 0;
      intreq_ = (intreq_ & ~kIntDriveRecv) | kIntDriveXmit;
      if (rx_index_ == rx_compare_) {
        intreq_ |= kIntRxDmaDone;
      }
      break;
    }
    if (rx_index_ == rx_compare_) {
      intreq_ |= kIntRxDmaDone;
    }
  }
}

void Akiko::answer(std::span<const std::uint8_t> payload) {
  if (!rx_idle() || payload.empty()) {
    return; // the drive's answer is lost while one is still waiting
  }
  std::uint8_t sum = 0;
  std::size_t n = 0;
  for (const std::uint8_t byte : payload) {
    result_[n++] = byte;
    sum = static_cast<std::uint8_t>(sum + byte);
  }
  result_[n++] = static_cast<std::uint8_t>(0xFF - sum);
  result_length_ = static_cast<int>(n);
  result_offset_ = 0;
  waiting_reply_ = false;
  if ((intreq_ & intena_ & kIntTxDmaDone) != 0) {
    result_held_ = true;
  } else {
    intreq_ |= kIntDriveRecv;
  }
}

void Akiko::play_notify(int status) {
  const std::array<std::uint8_t, 2> r{0x04, static_cast<std::uint8_t>((status < 0    ? 0x80
                                                                       : status == 0 ? 0x0A
                                                                                     : 0x00) |
                                                                      (door_ ? 1 : 0))};
  answer(r);
}

void Akiko::push_toc_entry() {
  std::array<std::uint8_t, 15> r{};
  r[0] = 0x06;
  if (toc_.empty()) {
    r[1] = static_cast<std::uint8_t>(0x80 | (door_ ? 1 : 0));
    answer(r);
    toc_push_ = -1;
    toc_tail_ = true;
    return;
  }
  // the tracks' points first, then A0, A1 and A2, each read three times, at the lead-in's place (99 minutes on)
  const int points = static_cast<int>(toc_.size());
  const int point = toc_push_ / kTocRepeat;
  const int tracks = points - 3;
  const int index = point < tracks ? point + 3 : point - tracks;
  r[1] = 0x0A;
  std::copy(toc_[static_cast<std::size_t>(index)].begin(), toc_[static_cast<std::size_t>(index)].end(), r.begin() + 2);
  r[6] = to_bcd(99);
  r[7] = to_bcd(24 + toc_push_ / 75);
  r[8] = to_bcd(toc_push_ % 75);
  answer(r);
  ++toc_push_;
  if (toc_push_ / kTocRepeat >= points) {
    toc_push_ = -1;
    toc_tail_ = true;
  }
}

// The drive's seek, by the distance in sectors: 19 to 102 sector times over its measured steps.
std::int64_t Akiko::seek_ns(std::int32_t lba) const {
  const std::int32_t distance = std::abs(head_ - lba);
  if (distance <= 2) {
    return kSectorNs / speed_;
  }
  static constexpr std::array<std::int32_t, 5> d{0, 1000, 10000, 100000, 200000};
  static constexpr std::array<std::int32_t, 5> f{19, 26, 44, 77, 102};
  std::int64_t frames = f[4];
  if (distance <= d[4]) {
    std::size_t i = 1;
    while (i < 4 && distance > d[i]) {
      ++i;
    }
    frames = f[i - 1] + std::int64_t{f[i] - f[i - 1]} * (distance - d[i - 1]) / (d[i] - d[i - 1]);
  }
  return frames * kSectorNs;
}

void Akiko::execute_command() {
  const std::array<std::uint8_t, 32> cmd = command_;
  const int length = command_length_;
  command_length_ = 0;
  const int op = cmd[0] & 0x0F;
  const std::uint8_t door = door_ ? 1 : 0;
  // the checksum: every byte, its own included, sums to 0xFF
  std::uint8_t sum = 0;
  for (int i = 0; i < length; ++i) {
    sum = static_cast<std::uint8_t>(sum + cmd[static_cast<std::size_t>(i)]);
  }
  const auto bad = [&](std::uint8_t error) {
    const std::array<std::uint8_t, 2> r{static_cast<std::uint8_t>((cmd[0] & 0xF0) | 5),
                                        static_cast<std::uint8_t>(error | door)};
    answer(r);
  };
  if (op > 0x0A) {
    bad(0x80);
    return;
  }
  if (length < kCommandBytes[static_cast<std::size_t>(op)] || sum != 0xFF) {
    bad(0x88);
    return;
  }
  switch (op) {
  case 0x00:
    answer(std::span(cmd.data(), 1));
    break;
  case 0x01: { // stop
    const std::array<std::uint8_t, 2> r{cmd[0], static_cast<std::uint8_t>(present() ? 0x00 : (0xF8 | door))};
    playing_ = paused_ = false;
    data_base_ = data_end_ = -1;
    cdda_next_ = cdda_end_ = -1;
    audio_timeout_ = 0;
    answer(r);
    break;
  }
  case 0x02:   // pause
  case 0x03: { // unpause
    std::array<std::uint8_t, 2> r{cmd[0], static_cast<std::uint8_t>(0xF8 | door)};
    if (present()) {
      r[1] = static_cast<std::uint8_t>((playing_ ? 0x08 : 0) | door);
      paused_ = op == 0x02;
    }
    if (op == 0x02) {
      toc_push_ = -1;
      toc_tail_ = false;
      audio_timeout_ = 0;
    }
    answer(r);
    break;
  }
  case 0x04: { // play, read or scan the TOC: the start and end (absolute MSF), then what to do
    std::array<std::uint8_t, 2> r{cmd[0], 0};
    if (playing_) {
      playing_ = false;
      cdda_next_ = cdda_end_ = -1;
    }
    paused_ = false;
    speed_ = (cmd[8] & 0x40) != 0 ? 2 : 1;
    if (!present()) {
      r[1] = 0x01;
      answer(r);
      break;
    }
    const std::int32_t start_frames = (from_bcd(cmd[1]) * 60 + from_bcd(cmd[2])) * 75 + from_bcd(cmd[3]);
    const bool lead_in = start_frames < devices::optical::kLeadInFrames;
    const std::int32_t start = start_frames - devices::optical::kLeadInFrames;
    const std::int32_t end =
        (from_bcd(cmd[4]) * 60 + from_bcd(cmd[5])) * 75 + from_bcd(cmd[6]) - devices::optical::kLeadInFrames;
    const bool data_read = (cmd[7] & 0x80) != 0;
    if (data_read || lead_in) {
      audio_timeout_ = 0;
    }
    if (data_read) {
      data_base_ = lead_in ? -1 : start;
      data_end_ = end;
      r[1] = 0x02;
      seek_wait_ns_ = seek_ns(start);
    } else if (lead_in) {
      // read the TOC from the lead-in: its packets follow
      data_base_ = -1;
      toc_push_ = 0;
      toc_wait_ns_ = 0;
      toc_tail_ = false;
      r[1] = 0x00;
    } else {
      data_base_ = -1;
      toc_push_ = -1;
      toc_tail_ = false;
      r[1] = 0x42;
      const auto* track = disc_->track_at(start);
      if (track != nullptr && track->kind == devices::optical::TrackKind::Audio && end > start) {
        playing_ = true;
        cdda_next_ = start;
        cdda_end_ = end;
        cdda_wait_ns_ = seek_ns(start);
        head_ = start;
        audio_timeout_ = 1;
        notify_wait_ns_ = kPlayNotifyNs;
      } else {
        audio_timeout_ = end <= start && track != nullptr ? -1 : -3;
      }
    }
    answer(r);
    break;
  }
  case 0x05: { // the LED
    if ((cmd[1] & 0x80) != 0) {
      led_ = cmd[1] & 0x01;
      const std::array<std::uint8_t, 2> r{cmd[0], led_};
      answer(r);
    }
    break;
  }
  case 0x06: { // the Q subcode where the drive is playing
    std::array<std::uint8_t, 15> r{};
    r[0] = cmd[0];
    if (present() && playing_) {
      const std::int32_t at = cdda_next_ >= 0 ? cdda_next_ : head_;
      const auto q = disc_->subcode_q(at);
      r[3] = static_cast<std::uint8_t>((q.control << 4) | 0x01);
      r[4] = to_bcd(q.track);
      r[5] = to_bcd(q.index);
      r[6] = to_bcd(q.relative.minute);
      r[7] = to_bcd(q.relative.second);
      r[8] = to_bcd(q.relative.frame);
      r[10] = to_bcd(q.absolute.minute);
      r[11] = to_bcd(q.absolute.second);
      r[12] = to_bcd(q.absolute.frame);
    }
    answer(r);
    break;
  }
  case 0x07: { // the drive's identity
    std::array<std::uint8_t, 20> r{};
    r[0] = cmd[0];
    r[1] = door;
    std::memcpy(&r[2], kFirmware, 18);
    initialized_ = 2;
    answer(r);
    break;
  }
  default:
    break; // 0x08-0x0A: taken without an answer
  }
}

// ---- the drive's time ----

void Akiko::deliver_sector() {
  const std::int32_t lba = data_base_ + sector_counter_;
  const bool at_end = data_end_ >= 0 && lba == data_end_;
  if (data_end_ >= 0 && lba > data_end_) {
    data_base_ = data_end_ = -1;
    return;
  }
  const std::int32_t read = at_end ? lba - 1 : lba;
  const auto* track = disc_->track_at(read);
  if (read < 0 || track == nullptr || track->kind == devices::optical::TrackKind::Audio) {
    if (at_end) {
      data_base_ = data_end_ = -1;
    }
    return;
  }
  std::array<std::uint8_t, kRawSectorBytes> raw{};
  disc_->read_raw(read, raw);
  // into the highest buffer asked for: its counter in byte 3, the sector after it, a zeroed area at 0xC00
  const int slot = highest_bit(pbx_);
  const std::uint32_t base = address_data_ + static_cast<std::uint32_t>(slot) * 0x1000;
  mem8(base + 0, 0);
  mem8(base + 1, 0);
  mem8(base + 2, 0);
  mem8(base + 3, static_cast<std::uint8_t>(sector_counter_ & 0x1F));
  for (std::uint32_t i = 4; i < kRawSectorBytes; ++i) {
    mem8(base + i, raw[i]);
  }
  for (std::uint32_t i = 0; i < 146; ++i) {
    mem8(base + 0xC00 + i, 0);
  }
  pbx_ = static_cast<std::uint16_t>(pbx_ & ~(1u << slot));
  intreq_ |= kIntPbx;
  ++sector_counter_;
  head_ = read;
  if (at_end) {
    data_base_ = data_end_ = -1;
  }
}

void Akiko::drive_tick() {
  const auto count_down = [&](std::int64_t& value) { value = std::max<std::int64_t>(0, value - line_ns_); };
  count_down(spin_wait_ns_);
  count_down(hold_ns_);
  count_down(turnaround_ns_);
  count_down(seek_wait_ns_);
  count_down(notify_wait_ns_);

  // the sectors of a data read, on the drive's pace into the buffers the program asked for
  sector_tick_ns_ += line_ns_;
  bool edge = false;
  if (sector_tick_ns_ >= kSectorNs / speed_) {
    sector_tick_ns_ -= kSectorNs / speed_;
    edge = true;
  }
  const bool armed = (flags_ & kFlagEnable) != 0 && (flags_ & kFlagPbx) != 0 && pbx_ != 0;
  if (armed && (edge || sector_owed_)) {
    if (data_base_ >= 0 && present() && spin_wait_ns_ == 0 && seek_wait_ns_ == 0) {
      deliver_sector();
      sector_owed_ = false;
    } else if (edge) {
      sector_owed_ = true;
    }
  }

  // CD audio at single speed
  if (playing_ && !paused_ && cdda_next_ >= 0 && present()) {
    cdda_wait_ns_ -= line_ns_;
    while (cdda_wait_ns_ <= 0 && cdda_next_ >= 0) {
      std::array<std::uint8_t, kRawSectorBytes> raw{};
      disc_->read_raw(cdda_next_, raw);
      for (std::size_t i = 0; i + 1 < raw.size(); i += 2) {
        audio_.push_back(static_cast<std::int16_t>(raw[i] | (raw[i + 1] << 8)));
      }
      head_ = cdda_next_++;
      cdda_wait_ns_ += kSectorNs;
      if (cdda_next_ >= cdda_end_) {
        cdda_next_ = -1;
        audio_timeout_ = -1; // the play has ended: a notice follows
      }
    }
  }

  // the drive's own answers, one at a time while the program has none waiting
  if (!rx_idle()) {
    return;
  }
  if (toc_tail_) {
    toc_tail_ = false;
    hold_ns_ = kTurnaroundNs;
  }
  if (initialized_ == 0) {
    if (present()) {
      const std::array<std::uint8_t, 2> r{0x0A, 0x83};
      answer(r);
      spin_wait_ns_ = spun_before_ ? kSpinWarmNs : kSpinColdNs;
      spun_before_ = true;
    }
    media_push_ = 0;
    initialized_ = 1;
    return;
  }
  if (media_push_ != 0) {
    const std::array<std::uint8_t, 2> r{0x0A, static_cast<std::uint8_t>(media_push_ == 1 ? 0x83 : 0x00)};
    answer(r);
    if (media_push_ == 1) {
      spin_wait_ns_ = spun_before_ ? kSpinWarmNs : kSpinColdNs;
      spun_before_ = true;
    }
    media_push_ = 0;
    return;
  }
  if (audio_timeout_ != 0 && initialized_ >= 2) {
    if (audio_timeout_ == 1) {
      if (notify_wait_ns_ == 0) {
        play_notify(0);
        audio_timeout_ = 0;
        return;
      }
    } else if (audio_timeout_ == -1) {
      audio_timeout_ = -2;
    } else if (audio_timeout_ == -2) {
      play_notify(1);
      playing_ = false;
      audio_timeout_ = 0;
      return;
    } else {
      play_notify(-1);
      playing_ = false;
      audio_timeout_ = 0;
      return;
    }
  }
  if (initialized_ == 2 && toc_push_ >= 0 && spin_wait_ns_ == 0) {
    count_down(toc_wait_ns_);
    if (toc_wait_ns_ == 0) {
      toc_wait_ns_ = kTocPacketNs;
      push_toc_entry();
      return;
    }
  }
}

bool Akiko::tick_line() {
  run_rings();
  drive_tick();
  // a complete command is taken after the drive's pause, once its last answer has gone and the program has seen the
  // command go out, and not while the TOC is being read
  const bool complete =
      command_length_ != 0 &&
      (command_length_ >= kCommandBytes[static_cast<std::size_t>(command_[0] & 0x0F)] || command_length_ == 32);
  const bool txdone_wait = (intreq_ & intena_ & kIntTxDmaDone) != 0;
  if (complete && turnaround_ns_ == 0 && rx_idle() && !txdone_wait && toc_push_ < 0 && !toc_tail_ && hold_ns_ == 0) {
    execute_command();
  }
  run_rings();
  return irq();
}

void Akiko::mix_audio(std::span<std::int16_t> out) {
  // 44.1 kHz into 48 kHz: each output frame steps 44100/48000 of a source frame, linearly interpolated
  constexpr std::uint64_t kStep = (std::uint64_t{44100} << 32) / 48000;
  const std::size_t source_frames = audio_.size() / 2;
  for (std::size_t frame = 0; frame + 1 < out.size(); frame += 2) {
    const auto at = static_cast<std::size_t>(audio_phase_ >> 32);
    if (at + 1 >= source_frames) {
      break;
    }
    const auto fraction = static_cast<std::int64_t>((audio_phase_ >> 16) & 0xFFFF);
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const std::int64_t a = audio_[at * 2 + channel];
      const std::int64_t b = audio_[(at + 1) * 2 + channel];
      const std::int64_t sample = a + (((b - a) * fraction) >> 16);
      const std::int64_t mixed = out[frame + channel] + (muted_ ? 0 : sample / 2); // half scale beside Paula
      out[frame + channel] = static_cast<std::int16_t>(std::clamp<std::int64_t>(mixed, -32768, 32767));
    }
    audio_phase_ += kStep;
  }
  const auto used = static_cast<std::size_t>(audio_phase_ >> 32);
  const std::size_t drop = std::min(used, source_frames > 0 ? source_frames - 1 : 0);
  audio_.erase(audio_.begin(), audio_.begin() + static_cast<std::ptrdiff_t>(drop * 2));
  audio_phase_ -= std::uint64_t{drop} << 32;
}

// ---- the NVRAM: a 24C08 (1 KB in four 256-byte blocks) on the I2C bus Akiko drives ----

void Akiko::i2c_update() {
  const bool scl = (nvram_dir_ & 0x80) != 0 ? (nvram_io_ & 0x80) != 0 : true;
  const bool sda = (nvram_dir_ & 0x40) != 0 ? (nvram_io_ & 0x40) != 0 : true; // the master's side of the line
  // Bits are counted on the rising clock: 0-7 the byte's bits, 8 the acknowledge clock. The acknowledge (or the next
  // bit to send) is put on the line while the clock is low.
  if (scl && scl_ && sda != sda_) {
    // data changing while the clock is high: a start (falling) or a stop (rising)
    i2c_state_ = sda ? 0 : 1;
    i2c_bit_ = 0;
    i2c_byte_ = 0;
    sda_in_ = true;
  } else if (scl && !scl_ && i2c_state_ != 0) {
    // rising clock
    if (i2c_state_ != 4) {
      if (i2c_bit_ < 8) {
        i2c_byte_ = static_cast<std::uint8_t>((i2c_byte_ << 1) | (sda ? 1 : 0));
      }
    } else if (i2c_bit_ == 8) {
      i2c_reading_ = !sda; // the master acknowledged: another byte follows
    }
    ++i2c_bit_;
  } else if (!scl && scl_ && i2c_state_ != 0) {
    // falling clock
    if (i2c_bit_ == 8) {
      if (i2c_state_ != 4) {
        // a byte in: take it and acknowledge it
        bool ack = true;
        if (i2c_state_ == 1) {
          if ((i2c_byte_ & 0xF0) != 0xA0) {
            ack = false;
          } else {
            const auto block = static_cast<std::uint16_t>((i2c_byte_ >> 1) & 3);
            i2c_address_ = static_cast<std::uint16_t>((block << 8) | (i2c_address_ & 0xFF));
            i2c_reading_ = (i2c_byte_ & 1) != 0;
          }
        } else if (i2c_state_ == 2) {
          i2c_address_ = static_cast<std::uint16_t>((i2c_address_ & 0x300) | i2c_byte_);
        } else {
          nvram_[i2c_address_ & 0x3FF] = i2c_byte_;
          // a page write wraps within its 16 bytes
          i2c_address_ = static_cast<std::uint16_t>((i2c_address_ & 0x3F0) | ((i2c_address_ + 1) & 0x0F));
        }
        sda_in_ = !ack;
        if (!ack) {
          i2c_state_ = 0;
        }
      } else {
        sda_in_ = true; // released for the master's acknowledge
      }
    } else if (i2c_bit_ == 9) {
      // the acknowledge clock is over: the next byte
      i2c_bit_ = 0;
      i2c_byte_ = 0;
      sda_in_ = true;
      if (i2c_state_ == 1) {
        i2c_state_ = i2c_reading_ ? 4 : 2;
      } else if (i2c_state_ == 2) {
        i2c_state_ = 3;
      } else if (i2c_state_ == 4) {
        if (!i2c_reading_) {
          i2c_state_ = 0;
        } else {
          i2c_address_ = static_cast<std::uint16_t>((i2c_address_ + 1) & 0x3FF);
        }
      }
      if (i2c_state_ == 4) {
        i2c_byte_ = nvram_[i2c_address_ & 0x3FF];
        sda_in_ = (i2c_byte_ & 0x80) != 0;
      }
    } else if (i2c_state_ == 4 && i2c_bit_ >= 1 && i2c_bit_ < 8) {
      // sending: the next bit
      sda_in_ = ((i2c_byte_ >> (7 - i2c_bit_)) & 1) != 0;
    }
  }
  scl_ = scl;
  sda_ = sda;
}

// ---- savestates ----

void Akiko::set_nvram(std::span<const std::uint8_t> data) {
  nvram_.fill(0);
  if (data.size() == nvram_.size()) {
    std::copy(data.begin(), data.end(), nvram_.begin());
  }
}

void Akiko::sync_state(emu::StateArchive& archive) {
  archive.sync("intreq", intreq_);
  archive.sync("intena", intena_);
  archive.sync("address_data", address_data_);
  archive.sync("address_misc", address_misc_);
  archive.sync("flags", flags_);
  archive.sync("pbx", pbx_);
  archive.sync("subcode_offset", subcode_offset_);
  archive.sync("tx_index", tx_index_);
  archive.sync("rx_index", rx_index_);
  archive.sync("tx_compare", tx_compare_);
  archive.sync("rx_compare", rx_compare_);
  archive.sync_vector("tx_fifo", tx_fifo_);
  archive.sync_array("command", std::span(command_));
  archive.sync("command_length", command_length_);
  archive.sync("turnaround_ns", turnaround_ns_);
  archive.sync("waiting_reply", waiting_reply_);
  archive.sync_array("result", std::span(result_));
  archive.sync("result_length", result_length_);
  archive.sync("result_offset", result_offset_);
  archive.sync("result_held", result_held_);
  archive.sync("sector_counter", sector_counter_);
  archive.sync("sector_tick_ns", sector_tick_ns_);
  archive.sync("sector_owed", sector_owed_);
  archive.sync("initialized", initialized_);
  archive.sync("door", door_);
  archive.sync("playing", playing_);
  archive.sync("paused", paused_);
  archive.sync("led", led_);
  archive.sync("speed", speed_);
  archive.sync("data_base", data_base_);
  archive.sync("data_end", data_end_);
  archive.sync("head", head_);
  archive.sync("seek_wait_ns", seek_wait_ns_);
  archive.sync("spin_wait_ns", spin_wait_ns_);
  archive.sync("spun_before", spun_before_);
  archive.sync("toc_push", toc_push_);
  archive.sync("toc_wait_ns", toc_wait_ns_);
  archive.sync("toc_tail", toc_tail_);
  archive.sync("hold_ns", hold_ns_);
  archive.sync("media_push", media_push_);
  archive.sync("audio_timeout", audio_timeout_);
  archive.sync("notify_wait_ns", notify_wait_ns_);
  archive.sync("cdda_next", cdda_next_);
  archive.sync("cdda_end", cdda_end_);
  archive.sync("cdda_wait_ns", cdda_wait_ns_);
  std::vector<std::uint8_t> audio(audio_.size() * 2);
  if (!archive.is_reading() && !audio.empty()) {
    std::memcpy(audio.data(), audio_.data(), audio.size());
  }
  archive.sync_vector("audio", audio);
  if (archive.is_reading()) {
    audio_.resize(audio.size() / 2);
    if (!audio.empty()) {
      std::memcpy(audio_.data(), audio.data(), audio.size());
    }
  }
  archive.sync("audio_phase", audio_phase_);
  archive.sync("c2p_high", c2p_high_);
  archive.sync_array("c2p_in", std::span(c2p_in_));
  archive.sync_array("c2p_out", std::span(c2p_out_));
  archive.sync("c2p_in_index", c2p_in_index_);
  archive.sync("c2p_out_index", c2p_out_index_);
  archive.sync("c2p_read_low", c2p_read_low_);
  archive.sync_array("nvram", std::span(nvram_));
  archive.sync("nvram_io", nvram_io_);
  archive.sync("nvram_dir", nvram_dir_);
  archive.sync("scl", scl_);
  archive.sync("sda", sda_);
  archive.sync("sda_in", sda_in_);
  archive.sync("i2c_state", i2c_state_);
  archive.sync("i2c_bit", i2c_bit_);
  archive.sync("i2c_byte", i2c_byte_);
  archive.sync("i2c_address", i2c_address_);
  archive.sync("i2c_reading", i2c_reading_);
}

} // namespace vitrine::cores::amiga
