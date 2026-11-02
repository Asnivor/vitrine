// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/midi/midi_file.h"

#include <algorithm>

namespace vitrine::host {

namespace {

// The data bytes a status byte takes (-1: not one that starts a message kept here).
int data_bytes(std::uint8_t status) {
  switch (status & 0xF0) {
  case 0xC0:
  case 0xD0: return 1;
  case 0xF0: break;
  default: return 2;  // &80-&B0, &E0
  }
  switch (status) {
  case 0xF1:
  case 0xF3: return 1;  // MTC quarter frame, song select
  case 0xF2: return 2;  // song position
  case 0xF6: return 0;  // tune request
  default: return -1;
  }
}

void put_vlq(std::vector<std::uint8_t>& out, std::uint64_t v) {
  std::uint8_t bytes[10];
  int n = 0;
  bytes[n++] = static_cast<std::uint8_t>(v & 0x7F);
  while ((v >>= 7) != 0) {
    bytes[n++] = static_cast<std::uint8_t>(0x80 | (v & 0x7F));
  }
  while (n > 0) {
    out.push_back(bytes[--n]);
  }
}

void put_be(std::vector<std::uint8_t>& out, std::uint32_t v, int bytes) {
  for (int i = bytes - 1; i >= 0; --i) {
    out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
  }
}

} // namespace

void MidiFileWriter::emit(std::uint64_t time_us, std::vector<std::uint8_t> bytes) {
  if (!events_.empty()) {
    time_us = std::max(time_us, events_.back().time_us);  // (a state loaded earlier: no going back)
  }
  events_.push_back({time_us, std::move(bytes)});
}

void MidiFileWriter::add(std::span<const emu::MidiOut::Byte> bytes) {
  for (const auto& b : bytes) {
    const auto v = b.value;
    if (v >= 0xF8) {
      continue;  // real time
    }
    if (v == 0xF7) {
      if (in_sysex_) {
        std::vector<std::uint8_t> e{0xF0};
        put_vlq(e, sysex_.size() + 1);
        e.insert(e.end(), sysex_.begin(), sysex_.end());
        e.push_back(0xF7);
        emit(b.time_us, std::move(e));
      }
      in_sysex_ = false;
      status_ = 0;
      continue;
    }
    if (v >= 0x80) {
      in_sysex_ = v == 0xF0;
      sysex_.clear();
      data_.clear();
      const int need = data_bytes(v);
      status_ = in_sysex_ || need < 0 ? 0 : v;
      need_ = need;
      if (status_ != 0 && need_ == 0) {
        emit(b.time_us, {0xF7, 0x01, v});  // tune request
        status_ = 0;
      }
      continue;
    }
    if (in_sysex_) {
      sysex_.push_back(v);
      continue;
    }
    if (status_ == 0) {
      continue;  // data with no status to go with it
    }
    data_.push_back(v);
    if (static_cast<int>(data_.size()) == need_) {
      std::vector<std::uint8_t> e;
      if (status_ >= 0xF0) {
        e = {0xF7, static_cast<std::uint8_t>(1 + need_), status_};  // system common, as an escape
      } else {
        e = {status_};
      }
      e.insert(e.end(), data_.begin(), data_.end());
      emit(b.time_us, std::move(e));
      data_.clear();
      if (status_ >= 0xF0) {
        status_ = 0;  // (system common messages have no running status)
      }
    }
  }
}

std::vector<std::uint8_t> MidiFileWriter::smf() const {
  std::vector<std::uint8_t> track;
  // the tempo: 500,000 us a beat
  track.insert(track.end(), {0x00, 0xFF, 0x51, 0x03});
  put_be(track, kMicrosecondsPerBeat, 3);
  const auto us_per_tick = static_cast<std::uint64_t>(kMicrosecondsPerBeat / kTicksPerBeat);
  const std::uint64_t start = events_.empty() ? 0 : events_.front().time_us;
  std::uint64_t last_tick = 0;
  for (const auto& e : events_) {
    const auto tick = (e.time_us - start) / us_per_tick;
    put_vlq(track, tick - last_tick);
    last_tick = tick;
    track.insert(track.end(), e.bytes.begin(), e.bytes.end());
  }
  track.insert(track.end(), {0x00, 0xFF, 0x2F, 0x00});  // end of track

  std::vector<std::uint8_t> out{'M', 'T', 'h', 'd'};
  put_be(out, 6, 4);
  put_be(out, 0, 2);  // format 0
  put_be(out, 1, 2);  // one track
  put_be(out, kTicksPerBeat, 2);
  out.insert(out.end(), {'M', 'T', 'r', 'k'});
  put_be(out, static_cast<std::uint32_t>(track.size()), 4);
  out.insert(out.end(), track.begin(), track.end());
  return out;
}

} // namespace vitrine::host
