// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/disk.cpp (the drives' SIO and mechanism timings), GPL-2.0-or-later,
//   Copyright (C) 2008-2016 Avery Lee

#include "cores/atari800/sio.h"

#include <algorithm>

namespace vitrine::cores::atari800 {

namespace {

constexpr std::uint8_t kAck = 0x41, kNak = 0x4E, kComplete = 0x43, kError = 0x45;
constexpr int kTrackUnits = 26042;

// microseconds to machine cycles
std::uint32_t us(std::uint32_t hz, double micro) { return static_cast<std::uint32_t>(micro * hz / 1'000'000.0 + 0.5); }

}  // namespace

void SioBus::configure(int drives, DriveType type, std::uint32_t cpu_hz) {
  drives_.assign(static_cast<std::size_t>(std::clamp(drives, 0, 4)), DiskDrive{});
  type_ = type;
  cpu_hz_ = cpu_hz;
  // the drives' firmware timings (the Altirra Hardware Reference Manual's tables): the 810's 6507 at 500 kHz, the
  // 1050's at 1 MHz
  if (type == DriveType::A810) {
    t_.bit = us(cpu_hz, 52.0);
    t_.byte = us(cpu_hz, 530.0);
    t_.ack = us(cpu_hz, 644.0);
    t_.fdc = us(cpu_hz, 3216.0);
    t_.step = us(cpu_hz, 5300.0);
    t_.settle = us(cpu_hz, 10000.0);
    t_.post_read = us(cpu_hz, 5136.0);
    t_.status_setup = us(cpu_hz, 310.0);
  } else {
    t_.bit = us(cpu_hz, 51.0);
    t_.byte = us(cpu_hz, 549.0);
    t_.ack = us(cpu_hz, 600.0);
    t_.fdc = us(cpu_hz, 3216.0);
    t_.step = us(cpu_hz, 20400.0);
    t_.settle = us(cpu_hz, 20000.0);
    t_.post_read = us(cpu_hz, 270.0);
    t_.status_setup = us(cpu_hz, 400.0);
  }
  t_.rotation = static_cast<std::uint32_t>(static_cast<std::uint64_t>(cpu_hz) * 60 / 288);
  t_.spin_up = us(cpu_hz, 500000.0);
  t_.motor_run = us(cpu_hz, 3000000.0);
  reset();
}

void SioBus::reset() {
  for (auto& d : drives_) {
    d.phase = 0;
    d.motor = false;
    d.buffered = 0;
  }
  command_ = false;
  frame_len_ = 0;
  receiving_ = -1;
  tx_head_ = tx_count_ = 0;
  level_ = true;
}

bool SioBus::busy() const {
  if (tx_count_ > 0 || receiving_ >= 0) {
    return true;
  }
  return std::any_of(drives_.begin(), drives_.end(), [](const DiskDrive& d) { return d.phase != 0; });
}

std::uint8_t SioBus::checksum(std::span<const std::uint8_t> bytes) {
  unsigned sum = 0;
  for (const auto b : bytes) {
    sum += b;
    if (sum > 0xFF) {
      sum = (sum & 0xFF) + 1;
    }
  }
  return static_cast<std::uint8_t>(sum);
}

void SioBus::send(std::uint64_t at, std::uint8_t byte) {
  if (tx_count_ == static_cast<int>(tx_.size())) {
    return;
  }
  const auto i = static_cast<std::size_t>((tx_head_ + tx_count_) % static_cast<int>(tx_.size()));
  // (never before the last byte has gone)
  if (tx_count_ > 0) {
    const auto& last = tx_[static_cast<std::size_t>((tx_head_ + tx_count_ - 1) % static_cast<int>(tx_.size()))];
    at = std::max<std::uint64_t>(at, last.at + 10ull * t_.bit);
  }
  tx_[i] = {at, byte};
  ++tx_count_;
}

void SioBus::send_frame(std::uint64_t at, std::span<const std::uint8_t> bytes, bool with_checksum) {
  for (const auto b : bytes) {
    send(at, b);
    at += t_.byte;
  }
  if (with_checksum) {
    send(at, checksum(bytes));
  }
}

// The drive's mechanism from `at`: the motor started and the head moved to the command's track. Returns when it
// is there.
std::uint64_t SioBus::mechanism(DiskDrive& d, std::uint64_t at) {
  if (!d.motor) {
    d.motor = true;
    at += t_.spin_up;
  }
  const int target = d.disk ? std::min(d.disk->track_of(std::max(d.sector, 1)), 79) : 0;
  int steps = std::abs(target - d.track);
  if (steps > 0) {
    if (type_ == DriveType::A1050 && target > d.track) {
      ++steps;  // (the 1050 steps one more and back after moving inward)
    }
    at += static_cast<std::uint64_t>(steps) * t_.step + t_.settle;
    d.steps += static_cast<std::uint64_t>(steps);
  }
  d.track = target;
  return at;
}

void SioBus::command_frame(std::uint64_t now) {
  const std::uint8_t id = frame_[0];
  if (id < 0x31 || id >= 0x31 + drives_.size() || checksum(std::span(frame_).first(4)) != frame_[4]) {
    return;  // not ours, or a bad frame: no answer
  }
  const int index = id - 0x31;
  auto& d = drives_[static_cast<std::size_t>(index)];
  if (!d.disk) {
    return;  // an empty drive is switched off: nothing answers (the OS goes on to BASIC or the memo pad)
  }
  d.command = frame_[1];
  d.sector = frame_[2] | (frame_[3] << 8);
  begin(d, index, now);
}

void SioBus::begin(DiskDrive& d, int index, std::uint64_t now) {
  const std::uint64_t ack_at = now + t_.ack;
  const std::uint64_t after_ack = ack_at + 10ull * t_.bit;
  const auto& disk = d.disk;
  const auto nak = [&] { send(ack_at, kNak); };
  d.motor_off_at = 0;
  switch (d.command & 0x7F) {
    case 0x53: {  // status
      send(ack_at, kAck);
      std::uint8_t status = 0;
      if (disk) {
        status |= disk->sector_size() == 256 ? 0x20 : 0;
        status |= disk->write_protected ? 0x08 : 0;
        status |= disk->enhanced() ? 0x80 : 0;
      }
      status |= d.last_error ? 0x04 : 0;
      status |= d.motor ? 0x10 : 0;
      const std::array<std::uint8_t, 4> s = {status, static_cast<std::uint8_t>(~d.fdc_status | (disk ? 0 : 0x80)),
                                             0xE0, 0x00};
      const std::uint64_t c = after_ack + t_.status_setup;
      send(c, kComplete);
      send_frame(c + t_.byte, s, true);
      d.phase = 1;
      d.due = c + (s.size() + 2) * t_.byte;
      break;
    }
    case 0x52: {  // read sector
      if (!disk || d.sector < 1 || d.sector > disk->sector_count()) {
        nak();
        return;
      }
      send(ack_at, kAck);
      std::uint64_t at = mechanism(d, after_ack + t_.fdc);
      // the copy of the sector that comes under the head first (an ATX track may have several, or none)
      const auto& track = disk->track(disk->track_of(d.sector));
      const int s = (d.sector - 1) % disk->sectors_per_track() + 1;
      int best = -1;
      std::uint64_t best_at = 0;
      for (std::size_t i = 0; i < track.sectors.size(); ++i) {
        if (track.numbers[i] != s || (track.sectors[i].fdc_status & 0x10) != 0) {
          continue;
        }
        const std::uint64_t pos =
            static_cast<std::uint64_t>(track.sectors[i].position) * t_.rotation / kTrackUnits;
        const std::uint64_t now_pos = at % t_.rotation;
        const std::uint64_t wait = pos >= now_pos ? pos - now_pos : pos + t_.rotation - now_pos;
        if (best < 0 || at + wait < best_at) {
          best = static_cast<int>(i);
          best_at = at + wait;
        }
      }
      const int size = disk->size_of(d.sector);
      d.buffered = size;
      std::uint8_t result = kComplete;
      if (best < 0) {
        // no sector there: the controller gives up after its revolutions (record not found)
        at += 2ull * t_.rotation;
        d.fdc_status = 0x10;
        result = kError;
        std::fill(d.buffer.begin(), d.buffer.begin() + size, std::uint8_t{0});
      } else {
        const auto& sec = track.sectors[static_cast<std::size_t>(best)];
        const bool mfm = disk->sector_size() == 256 || disk->enhanced();
        at = best_at + us(cpu_hz_, (mfm ? 16.0 : 32.0) * (size + 10));
        for (int i = 0; i < size; ++i) {
          d.buffer[static_cast<std::size_t>(i)] = i < static_cast<int>(sec.data.size()) ? sec.data[static_cast<std::size_t>(i)] : 0;
        }
        if (sec.weak) {
          for (int i = sec.weak_offset; i < size; ++i) {
            weak_seed_ ^= weak_seed_ << 13;
            weak_seed_ ^= weak_seed_ >> 17;
            weak_seed_ ^= weak_seed_ << 5;
            d.buffer[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(weak_seed_);
          }
        }
        // the controller's status as the drive reads it (its record type bits as the 810 has them)
        d.fdc_status = static_cast<std::uint8_t>(sec.fdc_status & 0x3C);
        if ((d.fdc_status & 0x18) != 0) {
          result = kError;
        }
      }
      d.last_error = result == kError;
      at += t_.post_read;
      send(at, result);
      send_frame(at + t_.byte, std::span(d.buffer).first(static_cast<std::size_t>(size)), true);
      d.phase = 1;
      d.due = at + static_cast<std::uint64_t>(size + 2) * t_.byte;
      break;
    }
    case 0x50:    // put sector
    case 0x57: {  // write sector (with verify)
      if (!disk || d.sector < 1 || d.sector > disk->sector_count()) {
        nak();
        return;
      }
      send(ack_at, kAck);
      receiving_ = index;
      d.data_left = disk->size_of(d.sector) + 1;
      d.buffered = 0;
      d.phase = 2;  // waiting for the data frame
      break;
    }
    case 0x21:    // format
    case 0x22: {  // format enhanced density (the 1050)
      if (!disk || ((d.command & 0x7F) == 0x22 && type_ != DriveType::A1050)) {
        nak();
        return;
      }
      send(ack_at, kAck);
      std::uint64_t at = mechanism(d, after_ack + t_.fdc);
      // forty tracks formatted and then verified: about a revolution and a half each way, and the steps
      at += 40ull * (3 * t_.rotation + t_.step) + 40ull * t_.step;
      d.steps += 80;
      d.track = 0;
      const bool protect = disk->write_protected;
      if (!protect) {
        disk->format((d.command & 0x7F) == 0x22 ? 128 : disk->sector_size(), (d.command & 0x7F) == 0x22 ? 26 : 18);
      }
      const int size = disk->sector_size();
      std::fill(d.buffer.begin(), d.buffer.begin() + size, std::uint8_t{0xFF});
      d.fdc_status = protect ? 0x40 : 0;
      d.last_error = protect;
      send(at, protect ? kError : kComplete);
      send_frame(at + t_.byte, std::span(d.buffer).first(static_cast<std::size_t>(size)), true);
      d.phase = 1;
      d.due = at + static_cast<std::uint64_t>(size + 2) * t_.byte;
      break;
    }
    default: nak(); return;
  }
}

void SioBus::step(DiskDrive& d, int /*index*/, std::uint64_t now) {
  // a write's data frame has come in
  const auto& disk = d.disk;
  const int size = disk ? disk->size_of(d.sector) : 128;
  const auto data = std::span(d.buffer).first(static_cast<std::size_t>(size));
  if (!disk || checksum(data) != d.buffer[static_cast<std::size_t>(size)]) {
    send(now + t_.ack, kNak);
    d.phase = 1;
    d.due = now + t_.ack + t_.byte;
    return;
  }
  send(now + t_.ack, kAck);
  std::uint64_t at = mechanism(d, now + t_.ack + 10ull * t_.bit + t_.fdc);
  // the sector's turn under the head, written, and (W) read back a revolution later
  const int s = (d.sector - 1) % disk->sectors_per_track() + 1;
  const auto& track = disk->track(disk->track_of(d.sector));
  for (std::size_t i = 0; i < track.sectors.size(); ++i) {
    if (track.numbers[i] == s) {
      const std::uint64_t pos = static_cast<std::uint64_t>(track.sectors[i].position) * t_.rotation / kTrackUnits;
      const std::uint64_t now_pos = at % t_.rotation;
      at += pos >= now_pos ? pos - now_pos : pos + t_.rotation - now_pos;
      break;
    }
  }
  at += us(cpu_hz_, 32.0 * (size + 10));
  if ((d.command & 0x7F) == 0x57) {
    at += t_.rotation;
  }
  bool ok = !disk->write_protected;
  if (ok) {
    ok = disk->write(d.sector, data);
  }
  d.fdc_status = disk->write_protected ? 0x40 : (ok ? 0 : 0x10);
  d.last_error = !ok;
  send(at + t_.post_read, ok ? kComplete : kError);
  d.phase = 1;
  d.due = at + t_.post_read + t_.byte;
}

void SioBus::tick(std::uint64_t now, bool command, bool sent, std::uint8_t byte) {
  if (command != command_) {
    command_ = command;
    if (command) {
      // a new command frame: whatever was under way is abandoned
      frame_len_ = 0;
      receiving_ = -1;
      tx_count_ = 0;
      for (auto& d : drives_) {
        d.phase = 0;
      }
    } else if (frame_len_ == 5) {
      command_frame(now);
      frame_len_ = 0;
    }
  }
  if (sent) {
    if (command_) {
      if (frame_len_ < 5) {
        frame_[static_cast<std::size_t>(frame_len_++)] = byte;
      }
    } else if (receiving_ >= 0) {
      auto& d = drives_[static_cast<std::size_t>(receiving_)];
      if (d.buffered < static_cast<int>(d.buffer.size())) {
        d.buffer[static_cast<std::size_t>(d.buffered++)] = byte;
      }
      if (--d.data_left == 0) {
        const int index = receiving_;
        receiving_ = -1;
        step(d, index, now);
      }
    }
  }
  // the drives finishing (and their motors running down)
  for (auto& d : drives_) {
    if (d.phase == 1 && now >= d.due) {
      d.phase = 0;
      d.motor_off_at = now + t_.motor_run;
    } else if (d.phase == 0 && d.motor && d.motor_off_at != 0 && now >= d.motor_off_at) {
      d.motor = false;
      d.motor_off_at = 0;
    }
  }
  // the transmitter's line
  level_ = true;
  while (tx_count_ > 0) {
    const auto& b = tx_[static_cast<std::size_t>(tx_head_)];
    if (now < b.at) {
      break;
    }
    const auto bit = (now - b.at) / t_.bit;
    if (bit >= 10) {
      tx_head_ = (tx_head_ + 1) % static_cast<int>(tx_.size());
      --tx_count_;
      continue;
    }
    level_ = bit == 0 ? false : bit == 9 ? true : ((b.value >> (bit - 1)) & 1) != 0;
    break;
  }
}

void SioBus::sync_state(emu::StateArchive& ar) {
  ar.section("Sio", 1, [&] {
    ar.sync("command", command_);
    ar.sync_array("frame", std::span(frame_));
    ar.sync("frame_len", frame_len_);
    ar.sync("receiving", receiving_);
    ar.sync("tx_head", tx_head_);
    ar.sync("tx_count", tx_count_);
    for (auto& b : tx_) {
      ar.sync("at", b.at);
      ar.sync("value", b.value);
    }
    ar.sync("level", level_);
    ar.sync("weak_seed", weak_seed_);
    for (auto& d : drives_) {
      ar.sync("track", d.track);
      ar.sync("motor", d.motor);
      ar.sync("motor_off_at", d.motor_off_at);
      ar.sync("steps", d.steps);
      ar.sync("fdc_status", d.fdc_status);
      ar.sync("last_error", d.last_error);
      ar.sync("phase", d.phase);
      ar.sync("command", d.command);
      ar.sync("sector", d.sector);
      ar.sync("due", d.due);
      ar.sync("data_left", d.data_left);
      ar.sync_array("buffer", std::span(d.buffer));
      ar.sync("buffered", d.buffered);
    }
  });
}

}  // namespace vitrine::cores::atari800
