// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/atapi_drive/atapi_drive.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace vitrine::devices {
namespace {

using optical::CdTrack;
using optical::kLeadInFrames;
using optical::Msf;
using optical::TrackKind;

enum Status : std::uint8_t {
  kBusy = 0x80,
  kReady = 0x40,
  kSeekDone = 0x10,
  kDataRequest = 0x08,
  kFailed = 0x01,
};
// The interrupt reason.
constexpr std::uint8_t kForCommand = 0x01;
constexpr std::uint8_t kToSystem = 0x02;

constexpr std::uint8_t kAborted = 0x04;

enum Sense : int { kNotReady = 2, kIllegalRequest = 5, kUnitAttention = 6 };
constexpr int kInvalidCommand = 0x20;
constexpr int kOutOfRange = 0x21;
constexpr int kInvalidField = 0x24;
constexpr int kMediaChanged = 0x28;
constexpr int kNoDisc = 0x3A;
constexpr int kWrongTrack = 0x64;

enum AudioStatus : std::uint8_t { kPlaying = 0x11, kPaused = 0x12, kCompleted = 0x13, kNoAudio = 0x15 };

constexpr std::int64_t kShortTime = 50;
constexpr std::int64_t kPacketTime = 200; // to look at a packet
constexpr std::int64_t kSectorTime = 1'000'000 / (75 * 4);
constexpr std::int64_t kAudioFrameTime = 1'000'000 / 75; // 13333.3; every third is one longer
constexpr std::int64_t kShortestSeek = 60'000;
constexpr std::int64_t kFullSeek = 280'000;
constexpr std::int32_t kFullDisc = 333'000; // 74 minutes

constexpr int kLeadOutTrack = 0xAA;

int from_bytes(const std::uint8_t* bytes, int count) {
  std::uint32_t value = 0;
  for (int i = 0; i < count; ++i) {
    value = value << 8 | bytes[i];
  }
  return static_cast<int>(value);
}

int control_bits(const CdTrack& track) { return track.kind == TrackKind::Audio ? 0x10 : 0x14; }

} // namespace

void AtapiDrive::insert(const optical::CdImage* disc) {
  disc_ = disc;
  attention_ = true;
  stop_audio();
  audio_status_ = kNoAudio;
  address_ = 0;
}

void AtapiDrive::put_signature() {
  reason_ = 1;
  sector_ = 1;
  count_low_ = 0x14; // by which a system tells a packet device from a disk
  count_high_ = 0xEB;
  head_ &= 0x10;
}

void AtapiDrive::reset() {
  error_ = 1;
  features_ = 0;
  head_ = 0;
  put_signature();
  command_ = 0;
  phase_ = Phase::kIdle;
  ready_ = data_request_ = failed_ = interrupt_ = false;
  position_ = block_ = filled_ = 0;
  event_ = kNever;
  attention_ = true;
  stop_audio();
}

std::uint8_t AtapiDrive::status() const {
  if (!selected()) {
    return 0;
  }
  if (phase_ == Phase::kCommand || phase_ == Phase::kWorking || phase_ == Phase::kEnding) {
    return kBusy;
  }
  return static_cast<std::uint8_t>((ready_ ? kReady | kSeekDone : 0) | (data_request_ ? kDataRequest : 0) |
                                   (failed_ ? kFailed : 0));
}

std::uint8_t AtapiDrive::read(int reg, std::int64_t time) {
  run_to(time);
  if (!selected() && (reg & 7) != 6) {
    return 0;
  }
  switch (reg & 7) {
  case 1:
    return error_;
  case 2:
    return reason_;
  case 3:
    return sector_;
  case 4:
    return count_low_;
  case 5:
    return count_high_;
  case 6:
    return head_;
  case 7:
    interrupt_ = false;
    return status();
  default:
    return static_cast<std::uint8_t>(read_data(time));
  }
}

void AtapiDrive::write(int reg, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (reg & 7) {
  case 0:
    write_data(value, time);
    break;
  case 1:
    features_ = value;
    break;
  case 2:
    reason_ = value;
    break;
  case 3:
    sector_ = value;
    break;
  case 4:
    count_low_ = value;
    break;
  case 5:
    count_high_ = value;
    break;
  case 6:
    head_ = value;
    break;
  default:
    if (selected() || value == 0x90) {
      start_command(value, time);
    }
    break;
  }
}

void AtapiDrive::write_control(std::uint8_t value) {
  if ((control_ & 0x04) != 0 && (value & 0x04) == 0) {
    reset();
  }
  control_ = value;
}

void AtapiDrive::start_command(std::uint8_t command, std::int64_t time) {
  command_ = command;
  interrupt_ = false;
  failed_ = false;
  error_ = 0;
  data_request_ = false;
  position_ = block_ = filled_ = 0;
  left_ = 0;
  phase_ = Phase::kCommand;
  event_ = time + kShortTime;
}

void AtapiDrive::finish(bool failed) {
  failed_ = failed;
  data_request_ = false;
  phase_ = Phase::kIdle;
  ready_ = true;
  event_ = kNever;
  interrupt_ = true;
}

void AtapiDrive::end_command() {
  switch (command_) {
  case 0xA0: // the packet itself, which the first drives ask for without an interrupt
    phase_ = Phase::kPacket;
    data_request_ = true;
    reason_ = kForCommand;
    event_ = kNever;
    ready_ = true;
    break;
  case 0xA1:
    identify();
    finish(false);
    phase_ = Phase::kSending;
    data_request_ = true;
    break;
  case 0x08: // the packet devices' own reset, which leaves no interrupt
    put_signature();
    finish(false);
    interrupt_ = false;
    ready_ = false;
    error_ = 1;
    break;
  case 0x90:
    put_signature();
    finish(false);
    error_ = 1;
    break;
  case 0xE0:
  case 0xE1:
  case 0xE2:
  case 0xE3:
  case 0xE6:
  case 0xEF:
    finish(false);
    break;
  case 0xE5:
    finish(false);
    reason_ = 0xFF;
    break;
  case 0xEC: // which a disk would answer
    put_signature();
    [[fallthrough]];
  default:
    finish(true);
    error_ = kAborted;
    break;
  }
}

void AtapiDrive::run_to(std::int64_t time) {
  while (event_ <= time) {
    const std::int64_t at = event_;
    switch (phase_) {
    case Phase::kCommand:
      end_command();
      break;
    case Phase::kWorking:
      if (left_ > 0 && position_ >= filled_) {
        load_sector(at);
      } else {
        offer();
      }
      break;
    case Phase::kEnding:
      reason_ = kForCommand | kToSystem;
      finish(sense_ != 0);
      error_ = static_cast<std::uint8_t>(sense_ << 4 | (sense_ != 0 ? kAborted : 0));
      break;
    default:
      event_ = kNever;
      break;
    }
  }
  while (audio_event_ <= time) {
    audio_start_ = audio_event_;
    audio_event_ += kAudioFrameTime + (play_address_ % 3 == 0 ? 1 : 0);
    ++play_address_;
    load_audio();
  }
}

// ---- data ----

std::uint16_t AtapiDrive::read_data(std::int64_t time) {
  run_to(time);
  if (phase_ != Phase::kSending || !data_request_) {
    return 0xFFFF;
  }
  const std::uint8_t low = buffer_[position_];
  const std::uint8_t high = position_ + 1 < buffer_.size() ? buffer_[position_ + 1] : std::uint8_t{0};
  position_ += 2;
  if (position_ >= block_) {
    data_request_ = false;
    if (command_ != 0xA0) {
      phase_ = Phase::kIdle;
      return static_cast<std::uint16_t>(low | high << 8);
    }
    if (position_ < filled_) {
      phase_ = Phase::kWorking;
      event_ = time + kShortTime;
    } else if (left_ > 0) {
      phase_ = Phase::kWorking;
      event_ = std::max(media_time_, time + kShortTime);
    } else {
      phase_ = Phase::kEnding;
      event_ = time + kShortTime;
    }
  }
  return static_cast<std::uint16_t>(low | high << 8);
}

void AtapiDrive::write_data(std::uint16_t value, std::int64_t time) {
  run_to(time);
  if (!data_request_) {
    return;
  }
  if (phase_ == Phase::kPacket) {
    packet_[position_] = static_cast<std::uint8_t>(value);
    packet_[position_ + 1] = static_cast<std::uint8_t>(value >> 8);
    position_ += 2;
    if (position_ >= kPacketBytes) {
      data_request_ = false;
      position_ = 0;
      execute(time);
    }
  } else if (phase_ == Phase::kReceiving) {
    buffer_[position_] = static_cast<std::uint8_t>(value);
    buffer_[position_ + 1] = static_cast<std::uint8_t>(value >> 8);
    position_ += 2;
    if (position_ >= filled_) {
      data_request_ = false;
      take_mode_pages();
      phase_ = Phase::kEnding;
      event_ = time + kShortTime;
    }
  }
}

// As many of the buffer's bytes as the system takes at once.
void AtapiDrive::offer() {
  std::uint32_t most = static_cast<std::uint32_t>(count_high_ << 8 | count_low_) & 0xFFFEU;
  if (most == 0) {
    most = 0xFFFE;
  }
  const std::uint32_t bytes = std::min(most, filled_ - position_);
  block_ = position_ + bytes;
  count_low_ = static_cast<std::uint8_t>(bytes);
  count_high_ = static_cast<std::uint8_t>(bytes >> 8);
  reason_ = kToSystem;
  phase_ = Phase::kSending;
  data_request_ = true;
  interrupt_ = true;
  event_ = kNever;
}

void AtapiDrive::answer(std::size_t bytes, std::size_t wanted, std::int64_t time) {
  position_ = 0;
  filled_ = static_cast<std::uint32_t>(std::min(bytes, wanted));
  phase_ = filled_ == 0 ? Phase::kEnding : Phase::kWorking;
  event_ = time + kPacketTime;
}

// ---- packets ----

void AtapiDrive::fail(int key, int code, int qualifier) {
  sense_ = static_cast<std::uint8_t>(key);
  sense_code_ = static_cast<std::uint8_t>(code);
  sense_qualifier_ = static_cast<std::uint8_t>(qualifier);
}

bool AtapiDrive::check_disc(bool attention) {
  if (disc_ == nullptr) {
    attention_ = false;
    fail(kNotReady, kNoDisc);
    return false;
  }
  if (attention && attention_) {
    attention_ = false;
    fail(kUnitAttention, kMediaChanged);
    return false;
  }
  return true;
}

std::int64_t AtapiDrive::seek_time(std::int32_t address) {
  const std::int64_t distance = std::abs(address - address_);
  address_ = address;
  if (distance == 0) {
    return 0;
  }
  return distance < 16 ? distance * kSectorTime : kShortestSeek + distance * (kFullSeek - kShortestSeek) / kFullDisc;
}

void AtapiDrive::start_reading(std::int32_t address, std::int32_t sectors, int fields, std::int64_t time) {
  if (address < 0 || sectors < 0 || address + sectors > disc_->leadout()) {
    fail(kIllegalRequest, kOutOfRange);
    return;
  }
  stop_audio();
  if (sectors == 0) {
    return;
  }
  // The drive has read on since the last command, if this one follows it.
  const std::int64_t seek = seek_time(address);
  media_time_ = seek == 0 ? std::max(media_time_, time + kPacketTime) : time + kPacketTime + seek + kSectorTime;
  left_ = sectors;
  fields_ = static_cast<std::uint8_t>(fields);
  position_ = filled_ = 0;
  phase_ = Phase::kWorking;
  event_ = media_time_;
}

void AtapiDrive::load_sector(std::int64_t time) {
  constexpr std::size_t kHeader = 12; // after the sync
  constexpr std::size_t kUser = 16;
  const CdTrack* track = disc_->track_at(address_);
  const bool audio = track != nullptr && track->kind == TrackKind::Audio;
  const auto user = std::span(buffer_).first<optical::kDataSectorBytes>();
  if (fields_ == 0) {
    if (audio || !disc_->read_data(address_, user)) {
      left_ = 0;
      fail(kIllegalRequest, kWrongTrack);
      phase_ = Phase::kEnding;
      event_ = time;
      return;
    }
    filled_ = optical::kDataSectorBytes;
  } else {
    std::array<std::uint8_t, optical::kRawSectorBytes> whole{};
    (void)disc_->read_raw(address_, whole);
    filled_ = 0;
    const auto take = [&](std::size_t from, std::size_t bytes) {
      std::copy_n(whole.begin() + static_cast<std::ptrdiff_t>(from), bytes,
                  buffer_.begin() + static_cast<std::ptrdiff_t>(filled_));
      filled_ += static_cast<std::uint32_t>(bytes);
    };
    if (audio) {
      take(0, whole.size());
    } else {
      if ((fields_ & 0x80) != 0) {
        take(0, kHeader);
      }
      if ((fields_ & 0x20) != 0) {
        take(kHeader, kUser - kHeader);
      }
      if ((fields_ & 0x10) != 0) {
        take(kUser, optical::kDataSectorBytes);
      }
      if ((fields_ & 0x08) != 0) {
        take(kUser + optical::kDataSectorBytes, whole.size() - kUser - optical::kDataSectorBytes);
      }
    }
  }
  position_ = 0;
  ++address_;
  --left_;
  media_time_ += kSectorTime;
  offer();
}

void AtapiDrive::execute(std::int64_t time) {
  const std::uint8_t command = packet_[0];
  const auto at = [this](int index) { return packet_.data() + index; };
  phase_ = Phase::kEnding;
  event_ = time + kPacketTime;
  if (command != 0x03) {
    fail(0, 0);
  }
  const auto wanted = static_cast<std::size_t>(from_bytes(at(7), 2));
  switch (command) {
  case 0x00: // TEST UNIT READY
    (void)check_disc();
    break;
  case 0x03: { // REQUEST SENSE
    if (sense_ == 0 && attention_ && disc_ != nullptr) {
      (void)check_disc();
    }
    std::fill_n(buffer_.begin(), 18, std::uint8_t{0});
    buffer_[0] = 0x70;
    buffer_[2] = sense_;
    buffer_[7] = 10;
    buffer_[12] = sense_code_;
    buffer_[13] = sense_qualifier_;
    fail(0, 0);
    answer(18, packet_[4], time);
    break;
  }
  case 0x12:
    answer(inquiry(), packet_[4], time);
    break;
  case 0x1B: // START STOP UNIT; the tray stays as it is, being the user's to open
    stop_audio();
    break;
  case 0x1E: // PREVENT MEDIUM REMOVAL
    break;
  case 0x25: // READ CAPACITY
    if (check_disc()) {
      put_address(0, disc_->leadout() - 1, false);
      put_address(4, static_cast<std::int32_t>(optical::kDataSectorBytes), false);
      answer(8, 8, time);
    }
    break;
  case 0x28: // READ (10) and (12)
  case 0xA8:
    if (check_disc()) {
      start_reading(from_bytes(at(2), 4), command == 0x28 ? static_cast<int>(wanted) : from_bytes(at(6), 4), 0, time);
    }
    break;
  case 0xBE: // READ CD, and by time
    if (check_disc()) {
      start_reading(from_bytes(at(2), 4), from_bytes(at(6), 3), packet_[9] & 0xF8, time);
    }
    break;
  case 0xB9:
    if (check_disc()) {
      const std::int32_t from = Msf{packet_[3], packet_[4], packet_[5]}.frames() - kLeadInFrames;
      const std::int32_t to = Msf{packet_[6], packet_[7], packet_[8]}.frames() - kLeadInFrames;
      start_reading(from, to - from, packet_[9] & 0xF8, time);
    }
    break;
  case 0x2B: // SEEK
    if (check_disc()) {
      stop_audio();
      event_ += seek_time(std::clamp(from_bytes(at(2), 4), 0, disc_->leadout() - 1));
    }
    break;
  case 0x42:
    if (check_disc()) {
      answer(position(), wanted, time);
    }
    break;
  case 0x43:
    if (check_disc()) {
      const std::size_t bytes = contents();
      if (bytes == 0) {
        fail(kIllegalRequest, kInvalidField);
      } else {
        answer(bytes, wanted, time);
      }
    }
    break;
  case 0x44: // READ HEADER
    if (check_disc()) {
      buffer_[0] = 1;
      buffer_[1] = buffer_[2] = buffer_[3] = 0;
      put_address(4, from_bytes(at(2), 4), (packet_[1] & 0x02) != 0);
      answer(8, wanted, time);
    }
    break;
  case 0x45: // PLAY AUDIO (10) and (12), and by time
  case 0xA5:
    if (check_disc()) {
      const std::int32_t from = from_bytes(at(2), 4);
      play(from, from + (command == 0x45 ? static_cast<std::int32_t>(wanted) : from_bytes(at(6), 4)), time);
    }
    break;
  case 0x47:
    if (check_disc()) {
      const bool here = packet_[3] == 0xFF && packet_[4] == 0xFF && packet_[5] == 0xFF;
      play(here ? address_ : Msf{packet_[3], packet_[4], packet_[5]}.frames() - kLeadInFrames,
           Msf{packet_[6], packet_[7], packet_[8]}.frames() - kLeadInFrames, time);
    }
    break;
  case 0x4B: // PAUSE and RESUME
    if (check_disc() && (playing_ || paused_)) {
      const bool resume = (packet_[8] & 1) != 0;
      playing_ = resume;
      paused_ = !resume;
      audio_status_ = resume ? kPlaying : kPaused;
      audio_event_ = resume ? time + kPacketTime : kNever;
    }
    break;
  case 0x4E:
    stop_audio();
    break;
  case 0x55: // MODE SELECT
    filled_ = static_cast<std::uint32_t>(std::min(wanted, buffer_.size() - 1) + 1) & ~1U;
    if (wanted != 0) {
      position_ = 0;
      count_low_ = static_cast<std::uint8_t>(filled_);
      count_high_ = static_cast<std::uint8_t>(filled_ >> 8);
      reason_ = 0;
      phase_ = Phase::kReceiving;
      data_request_ = true;
      interrupt_ = true;
      event_ = kNever;
    }
    break;
  case 0x5A: { // MODE SENSE
    const std::size_t bytes = mode_pages();
    if (bytes == 0) {
      fail(kIllegalRequest, kInvalidField);
    } else {
      answer(bytes, wanted, time);
    }
    break;
  }
  case 0xBB: // SET CD SPEED: this one has one speed
    break;
  case 0xBD: // MECHANISM STATUS
    std::fill_n(buffer_.begin(), 8, std::uint8_t{0});
    answer(8, static_cast<std::size_t>(from_bytes(at(8), 2)), time);
    break;
  default:
    fail(kIllegalRequest, kInvalidCommand);
    break;
  }
}

// ---- answers ----

void AtapiDrive::put_address(std::size_t at, std::int32_t address, bool as_time) {
  if (as_time) {
    const Msf time = Msf::from_frames(address);
    buffer_[at] = 0;
    buffer_[at + 1] = time.minute;
    buffer_[at + 2] = time.second;
    buffer_[at + 3] = time.frame;
    return;
  }
  for (std::size_t i = 0; i < 4; ++i) {
    buffer_[at + i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(address) >> (24 - 8 * i));
  }
}

std::size_t AtapiDrive::inquiry() {
  constexpr std::size_t kBytes = 36;
  std::fill_n(buffer_.begin(), kBytes, std::uint8_t{0});
  buffer_[0] = 0x05; // a CD-ROM drive, with discs that come out
  buffer_[1] = 0x80;
  buffer_[3] = 0x21;
  buffer_[4] = kBytes - 5;
  constexpr std::string_view kNames = "VITRINE CD-ROM DRIVE    1.0 ";
  std::copy(kNames.begin(), kNames.end(), buffer_.begin() + 8);
  return kBytes;
}

// READ TOC: the tracks, or the one session there is.
std::size_t AtapiDrive::contents() {
  const bool as_time = (packet_[1] & 0x02) != 0;
  const int format = (packet_[2] & 0x0F) != 0 ? packet_[2] & 0x0F : packet_[9] >> 6;
  const auto place = [as_time](std::int32_t address) { return as_time ? address + kLeadInFrames : address; };
  const auto& tracks = disc_->tracks();
  std::size_t end = 4;
  const auto add = [&](int number, int control, std::int32_t address) {
    buffer_[end] = 0;
    buffer_[end + 1] = static_cast<std::uint8_t>(control);
    buffer_[end + 2] = static_cast<std::uint8_t>(number);
    buffer_[end + 3] = 0;
    put_address(end + 4, place(address), as_time);
    end += 8;
  };
  if (format == 1) {
    add(tracks.front().number, control_bits(tracks.front()), tracks.front().start);
    buffer_[2] = buffer_[3] = 1;
  } else if (format == 0) {
    const int first = packet_[6];
    if (first > tracks.back().number && first != kLeadOutTrack) {
      return 0;
    }
    for (const CdTrack& track : tracks) {
      if (track.number >= first) {
        add(track.number, control_bits(track), track.start);
      }
    }
    add(kLeadOutTrack, control_bits(tracks.back()), disc_->leadout());
    buffer_[2] = static_cast<std::uint8_t>(tracks.front().number);
    buffer_[3] = static_cast<std::uint8_t>(tracks.back().number);
  } else {
    return 0;
  }
  buffer_[0] = static_cast<std::uint8_t>((end - 2) >> 8);
  buffer_[1] = static_cast<std::uint8_t>(end - 2);
  return end;
}

// READ SUB-CHANNEL.
std::size_t AtapiDrive::position() {
  std::fill_n(buffer_.begin(), 24, std::uint8_t{0});
  buffer_[1] = audio_status_;
  if (audio_status_ == kCompleted) {
    audio_status_ = kNoAudio; // told once
  }
  if ((packet_[2] & 0x40) == 0) {
    return 4;
  }
  const int format = packet_[3];
  buffer_[4] = static_cast<std::uint8_t>(format);
  if (format != 1) {
    buffer_[3] = 20; // no catalogue number, nor any recording's
    return 24;
  }
  const bool as_time = (packet_[1] & 0x02) != 0;
  const std::int32_t here = playing_ || paused_ ? play_address_ : address_;
  const optical::QSubcode q = disc_->subcode_q(here);
  buffer_[3] = 12;
  buffer_[5] = static_cast<std::uint8_t>(0x10 | q.control);
  buffer_[6] = q.track;
  buffer_[7] = q.index;
  put_address(8, as_time ? here + kLeadInFrames : here, as_time);
  put_address(12, q.relative.frames(), as_time);
  return 16;
}

std::size_t AtapiDrive::mode_page(int page, std::size_t at) {
  const auto put = [&](std::initializer_list<int> bytes) {
    std::size_t place = at;
    for (const int byte : bytes) {
      buffer_[place++] = static_cast<std::uint8_t>(byte);
    }
    return bytes.size();
  };
  switch (page) {
  case 0x01: // errors: how often to try again
    return put({0x01, 0x06, 0x00, 0x05, 0, 0, 0, 0});
  case 0x0D: // the CD's: seconds in a minute, frames in a second
    return put({0x0D, 0x06, 0x00, 0x0D, 0, 60, 0, 75});
  case 0x0E: // the audio outputs
    return put({0x0E, 0x0E, 0x04, 0, 0, 0, 0, 75, ports_[0], ports_[1], ports_[2], ports_[3], 0, 0, 0, 0});
  case 0x2A: // what it can do: play audio, read by READ CD, a tray, and 706 KB a second
    return put(
        {0x2A, 0x12, 0x00, 0x00, 0x01, 0x03, 0x29, 0x03, 0x02, 0xC2, 0x01, 0x00, 0x00, 0x80, 0x02, 0xC2, 0, 0, 0, 0});
  default:
    return 0;
  }
}

std::size_t AtapiDrive::mode_pages() {
  constexpr std::size_t kHead = 8;
  constexpr std::array<int, 4> kPages{0x01, 0x0D, 0x0E, 0x2A};
  const int wanted = packet_[2] & 0x3F;
  std::fill_n(buffer_.begin(), kHead, std::uint8_t{0});
  std::size_t end = kHead;
  for (const int page : kPages) {
    if (wanted == page || wanted == 0x3F) {
      end += mode_page(page, end);
    }
  }
  if (end == kHead) {
    return 0;
  }
  buffer_[1] = static_cast<std::uint8_t>(end - 2);
  const bool audio = disc_ != nullptr && disc_->tracks().front().kind == TrackKind::Audio;
  buffer_[2] = static_cast<std::uint8_t>(disc_ == nullptr ? 0x70 : audio ? 0x02 : 0x01);
  return end;
}

void AtapiDrive::take_mode_pages() {
  for (std::size_t at = 8; at + 2 <= filled_;) {
    const std::size_t bytes = std::size_t{buffer_[at + 1]} + 2;
    if ((buffer_[at] & 0x3F) == 0x0E && at + 12 <= filled_) {
      std::copy_n(buffer_.begin() + static_cast<std::ptrdiff_t>(at) + 8, ports_.size(), ports_.begin());
    }
    at += bytes;
  }
}

// ---- audio ----

void AtapiDrive::play(std::int32_t from, std::int32_t to, std::int64_t time) {
  const CdTrack* track = from >= 0 ? disc_->track_at(from) : nullptr;
  if (track == nullptr || to > disc_->leadout()) {
    fail(kIllegalRequest, kOutOfRange);
    return;
  }
  if (track->kind != TrackKind::Audio) {
    fail(kIllegalRequest, kWrongTrack);
    return;
  }
  stop_audio();
  if (to <= from) {
    return;
  }
  play_address_ = from - 1;
  play_end_ = to;
  playing_ = true;
  audio_status_ = kPlaying;
  audio_event_ = time + kPacketTime + seek_time(from);
}

void AtapiDrive::stop_audio() {
  if (playing_ || paused_) {
    address_ = std::max(play_address_, 0);
    audio_status_ = kNoAudio;
  }
  playing_ = paused_ = false;
  audio_event_ = kNever;
}

void AtapiDrive::load_audio() {
  if (disc_ == nullptr || play_address_ >= play_end_) {
    stop_audio();
    audio_status_ = kCompleted;
    return;
  }
  std::array<std::uint8_t, optical::kRawSectorBytes> bytes{};
  const CdTrack* track = disc_->track_at(play_address_);
  if (track != nullptr && track->kind == TrackKind::Audio) {
    (void)disc_->read_raw(play_address_, bytes);
  }
  const auto sample = [&bytes](std::size_t index) {
    return static_cast<std::int16_t>(bytes[index * 2] | bytes[index * 2 + 1] << 8);
  };
  for (std::size_t pair = 0; pair < kSamplesPerFrame; ++pair) {
    for (std::size_t output = 0; output < 2; ++output) {
      const int channel = ports_[output * 2] & 3;
      const int left = (channel & 1) != 0 ? sample(pair * 2) : 0;
      const int right = (channel & 2) != 0 ? sample(pair * 2 + 1) : 0;
      const int mixed = channel == 3 ? (left + right) / 2 : left + right;
      samples_[pair * 2 + output] = static_cast<std::int16_t>(mixed * ports_[output * 2 + 1] / 255);
    }
  }
  ++audio_frames_;
}

std::span<const std::int16_t> AtapiDrive::audio() const {
  return playing_ ? std::span<const std::int16_t>(samples_) : std::span<const std::int16_t>{};
}

// IDENTIFY PACKET DEVICE.
void AtapiDrive::identify() {
  std::fill_n(buffer_.begin(), 512, std::uint8_t{0});
  const auto word = [this](std::size_t index, int value) {
    buffer_[index * 2] = static_cast<std::uint8_t>(value);
    buffer_[index * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  const auto text = [this](std::size_t index, std::size_t bytes, std::string_view value) {
    for (std::size_t i = 0; i < bytes; ++i) {
      buffer_[index * 2 + (i ^ 1)] = static_cast<std::uint8_t>(i < value.size() ? value[i] : ' ');
    }
  };
  word(0, 0x8580); // a CD-ROM drive, packets of 12 bytes, asked for within 3 ms
  text(10, 20, "1");
  text(23, 8, "1.0");
  text(27, 40, "VITRINE CD-ROM DRIVE");
  word(49, 0x0200);
  word(51, 0x0200);
  word(53, 1);
  position_ = 0;
  block_ = filled_ = 512;
}

void AtapiDrive::sync_state(emu::StateArchive& archive) {
  archive.section("AtapiDrive", 1, [&] {
    archive.sync("error", error_);
    archive.sync("features", features_);
    archive.sync("reason", reason_);
    archive.sync("sector", sector_);
    archive.sync("count_low", count_low_);
    archive.sync("count_high", count_high_);
    archive.sync("head", head_);
    archive.sync("control", control_);
    archive.sync("command", command_);
    archive.sync("phase", phase_);
    archive.sync("ready", ready_);
    archive.sync("data_request", data_request_);
    archive.sync("failed", failed_);
    archive.sync("interrupt", interrupt_);
    archive.sync_array("packet", std::span(packet_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("block", block_);
    archive.sync("filled", filled_);
    archive.sync("event", event_);
    archive.sync("sense", sense_);
    archive.sync("sense_code", sense_code_);
    archive.sync("sense_qualifier", sense_qualifier_);
    archive.sync("attention", attention_);
    archive.sync("address", address_);
    archive.sync("left", left_);
    archive.sync("fields", fields_);
    archive.sync("media_time", media_time_);
    archive.sync("playing", playing_);
    archive.sync("paused", paused_);
    archive.sync("audio_status", audio_status_);
    archive.sync("play_address", play_address_);
    archive.sync("play_end", play_end_);
    archive.sync("audio_event", audio_event_);
    archive.sync("audio_start", audio_start_);
    archive.sync("audio_frames", audio_frames_);
    archive.sync_array("samples", std::span(samples_));
    archive.sync_array("ports", std::span(ports_));
  });
}

} // namespace vitrine::devices
