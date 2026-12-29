// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898 src/towns/cdrom/cdrom.cpp and cdrom.h (the commands and their status bytes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/cd_drive.h"

#include "cores/fmtowns/clock.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::cores::fmtowns {
namespace {

using devices::optical::CdTrack;
using devices::optical::kDataSectorBytes;
using devices::optical::kLeadInFrames;
using devices::optical::kRawSectorBytes;
using devices::optical::Msf;
using devices::optical::QSubcode;
using devices::optical::TrackKind;

constexpr int kSampleRate = 44'100;
constexpr int kSamplesPerSector = 588;

// The controller's own times. Tsugaru found by trying what the software needs; the machine's haven't been measured.
constexpr std::int64_t kCommandTime = 50 * kMicrosecond;
// With its buffer full Lemmings 2 seeks again at each interrupt that a seek gives. If they come much faster than this its
// interrupts nest until the stack is full.
constexpr std::int64_t kSeekCommandTime = 3 * kMillisecond;
constexpr std::int64_t kNotifyTime = kMillisecond;
constexpr std::int64_t kTransferTime = 2 * kMillisecond;
// The least a seek command takes, even to where the head is: it has to find the place again. Lemmings 2 seeks there over
// and over while its buffer is full, and mustn't find an old seek's end when it goes on to read.
constexpr std::int64_t kShortestSeekCommand = kTicksPerSecond / 75;
constexpr std::int64_t kLostDataTime = 100 * kMillisecond;
constexpr std::int64_t kRetryTime = kMillisecond;
constexpr std::int64_t kStopTime = kMillisecond;
// Moving the head: a start and settling, then in proportion, for an average of 0.8 s over a third of the disc.
constexpr std::int64_t kShortestSeek = 200 * kMillisecond;
constexpr std::int64_t kFullSeek = 1'800 * kMillisecond;
constexpr std::int32_t kFullStroke = 330'000;
constexpr std::int32_t kReadThrough = 8; // sectors ahead that come by themselves

enum Command {
  kSeek = 0x00,
  kReadMode2 = 0x01,
  kReadMode1 = 0x02,
  kReadRaw = 0x03,
  kPlay = 0x04,
  kReadContents = 0x05,
  kReadPosition = 0x06,
  kDiscType = 0x1F,
  kGetState = 0x80,
  kSetAudio = 0x81,
  kStop = 0x84,
  kPause = 0x85,
  kResume = 0x87,
  kUnknown = 0x9F
};

constexpr int bcd(int value) { return value / 10 << 4 | value % 10; }
constexpr int from_bcd(int value) { return (value >> 4) * 10 + (value & 15); }

} // namespace

void CdDrive::reset() {
  status_flag_ = false;
  end_flag_ = false;
  status_enabled_ = false;
  end_enabled_ = false;
  interrupt_ = false;
  port_transfer_ = false;
  dma_transfer_ = false;
  ready_ = true;
  command_waiting_ = false;
  command_ = 0;
  parameters_.fill(0);
  parameter_count_ = 0;
  clear_status();
  repeated_state_ = false;
  event_ = Event::None;
  sector_waiting_ = false;
  audio_ = Audio::Idle;
}

void CdDrive::insert(std::shared_ptr<const devices::optical::CdImage> disc) {
  disc_ = std::move(disc);
  disc_changed_ = disc_ != nullptr;
  audio_ = Audio::Idle;
  loaded_ = -1;
}

void CdDrive::schedule(Event event, std::int64_t time) {
  event_ = event;
  event_time_ = time;
}

std::int64_t CdDrive::seek_time(std::int32_t to) const {
  const std::int32_t ahead = to - position_;
  if (ahead >= 0 && ahead <= kReadThrough) {
    return ahead * (kTicksPerSecond / sectors_per_second_);
  }
  return kShortestSeek + (kFullSeek - kShortestSeek) * std::min(std::abs(ahead), kFullStroke) / kFullStroke;
}

std::int32_t CdDrive::sector_parameter(std::size_t first) const {
  return (from_bcd(parameters_[first]) * 60 + from_bcd(parameters_[first + 1])) * 75 + from_bcd(parameters_[first + 2]) -
         kLeadInFrames;
}

// ---- ports ----

std::uint8_t CdDrive::read(int port, std::int64_t time) {
  switch (port) {
  case 0x4C0:
    return static_cast<std::uint8_t>((status_flag_ ? 0x80 : 0) | (end_flag_ ? 0x40 : 0) | (port_transfer_ ? 0x20 : 0) |
                                     (dma_transfer_ ? 0x10 : 0) | (status_count_ > 0 ? 0x02 : 0) | (ready_ ? 0x01 : 0));
  case 0x4C2: {
    if (status_count_ == 0) {
      return 0xFF;
    }
    const std::uint8_t value = status_[status_head_];
    status_head_ = (status_head_ + 1) % kMaxStatus;
    --status_count_;
    if ((status_count_ & 3) == 0 && wants_interrupt()) {
      raise_if_asked();
    }
    return value;
  }
  case 0x4C4: {
    if (!port_transfer_) {
      return 0xFF;
    }
    const std::uint8_t value = sector_[static_cast<std::size_t>(sector_position_++)];
    if (sector_position_ >= sector_bytes_) {
      port_transfer_ = false;
      end_transfer(time);
    }
    return value;
  }
  default: return 0xFF;
  }
}

void CdDrive::write(int port, std::uint8_t value, std::int64_t time) {
  switch (port) {
  case 0x4C0:
    if ((value & 0x80) != 0) {
      status_flag_ = false;
    }
    if ((value & 0x40) != 0) {
      end_flag_ = false;
    }
    if (!status_flag_ && !end_flag_) {
      interrupt_ = false;
    }
    if ((value & 0x04) != 0) {
      reset();
    }
    status_enabled_ = (value & 0x02) != 0;
    end_enabled_ = (value & 0x01) != 0;
    return;
  case 0x4C2:
    if (status_flag_) {
      // The Fractal Engine demo sends its command before clearing the last one's interrupt, and depends on the new one
      // keeping the old one's two flags.
      value |= command_ & 0x60;
    }
    command_ = value;
    command_waiting_ = true;
    break;
  case 0x4C4:
    if (parameter_count_ == kParameters) {
      std::copy(parameters_.begin() + 1, parameters_.end(), parameters_.begin());
      --parameter_count_;
    }
    parameters_[parameter_count_++] = value;
    break;
  case 0x4C6:
    if ((value & 0x10) != 0 && !dma_transfer_ && event_ == Event::DataLost) {
      dma_transfer_ = true;
      schedule(Event::TransferDone, time + kTransferTime);
    } else if ((value & 0x08) != 0 && event_ == Event::DataLost) {
      port_transfer_ = true;
      sector_position_ = 0;
      event_ = Event::None;
    }
    return;
  default: return;
  }
  // The table of contents takes no parameters: Puzznic sends none.
  if (command_waiting_ && (parameter_count_ == kParameters || function() == kReadContents)) {
    command_waiting_ = false;
    if (repeated_state_) {
      clear_status(); // the Marty's ROM doesn't expect it, and would take it for the next command's
      repeated_state_ = false;
    }
    ready_ = false;
    sector_waiting_ = false;
    dma_transfer_ = false;
    port_transfer_ = false;
    schedule(Event::Execute, time + (function() == kSeek ? kSeekCommandTime : kCommandTime));
  }
}

void CdDrive::raise() {
  status_flag_ = true;
  if (status_enabled_) { // Chase HQ depends on it
    interrupt_ = true;
  }
}

void CdDrive::raise_if_asked() {
  if (wants_interrupt() && status_count_ > 0) {
    raise();
  }
}

// ---- status ----

void CdDrive::push(int first, int second, int third, int fourth) {
  for (const int value : {first, second, third, fourth}) {
    if (status_count_ < kMaxStatus) {
      status_[(status_head_ + status_count_) % kMaxStatus] = static_cast<std::uint8_t>(value);
      ++status_count_;
    }
  }
}

int CdDrive::second_byte() const {
  return disc_ == nullptr ? 9 : audio_ == Audio::Paused ? 1 : audio_ == Audio::Playing ? 3 : 0;
}

bool CdDrive::push_not_ready() {
  if (disc_ == nullptr) {
    push(0x00, 9);
    return true;
  }
  if (disc_changed_) {
    push(0x21, 8);
    disc_changed_ = false;
    return true;
  }
  return false;
}

void CdDrive::push_state() {
  if (!push_not_ready()) {
    push(0x00, second_byte());
  }
}

void CdDrive::push_contents() {
  const auto push_time = [&](std::int32_t sector) {
    const Msf time = Msf::from_frames(sector + kLeadInFrames);
    push(0x17, bcd(time.minute), bcd(time.second), bcd(time.frame));
  };
  push(0x16, 0, 0xA0);
  push(0x17, bcd(disc_->tracks().front().number));
  push(0x16, 0, 0xA1);
  push(0x17, bcd(disc_->tracks().back().number));
  push(0x16, 0, 0xA2);
  push_time(disc_->leadout());
  for (const CdTrack& track : disc_->tracks()) {
    push(0x16, track.kind == TrackKind::Audio ? 0x00 : 0x40, bcd(track.number));
    push_time(track.start);
  }
}

void CdDrive::push_position() {
  const QSubcode q = disc_->subcode_q(position_);
  push(0x00);
  push(0x18, 0, bcd(q.track));
  push(0x19, bcd(q.relative.minute), bcd(q.relative.second), bcd(q.relative.frame));
  push(0x19, 0, bcd(q.absolute.minute), bcd(q.absolute.second));
  push(0x20, bcd(q.absolute.frame));
}

// As an MX answered Tsugaru's author.
void CdDrive::push_disc_type() {
  const bool data = std::ranges::any_of(disc_->tracks(), [](const CdTrack& t) { return t.kind != TrackKind::Audio; });
  push(0x00, second_byte());
  push(0x18, data ? 0x41 : 0x21);
  push(0x19);
  push(0x19);
  push(0x20);
}

// ---- commands ----

void CdDrive::execute(std::int64_t time) {
  ready_ = true;
  parameter_count_ = 0;
  event_ = Event::None;
  switch (function()) {
  case kSeek:
    clear_status();
    audio_ = Audio::Idle;
    next_ = std::max(sector_parameter(0), 0);
    if (wants_status() && !push_not_ready()) {
      push_state();
      raise_if_asked();
    }
    // Ready for another command while the head moves: Lemmings 2 waits for that inside its interrupt.
    schedule(Event::SeekDone, time + std::max(seek_time(next_), kShortestSeekCommand));
    busy_until_ = event_time_;
    position_ = next_;
    break;
  case kReadMode1:
  case kReadMode2:
  case kReadRaw: start_read(time); break;
  case kPlay: start_audio(time); break;
  case kReadContents:
    // Without the status flag the contents come at once: Shadow of the Beast 2.
    clear_status();
    if (disc_ == nullptr || (wants_status() && push_not_ready())) {
      break;
    }
    if (wants_status()) {
      push(0x00, second_byte());
    }
    push_contents();
    raise_if_asked();
    break;
  case kReadPosition:
    if (wants_status() && !push_not_ready()) {
      push_position();
      raise_if_asked();
    }
    break;
  case kDiscType:
    if (wants_status()) {
      if (!push_not_ready()) {
        if (parameters_[0] == 3) {
          push_disc_type();
        } else {
          push(0x00, second_byte());
        }
      }
      raise_if_asked();
    }
    break;
  case kGetState:
    if (wants_status()) {
      const bool changed = disc_ != nullptr && disc_changed_;
      push_state();
      if (changed) {
        push(0x00, second_byte()); // Linux waits for this after the news of a changed disc
        repeated_state_ = true;
      }
      raise_if_asked();
    }
    break;
  case kSetAudio:
    // Chase HQ sends it without the status flag and must get none.
    if (wants_status()) {
      push_state();
      raise_if_asked();
    }
    break;
  case kStop:
    if (playing()) {
      ready_ = false;
      schedule(Event::StopDone, time + kStopTime);
    } else {
      stop_audio();
    }
    break;
  case kPause:
    // Whether or not it was asked for a status: Chase HQ.
    if (playing()) {
      audio_ = Audio::Paused;
    }
    if (wants_status() && !push_not_ready()) {
      push(0x00, 1);
      push(0x12);
      raise_if_asked();
    }
    break;
  case kResume:
    if (audio_ == Audio::Paused) {
      audio_ = Audio::Playing;
    }
    if (wants_status() && !push_not_ready()) {
      push(0x00);
      push(0x13);
      raise_if_asked();
    }
    break;
  case kUnknown:
    if (parameters_[1] == 0x5F && parameters_[2] == 0xFC) { // Windows 95's driver
      push(0x00);
      push(0x1F, 0x5F, 0xFC, 0x01);
    } else {
      push(0x21);
    }
    raise_if_asked();
    break;
  default: break;
  }
}

void CdDrive::stop_audio() {
  clear_status();
  audio_ = Audio::Idle;
  if (!push_not_ready()) {
    push(0x00);
    push(0x11);
    push(0x00, 0x0D);
  }
  raise_if_asked();
}

void CdDrive::start_audio(std::int64_t time) {
  clear_status(); // or Chase HQ hangs
  if (disc_ == nullptr) {
    push(0x21, 9);
    raise_if_asked();
    return;
  }
  audio_first_ = std::clamp(sector_parameter(0), 0, disc_->leadout());
  audio_last_ = std::min(sector_parameter(3), disc_->leadout() - 1);
  audio_repeats_ = parameters_[6] == 1;
  audio_starts_ = time + seek_time(audio_first_);
  position_ = audio_first_;
  sample_ = 0;
  audio_ = audio_last_ >= audio_first_ ? Audio::Playing : Audio::Idle;
  if (wants_status()) {
    push_state();
    status_flag_ = true;
    if (wants_interrupt() && status_enabled_) {
      interrupt_ = true;
    }
  }
}

void CdDrive::start_read(std::int64_t time) {
  audio_ = Audio::Idle;
  if (disc_ == nullptr) {
    push(0x21, 9);
    raise_if_asked();
    return;
  }
  next_ = sector_parameter(0);
  last_ = sector_parameter(3);
  if (next_ > last_ || next_ < 0) {
    push(0x21, 1);
    raise_if_asked();
    return;
  }
  // Whether or not a status was asked for: the model 2F's ROM and Shadow of the Beast.
  push(0x00, second_byte());
  raise();
  ready_ = false;
  passes_ = time + seek_time(next_) + kTicksPerSecond / sectors_per_second_;
  schedule(Event::SectorIn, passes_);
  busy_until_ = passes_;
}

void CdDrive::read_sector() {
  sector_bytes_ = function() == kReadRaw ? static_cast<int>(kRawSectorBytes) : static_cast<int>(kDataSectorBytes);
  if (function() == kReadMode2) {
    sector_bytes_ = 2336;
  }
  if (disc_ == nullptr) {
    sector_.fill(0);
    return;
  }
  if (function() == kReadMode1) {
    if (!disc_->read_data(next_, std::span(sector_).first<kDataSectorBytes>())) {
      sector_.fill(0);
    }
    return;
  }
  std::array<std::uint8_t, kRawSectorBytes> raw{};
  (void)disc_->read_raw(next_, raw);
  const std::size_t skip = function() == kReadMode2 ? 16 : 0;
  std::copy(raw.begin() + static_cast<std::ptrdiff_t>(skip), raw.end(), sector_.begin());
}

// A sector has passed the head, or there are no more to read.
void CdDrive::sector_in(std::int64_t time) {
  if (next_ > last_) {
    ready_ = true;
    clear_status();
    push(0x06);
    if (wants_status()) {
      status_flag_ = true;
      if (wants_interrupt() && status_enabled_) {
        interrupt_ = true;
      }
    } else {
      status_flag_ = false;
    }
    return;
  }
  if (interrupt_ && end_flag_) {
    // Shadow of the Beast 2's interrupt routine counts on the two kinds taking turns, so the news of a sector waits for
    // the last one's end to be taken.
    schedule(Event::SectorIn, time + kRetryTime);
    return;
  }
  read_sector();
  position_ = next_;
  push(0x22);
  status_flag_ = true;
  if (wants_status() && wants_interrupt() && status_enabled_) {
    interrupt_ = true;
  }
  end_flag_ = false;
  schedule(Event::DataLost, time + kLostDataTime);
}

void CdDrive::sector_taken(std::int64_t time) {
  sector_waiting_ = false;
  dma_transfer_ = false;
  end_transfer(time);
}

void CdDrive::end_transfer(std::int64_t time) {
  end_flag_ = true;
  if (end_enabled_) {
    interrupt_ = true;
  }
  ++next_;
  // The disc has gone on turning. One that the program was too slow for has to come round again.
  const std::int64_t sector_time = kTicksPerSecond / sectors_per_second_;
  passes_ += sector_time;
  if (passes_ < time - sector_time) {
    passes_ = time + sector_time;
  }
  const bool more = next_ <= last_;
  schedule(Event::SectorIn, more ? std::max(passes_, time + kNotifyTime) : time + kNotifyTime);
  busy_until_ = event_time_;
}

void CdDrive::run_to(std::int64_t time) {
  while (next_event() <= time) {
    const Event event = event_;
    const std::int64_t at = event_time_;
    event_ = Event::None;
    switch (event) {
    case Event::Execute: execute(at); break;
    case Event::SeekDone:
      if (wants_status()) {
        push(0x04);
        raise_if_asked();
      }
      break;
    case Event::SectorIn: sector_in(at); break;
    case Event::DataLost:
      // The program never asked for the sector: Shadow of the Beast 2 ends a read this way.
      clear_status();
      push(0x21, 0x0F);
      status_flag_ = false;
      if (wants_status() && wants_interrupt() && status_enabled_) {
        raise();
      }
      ready_ = true;
      end_flag_ = false;
      break;
    case Event::TransferDone: sector_waiting_ = true; break;
    case Event::StopDone:
      ready_ = true;
      stop_audio();
      break;
    case Event::None: break;
    }
  }
}

// ---- audio ----

void CdDrive::play_to(std::int64_t time, devices::StereoSynth& synth, std::int64_t frame_start,
                      std::int64_t ticks_per_clock, int left_gain, int right_gain) {
  const std::int64_t end = clocks_at(time, kSampleRate);
  if (!playing() && left_ == 0 && right_ == 0) {
    samples_ = std::max(samples_, end);
    return;
  }
  for (; samples_ < end; ++samples_) {
    const std::int64_t at = time_of_clock(samples_ + 1, kSampleRate);
    int left = 0;
    int right = 0;
    if (playing() && at >= audio_starts_) {
      if (loaded_ != position_) {
        loaded_ = position_;
        const auto* track = disc_->track_at(position_);
        if (track == nullptr || track->kind != TrackKind::Audio || !disc_->read_raw(position_, audio_sector_)) {
          audio_sector_.fill(0);
        }
      }
      const auto* data = audio_sector_.data() + static_cast<std::ptrdiff_t>(sample_) * 4;
      left = static_cast<std::int16_t>(data[0] | data[1] << 8) * left_gain / 256;
      right = static_cast<std::int16_t>(data[2] | data[3] << 8) * right_gain / 256;
      if (++sample_ == kSamplesPerSector) {
        sample_ = 0;
        if (++position_ > audio_last_) {
          if (audio_repeats_) {
            position_ = audio_first_;
            audio_starts_ = at + kShortestSeek;
          } else {
            position_ = audio_last_;
            audio_ = Audio::Idle;
          }
        }
      }
    }
    if (left != left_ || right != right_) {
      synth.add_delta(static_cast<std::uint32_t>(std::max<std::int64_t>(at / ticks_per_clock - frame_start, 0)),
                      left - left_, right - right_);
      left_ = left;
      right_ = right;
    }
  }
}

void CdDrive::sync_state(emu::StateArchive& archive) {
  archive.section("cd_drive", 1, [&] {
    archive.sync("disc_changed", disc_changed_);
    archive.sync("repeated_state", repeated_state_);
    archive.sync("status_flag", status_flag_);
    archive.sync("end_flag", end_flag_);
    archive.sync("status_enabled", status_enabled_);
    archive.sync("end_enabled", end_enabled_);
    archive.sync("interrupt", interrupt_);
    archive.sync("port_transfer", port_transfer_);
    archive.sync("dma_transfer", dma_transfer_);
    archive.sync("ready", ready_);
    archive.sync("command_waiting", command_waiting_);
    archive.sync("command", command_);
    archive.sync_array("parameters", std::span(parameters_));
    archive.sync("parameter_count", parameter_count_);
    archive.sync_array("status", std::span(status_));
    archive.sync("status_head", status_head_);
    archive.sync("status_count", status_count_);
    archive.sync("event", event_);
    archive.sync("event_time", event_time_);
    archive.sync("busy_until", busy_until_);
    archive.sync("position", position_);
    archive.sync("next", next_);
    archive.sync("last", last_);
    archive.sync("passes", passes_);
    archive.sync_array("sector", std::span(sector_));
    archive.sync("sector_bytes", sector_bytes_);
    archive.sync("sector_position", sector_position_);
    archive.sync("sector_waiting", sector_waiting_);
    archive.sync("audio", audio_);
    archive.sync("audio_first", audio_first_);
    archive.sync("audio_last", audio_last_);
    archive.sync("audio_repeats", audio_repeats_);
    archive.sync("audio_starts", audio_starts_);
    archive.sync("samples", samples_);
    archive.sync("sample", sample_);
    archive.sync("left", left_);
    archive.sync("right", right_);
  });
  if (archive.is_reading()) {
    loaded_ = -1;
  }
}

} // namespace vitrine::cores::fmtowns
