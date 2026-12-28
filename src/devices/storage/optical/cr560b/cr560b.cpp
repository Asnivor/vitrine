// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/cr560b.{h,cpp} (the commands, their answers, the status bits),
// license BSD-3-Clause, copyright-holders Angelo Salese and others named there

#include "devices/storage/optical/cr560b/cr560b.h"

#include <algorithm>
#include <initializer_list>
#include <span>

namespace vitrine::devices {

using optical::kLeadInFrames;
using optical::Msf;

void Cr560b::set_clock(std::int32_t ticks_per_second) { clock_ = ticks_per_second; }

void Cr560b::reset() {
  status_ = kDoorClosed;
  if (has_disc())
    status_ |= kMedia | kReady;
  command_bytes_ = 0;
  answer_bytes_ = 0;
  answer_at_ = 0;
  answer_ticks_ = 0;
  status_ready_ = false;
  sector_bytes_ = 2048;
  sectors_ = 0;
  sector_ticks_left_ = 0;
  buffer_at_ = 0;
  data_ready_ = false;
  failed_ = false;
  media_change_ = has_disc(); // a disc that is there at power-on is reported as a new one
}

void Cr560b::insert(const optical::CdImage* disc, bool restored) {
  disc_ = disc;
  if (restored)
    return;
  sectors_ = 0;
  data_ready_ = false;
  set_status(has_disc() ? kMedia | kReady : 0, kMedia | kReady | kMotor | kPlaying);
  media_change_ = true;
}

void Cr560b::run(std::int32_t ticks) {
  if (answer_ticks_ > 0) {
    answer_ticks_ -= ticks;
    if (answer_ticks_ <= 0) {
      answer_ticks_ = 0;
      status_ready_ = true;
    }
  }
  if ((status_ & kMotor) == 0)
    return;
  sector_ticks_left_ -= ticks;
  if (sector_ticks_left_ > 0)
    return;
  sector_ticks_left_ += sector_ticks();
  if (sectors_ > 0) {
    if (!data_ready_)
      read_sector(); // otherwise it waits for the next turn
  } else if ((status_ & kPlaying) != 0 && ++lba_ >= play_end_) {
    set_status(0, kPlaying);
  }
}

void Cr560b::read_sector() {
  using optical::kDataSectorBytes;
  using optical::kRawSectorBytes;
  buffer_.fill(0);
  bool good = false;
  if (disc_ != nullptr) {
    if (sector_bytes_ == kDataSectorBytes) {
      good = disc_->read_data(lba_, std::span(buffer_).first<kDataSectorBytes>());
    } else {
      // Whole, or whole but for its beginning.
      std::array<std::uint8_t, kRawSectorBytes> raw{};
      good = disc_->read_raw(lba_, raw);
      const std::size_t skip = sector_bytes_ >= kRawSectorBytes ? 0 : sector_bytes_ >= 2340 ? 12 : 16;
      std::copy(raw.begin() + static_cast<std::ptrdiff_t>(skip), raw.end(), buffer_.begin());
    }
  }
  failed_ = failed_ || !good;
  ++lba_;
  --sectors_;
  buffer_at_ = 0;
  data_ready_ = true;
}

std::uint8_t Cr560b::read_status() {
  if (!status_ready_)
    return 0xFF;
  const std::uint8_t value = answer_[answer_at_];
  if (++answer_at_ >= answer_bytes_) {
    answer_at_ = 0;
    answer_bytes_ = 0;
    status_ready_ = false;
  }
  return value;
}

std::uint8_t Cr560b::read_data() {
  if (!data_ready_)
    return 0xFF;
  const std::uint8_t value = buffer_[buffer_at_];
  if (++buffer_at_ >= sector_bytes_) {
    data_ready_ = false;
    buffer_at_ = 0;
    if (sectors_ == 0) {
      // The command's answer comes after its last byte of data.
      set_status(failed_ ? kError : kSuccess, kError | kSuccess);
      answer({0x10});
    }
  }
  return value;
}

void Cr560b::write(std::uint8_t value) {
  command_[command_bytes_++] = value;
  if (command_[0] == 0x08) { // abort has no more bytes, and no answer
    command_bytes_ = 0;
    sectors_ = 0;
    data_ready_ = false;
    return;
  }
  if (command_bytes_ < command_.size())
    return;
  command_bytes_ = 0;
  execute();
}

void Cr560b::answer(std::initializer_list<int> bytes) {
  answer_bytes_ = 0;
  for (const int byte : bytes)
    answer_[answer_bytes_++] = static_cast<std::uint8_t>(byte);
  answer_[answer_bytes_++] = status_;
  answer_at_ = 0;
  status_ready_ = false;
  answer_ticks_ = clock_ / 3906; // 256 microseconds
}

void Cr560b::execute() {
  const int code = command_[0];
  if (code != 0x05 && code != 0x82)
    status_ &= static_cast<std::uint8_t>(~kError);
  switch (code) {
  case 0x01: // seek
  case 0x02: // motor on
    set_status(kMotor | kSuccess);
    answer({code});
    break;
  case 0x03: // motor off
    set_status(0, kMotor | kPlaying);
    sectors_ = 0;
    data_ready_ = false;
    answer({code});
    break;
  case 0x05: // status
    set_status(0, kSuccess);
    answer({code});
    break;
  case 0x09:
    set_mode();
    break;
  case 0x0E: { // play from minute, second, frame to another
    const Msf from{command_[1], command_[2], command_[3]};
    const Msf to{command_[4], command_[5], command_[6]};
    if (from.frames() == 0 && to.frames() == 0) {
      set_status(kSuccess, kPlaying);
    } else {
      const bool to_end = command_[4] == 0xFF && command_[5] == 0xFF && command_[6] == 0xFF;
      play(from.frames() - kLeadInFrames, to_end && has_disc() ? disc_->leadout() : to.frames() - kLeadInFrames);
    }
    answer({code});
    break;
  }
  case 0x0F: // play tracks
    play(track_start(command_[1]), track_start(command_[3]));
    answer({code});
    break;
  case 0x10:
    start_read();
    break;
  case 0x80:
    answer({code, 0xAA, 0x55});
    break; // is the line to the drive good?
  case 0x82:
    answer({code, 0, 0, 0, 0, 0, 0, 0, 0});
    break; // the last error: none
  case 0x83:
    answer({code, 0, 0x10, 0, 1, 0, 0, 0, 0, 0, 0});
    break;     // maker 0010h, model 0001h
  case 0x85:   // capacity
  case 0x8D: { // session
    if (!has_disc()) {
      set_status(kError, kReady);
      answer({code});
      break;
    }
    const Msf end = Msf::from_frames(disc_->leadout() + kLeadInFrames);
    set_status(kReady);
    answer({code, 0, end.minute, end.second, end.frame, 0, 0});
    break;
  }
  case 0x8B: { // disc
    if (!has_disc()) {
      set_status(kError, kReady);
      answer({code});
      break;
    }
    const Msf end = Msf::from_frames(disc_->leadout() + kLeadInFrames);
    set_status(kMotor | kSuccess | kReady);
    answer({code, 0, disc_->tracks().front().number, disc_->tracks().back().number, end.minute, end.second, end.frame});
    break;
  }
  case 0x8C:
    send_toc();
    break;
  default:
    // Answered as an error, so that nothing waits for ever.
    set_status(kError);
    answer({code});
    break;
  }
}

void Cr560b::set_mode() {
  switch (command_[1]) {
  case 0: {
    const int bytes = command_[3] << 8 | command_[4];
    sector_bytes_ = static_cast<std::uint16_t>(std::clamp(bytes, 1, static_cast<int>(buffer_.size())));
    break;
  }
  case 3:
    set_status((command_[2] & 0x80) != 0 ? kDoubleSpeed : 0, kDoubleSpeed);
    break;
  default:
    break; // 1 retries, 2 how long until the motor stops, 4 chunk size
  }
  set_status(kSuccess);
  answer({0x09});
}

void Cr560b::play(std::int32_t from, std::int32_t to) {
  if (!has_disc() || from < 0 || from >= to) {
    set_status(kError);
    return;
  }
  sectors_ = 0;
  data_ready_ = false;
  lba_ = from;
  play_end_ = to;
  set_status(kPlaying | kMotor);
}

void Cr560b::start_read() {
  const int address = command_[1] << 16 | command_[2] << 8 | command_[3];
  lba_ = (command_[4] & 1) != 0 ? address : Msf{command_[1], command_[2], command_[3]}.frames() - kLeadInFrames;
  sectors_ = command_[5] << 8 | command_[6];
  data_ready_ = false;
  buffer_at_ = 0;
  failed_ = false;
  if ((status_ & kMotor) == 0)
    sector_ticks_left_ = sector_ticks();
  set_status(kMotor, kPlaying | kSuccess);
  if (sectors_ == 0) {
    set_status(kSuccess);
    answer({0x10});
  }
}

std::int32_t Cr560b::track_start(int number) const {
  if (!has_disc())
    return 0;
  for (const optical::CdTrack& track : disc_->tracks()) {
    if (track.number == number)
      return track.start;
  }
  return disc_->leadout();
}

void Cr560b::send_toc() {
  const int number = command_[2];
  set_status(kMotor);
  if (!has_disc() || number > disc_->tracks().back().number) {
    set_status(kError, kReady);
    answer({0x8C});
    return;
  }
  set_status(kReady);
  const auto kind_of = [](const optical::CdTrack& track) {
    return track.kind == optical::TrackKind::Audio ? 0x10 : 0x14; // position in Q, and the track's control bits
  };
  if (number == 0) {
    const Msf end = Msf::from_frames(disc_->leadout() + kLeadInFrames);
    const optical::CdTrack& last = disc_->tracks().back();
    answer({0x8C, 0, kind_of(last), disc_->tracks().front().number, last.number, end.minute, end.second, end.frame, 0});
    return;
  }
  const std::int32_t lba = track_start(number);
  const optical::CdTrack* track = disc_->track_at(lba);
  const Msf start = Msf::from_frames(lba + kLeadInFrames);
  answer({0x8C, 0, track != nullptr ? kind_of(*track) : 0x14, number, 0, start.minute, start.second, start.frame, 0});
}

void Cr560b::sync_state(emu::StateArchive& archive) {
  archive.section("cr560b", 1, [&] {
    archive.sync("status", status_);
    archive.sync_array("command", std::span(command_));
    archive.sync("command_bytes", command_bytes_);
    archive.sync_array("answer", std::span(answer_));
    archive.sync("answer_bytes", answer_bytes_);
    archive.sync("answer_at", answer_at_);
    archive.sync("answer_ticks", answer_ticks_);
    archive.sync("status_ready", status_ready_);
    archive.sync("sector_bytes", sector_bytes_);
    archive.sync("lba", lba_);
    archive.sync("sectors", sectors_);
    archive.sync("sector_ticks_left", sector_ticks_left_);
    archive.sync("play_end", play_end_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("buffer_at", buffer_at_);
    archive.sync("data_ready", data_ready_);
    archive.sync("failed", failed_);
    archive.sync("media_change", media_change_);
    if (archive.is_reading()) {
      // Never outside of the arrays, whatever the file says.
      command_bytes_ = command_bytes_ < command_.size() ? command_bytes_ : 0;
      answer_at_ = answer_at_ < answer_.size() ? answer_at_ : 0;
      answer_bytes_ = std::min(answer_bytes_, static_cast<std::uint8_t>(answer_.size()));
      sector_bytes_ = std::clamp<std::uint16_t>(sector_bytes_, 1, static_cast<std::uint16_t>(buffer_.size()));
      buffer_at_ = buffer_at_ < buffer_.size() ? buffer_at_ : 0;
    }
  });
}

} // namespace vitrine::devices
