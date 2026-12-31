// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Damian Rogers
// Derived from: MAME @ db241df3f0 src/devices/bus/nscsi/pcfxcd.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/nec_cd_fx/nec_cd_fx.h"

#include <algorithm>
#include <cstdlib>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr int kFramesASecond = 75;
constexpr int kSectorsASecond = 2 * kFramesASecond;
constexpr int kBytesASecond = 1'500'000; // GMAKER's hardware manual
constexpr std::uint32_t kReadAhead = 32; // sectors
constexpr int kSamplesASector = static_cast<int>(optical::kRawSectorBytes / 4);
constexpr int kSamplesASymbol = 6;
constexpr int kPhaseBytes = 4; // a change of phase, in the time of so many bytes

constexpr std::uint8_t kCheckCondition = 2;
constexpr std::uint8_t kNotReady = 2, kIllegalRequest = 5, kUnitAttention = 6;
// The codes of GMAKER's list of the drive's commands: some are SCSI-2's, some NEC's own.
constexpr std::uint8_t kLidOpen = 0x0D, kOutOfRange = 0x21, kBadField = 0x24, kNoEjecting = 0x27, kDiscChanged = 0x28,
                       kNotPlaying = 0x2C, kWrongTrack = 0x64;

enum Message : std::uint8_t { kAbort = 0x06, kResetDevice = 0x0C };

enum Command : std::uint8_t {
  kRequestSense = 0x03,
  kRead6 = 0x08,
  kNothing = 0x0D,
  kInquiry = 0x12,
  kModeSelect6 = 0x15,
  kModeSense6 = 0x1A,
  kStartStop = 0x1B,
  kRead10 = 0x28,
  kReadPlace = 0x42,
  kReadHeader = 0x44,
  kPlayTime = 0x47,
  kPlayTracks = 0x48,
  kPauseResume = 0x4B,
  kModeSelect10 = 0x55,
  kModeSense10 = 0x5A,
  kRead12 = 0xA8,
  kSetStart = 0xD8,
  kSetEnd = 0xD9,
  kStill = 0xDA,
  kSetStopTime = 0xDB,
  kEject = 0xDC,
  kReadQ = 0xDD,
  kDirectory = 0xDE,
};

std::size_t command_length(std::uint8_t code) {
  const int group = code >> 5;
  return group == 0 ? 6 : group == 5 ? 12 : 10;
}

std::uint32_t word_at(const std::uint8_t* at) { return static_cast<std::uint32_t>(at[0] << 8 | at[1]); }
std::uint32_t long_at(const std::uint8_t* at) { return word_at(at) << 16 | word_at(at + 2); }

std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); }
int from_bcd(std::uint8_t value) { return (value >> 4) * 10 + (value & 15); }

// Minutes, seconds and frames from the disc's beginning, in BCD.
void put_time(std::uint8_t* at, std::int32_t block) {
  const auto time = optical::Msf::from_frames(std::max(block + optical::kLeadInFrames, 0));
  at[0] = to_bcd(time.minute);
  at[1] = to_bcd(time.second);
  at[2] = to_bcd(time.frame);
}

std::uint8_t control_of(const optical::CdTrack& track) { return track.kind == optical::TrackKind::Audio ? 0 : 4; }

} // namespace

NecCdFx::NecCdFx(std::int64_t clock_hz)
    : second_(clock_hz), sector_(clock_hz / kSectorsASecond), byte_(clock_hz / kBytesASecond) {
  plain_.reset();
}

void NecCdFx::set_disc(const optical::CdImage* disc, bool restored) {
  disc_ = disc != nullptr && !disc->tracks().empty() ? disc : nullptr;
  plain_.set_disc(disc_);
  audio_sector_held_ = INT32_MIN;
  if (!restored) {
    changed_ = disc_ != nullptr;
    abort();
  }
}

void NecCdFx::power_on() {
  reset();
  plain_.reset();
  changed_ = false;
  sense_key_ = sense_code_ = 0;
  head_ = 0;
  audio_from_ = audio_at_ = audio_to_ = 0;
  command_.fill(0);
}

void NecCdFx::reset() {
  busy_ = request_ = attention_ = false;
  phase_ = kDataOut;
  next_event_ = INT64_MAX;
  abort();
}

void NecCdFx::abort() {
  audio_ = Audio::Stopped;
  repeats_ = muted_ = false;
  blocks_ = to_read_ = held_ = 0;
}

// ---- the bus ----

bool NecCdFx::select(std::uint8_t ids, bool attention, std::int64_t clock) {
  if (busy_ || (ids >> kId & 1) == 0) {
    return false;
  }
  busy_ = true;
  attention_ = attention;
  enter(attention ? kMessageOut : kCommand, 1, clock, byte_ * kPhaseBytes);
  return true;
}

// An initiator that has something to say in the middle of a phase gets to say it after the byte under way.
void NecCdFx::set_attention(bool on, std::int64_t clock) {
  attention_ = on;
  if (on && busy_ && !request_ && next_event_ != INT64_MAX && phase_ != kMessageOut) {
    enter(kMessageOut, 1, clock, byte_ * kPhaseBytes);
  }
}

void NecCdFx::enter(Phase phase, std::size_t length, std::int64_t clock, std::int64_t delay) {
  phase_ = phase;
  position_ = 0;
  length_ = static_cast<std::uint32_t>(length);
  request_ = false;
  next_event_ = clock + delay;
}

void NecCdFx::run_to(std::int64_t clock) {
  if (clock >= next_event_) {
    next_event_ = INT64_MAX;
    request_ = busy_;
  }
}

std::uint8_t NecCdFx::data() const {
  switch (phase_) {
  case kDataIn:
    return position_ < length_ ? buffer_[position_] : std::uint8_t{0};
  case kStatus:
    return status_;
  default:
    return 0; // the one message in is that the command is done
  }
}

void NecCdFx::acknowledge(std::uint8_t value) {
  if (!request_) {
    return;
  }
  request_ = false;
  if (phase_ == kCommand) {
    command_[position_] = value;
    if (position_ == 0) {
      length_ = static_cast<std::uint32_t>(command_length(value));
    }
  } else if (phase_ == kDataOut) {
    buffer_[position_] = value;
  } else if (phase_ == kMessageOut) {
    message_ = value;
  }
  ++position_;
}

void NecCdFx::release_acknowledge(std::int64_t clock) {
  if (!busy_ || request_ || next_event_ != INT64_MAX) {
    return;
  }
  if (attention_ && phase_ != kMessageOut) {
    enter(kMessageOut, 1, clock, byte_ * kPhaseBytes);
  } else if (position_ < length_) {
    next_event_ = clock + byte_;
  } else {
    advance_phase(clock);
  }
}

void NecCdFx::advance_phase(std::int64_t clock) {
  switch (phase_) {
  case kMessageOut:
    if (message_ == kAbort || message_ == kResetDevice) {
      reset();
    } else if (attention_) {
      enter(kMessageOut, 1, clock, byte_);
    } else {
      enter(kCommand, 1, clock, byte_ * kPhaseBytes);
    }
    break;
  case kCommand:
    execute(clock);
    break;
  case kDataIn:
    if (blocks_ != 0) {
      send_sector(clock);
    } else {
      good(clock);
    }
    break;
  case kDataOut: // MODE SELECT's parameters, of which none changes what the drive does here
    good(clock);
    break;
  case kStatus:
    enter(kMessageIn, 1, clock, byte_ * kPhaseBytes);
    break;
  case kMessageIn:
    busy_ = false;
    phase_ = kDataOut;
    break;
  }
}

// ---- answers ----

void NecCdFx::finish(std::uint8_t status, std::int64_t clock) {
  status_ = status;
  enter(kStatus, 1, clock, byte_ * kPhaseBytes);
}

void NecCdFx::fail(std::uint8_t key, std::uint8_t code, std::int64_t clock) {
  sense_key_ = key;
  sense_code_ = code;
  finish(kCheckCondition, clock);
}

void NecCdFx::reply(std::span<const std::uint8_t> bytes, std::size_t limit, std::int64_t clock) {
  const std::size_t count = least(bytes.size(), limit, buffer_.size());
  if (count == 0) {
    good(clock);
    return;
  }
  std::copy_n(bytes.begin(), count, buffer_.begin());
  enter(kDataIn, count, clock, byte_ * kPhaseBytes);
}

// ---- commands ----

void NecCdFx::execute(std::int64_t clock) {
  blocks_ = to_read_ = held_ = 0; // a new command ends a read
  const std::uint8_t code = command_[0];
  if (code == kRequestSense) {
    std::array<std::uint8_t, 18> sense{0x70};
    sense[2] = sense_key_;
    sense[7] = static_cast<std::uint8_t>(sense.size() - 8);
    sense[12] = sense_code_;
    sense_key_ = sense_code_ = 0;
    reply(sense, command_[4], clock);
    return;
  }
  if (disc_ == nullptr && code != kInquiry) { // a new disc is only told of once it is in
    fail(kNotReady, kLidOpen, clock);
    return;
  }
  if (changed_) {
    changed_ = false;
    fail(kUnitAttention, kDiscChanged, clock);
    return;
  }

  switch (code) {
  case kInquiry: { // programs look for this very drive by it
    constexpr std::array<std::uint8_t, 36> kDrive{0x05, 0x80, 0x02, 0x00, 0x1F, 0,   0,   0,   'N', 'E', 'C', ' ',
                                                  ' ',  ' ',  ' ',  ' ',  'C',  'D', '-', 'R', 'O', 'M', ' ', 'D',
                                                  'R',  'I',  'V',  'E',  ':',  'F', 'X', ' ', '1', '.', '0', ' '};
    reply(kDrive, command_[4], clock);
    break;
  }
  case kRead6:
    read((command_[1] & 0x1FU) << 16 | word_at(&command_[2]), command_[4] == 0 ? 256U : command_[4], clock);
    break;
  case kRead10:
    read(long_at(&command_[2]), word_at(&command_[7]), clock);
    break;
  case kRead12:
    read(long_at(&command_[2]), long_at(&command_[6]), clock);
    break;
  case kReadHeader:
    read_header(clock);
    break;
  case kReadPlace:
    read_place(clock);
    break;
  case kPlayTime: {
    const auto time = [](const std::uint8_t* at) {
      return (at[0] * 60 + at[1]) * kFramesASecond + at[2] - optical::kLeadInFrames;
    };
    play_track(time(&command_[3]), time(&command_[6]), clock);
    break;
  }
  case kPlayTracks: { // up to the last one's beginning
    const int first = command_[4], last = command_[7];
    if (first == 0 || last < first || track_start(first) < 0) {
      fail(kIllegalRequest, kBadField, clock);
    } else {
      const std::int32_t end = track_start(last);
      play_track(track_start(first), end < 0 ? disc_->leadout() : end, clock);
    }
    break;
  }
  case kPauseResume:
    if ((command_[8] & 1) == 0) {
      pause(Audio::Paused, clock);
    } else if (audio_ == Audio::Stopped) {
      fail(kIllegalRequest, kNotPlaying, clock);
    } else {
      audio_ = Audio::Playing;
      good(clock);
    }
    break;
  case kStartStop:
    start_or_stop(clock);
    break;
  case kSetStart:
    set_start(clock);
    break;
  case kSetEnd:
    set_end(clock);
    break;
  case kStill:
    pause(Audio::Still, clock);
    break;
  case kNothing:
  case kSetStopTime:
    good(clock);
    break;
  case kEject:
    fail(kIllegalRequest, kNoEjecting, clock);
    break;
  case kReadQ:
    read_q(clock);
    break;
  case kDirectory:
    read_directory(clock);
    break;
  default:
    execute_plain(clock);
    break;
  }
}

// SCSI-2's commands that this drive answers as any other does.
void NecCdFx::execute_plain(std::int64_t clock) {
  std::array<std::uint8_t, AtapiCd::kPacket> packet{};
  std::copy_n(command_.begin(), command_length(command_[0]), packet.begin());
  if (command_[0] == kModeSense6) {
    packet = {kModeSense10, 0, command_[2], 0, 0, 0, 0, 1, 0};
  } else if (command_[0] == kModeSelect6 || command_[0] == kModeSelect10) {
    const std::uint32_t size = command_[0] == kModeSelect6 ? command_[4] : word_at(&command_[7]);
    if (size == 0) {
      good(clock);
    } else if (size > buffer_.size()) {
      fail(kIllegalRequest, kBadField, clock);
    } else {
      enter(kDataOut, size, clock, byte_ * kPhaseBytes);
    }
    return;
  }
  auto result = plain_.execute(packet);
  if (!result.good && plain_.sense_key() == kUnitAttention) { // it has its own word for a new disc
    result = plain_.execute(packet);
  }
  if (!result.good) {
    const std::array<std::uint8_t, AtapiCd::kPacket> why{kRequestSense, 0, 0, 0, 18};
    plain_.execute(why);
    fail(plain_.data()[2], plain_.data()[12], clock);
    return;
  }
  if (command_[0] == kModeSense6) { // a shorter header, and the size of a block
    const auto pages = plain_.data().subspan(8);
    std::array<std::uint8_t, 128> answer{};
    std::size_t size = 4;
    answer[1] = plain_.data()[2];
    if ((command_[1] & 0x08) == 0) {
      answer[3] = 8;
      answer[4 + 6] = optical::kDataSectorBytes >> 8;
      size += 8;
    }
    const std::size_t count = std::min(pages.size(), answer.size() - size);
    std::copy_n(pages.begin(), count, answer.begin() + static_cast<std::ptrdiff_t>(size));
    size += count;
    answer[0] = static_cast<std::uint8_t>(size - 1);
    reply(std::span(answer).first(size), command_[4], clock);
    return;
  }
  reply(plain_.data(), plain_.data().size(), clock);
}

// ---- data ----

void NecCdFx::read(std::uint32_t block, std::uint32_t count, std::int64_t clock) {
  // Nothing says how long its heads take. These are an ordinary drive's of the time: 60 ms to the next track or so,
  // 300 ms from edge to edge.
  constexpr int kShortest = 60, kWholeWay = 240, kPart = 1024, kMilliseconds = 1000;
  audio_ = Audio::Stopped;
  const auto end = static_cast<std::uint32_t>(disc_->leadout());
  if (block >= end || count > end - block) {
    fail(kIllegalRequest, kOutOfRange, clock);
    return;
  }
  if (count == 0) {
    good(clock);
    return;
  }
  const auto target = static_cast<std::int32_t>(block);
  const optical::CdTrack* track = disc_->track_at(target);
  if (track != nullptr && track->kind == optical::TrackKind::Audio) {
    fail(kIllegalRequest, kWrongTrack, clock);
    return;
  }
  std::int64_t seek = 0;
  if (target < head_ || target > head_ + static_cast<std::int32_t>(kReadAhead)) {
    const int way = std::abs(optical::head_radius(target) - optical::head_radius(head_));
    seek = second_ * (kShortest * kPart + std::int64_t{way} * kWholeWay) / (std::int64_t{kPart} * kMilliseconds);
  }
  block_ = block;
  blocks_ = to_read_ = count;
  held_ = 0;
  read_done_ = clock + seek + sector_;
  send_sector(clock);
}

// How long until the next sector is there. The drive reads on by itself until its memory is full.
std::int64_t NecCdFx::sector_wait(std::int64_t clock) {
  while (to_read_ != 0 && read_done_ <= clock) {
    if (held_ == kReadAhead) { // it goes on now
      read_done_ = clock + sector_;
      break;
    }
    ++held_;
    --to_read_;
    read_done_ += sector_;
  }
  if (held_ != 0) {
    --held_;
    return 0;
  }
  const std::int64_t wait = read_done_ - clock;
  --to_read_;
  read_done_ += sector_;
  return wait;
}

void NecCdFx::send_sector(std::int64_t clock) {
  const std::int64_t wait = sector_wait(clock);
  if (!disc_->read_data(static_cast<std::int32_t>(block_), std::span(buffer_).first<optical::kDataSectorBytes>())) {
    buffer_.fill(0);
  }
  ++block_;
  --blocks_;
  head_ = static_cast<std::int32_t>(block_);
  enter(kDataIn, optical::kDataSectorBytes, clock, std::max(wait, byte_ * kPhaseBytes));
}

void NecCdFx::read_header(std::int64_t clock) {
  const std::uint32_t block = long_at(&command_[2]);
  if (block >= static_cast<std::uint32_t>(disc_->leadout())) {
    fail(kIllegalRequest, kOutOfRange, clock);
    return;
  }
  const auto place = static_cast<std::int32_t>(block);
  const optical::CdTrack* track = disc_->track_at(place);
  if (track == nullptr || track->kind == optical::TrackKind::Audio) {
    fail(kIllegalRequest, kWrongTrack, clock);
    return;
  }
  std::array<std::uint8_t, 8> header{};
  header[0] = track->kind == optical::TrackKind::Mode1 ? 1 : 2;
  if ((command_[1] & 2) != 0) {
    const auto time = optical::Msf::from_frames(place + optical::kLeadInFrames);
    header[5] = time.minute;
    header[6] = time.second;
    header[7] = time.frame;
  } else {
    for (unsigned index = 0; index < 4; ++index) {
      header[4 + index] = static_cast<std::uint8_t>(block >> (24 - index * 8));
    }
  }
  reply(header, word_at(&command_[7]), clock);
}

// ---- sound ----

void NecCdFx::start_or_stop(std::int64_t clock) {
  if ((command_[4] & 2) != 0) {
    fail(kIllegalRequest, kNoEjecting, clock);
  } else if ((command_[4] & 1) != 0) {
    good(clock);
  } else if (audio_ != Audio::Stopped) {
    audio_ = Audio::Stopped;
    good(clock);
  } else {
    fail(kIllegalRequest, kNotPlaying, clock);
  }
}

void NecCdFx::pause(Audio how, std::int64_t clock) {
  if (audio_ == Audio::Stopped) {
    fail(kIllegalRequest, kNotPlaying, clock);
  } else {
    audio_ = how;
    good(clock);
  }
}

void NecCdFx::play(std::int32_t from, std::int32_t to) {
  audio_from_ = audio_at_ = from;
  audio_to_ = to;
  audio_sample_ = 0;
}

// SCSI-2's ways of playing: from here up to there.
void NecCdFx::play_track(std::int32_t from, std::int32_t to, std::int64_t clock) {
  if (from < 0 || to < from || from >= disc_->leadout()) {
    fail(kIllegalRequest, kBadField, clock);
    return;
  }
  const optical::CdTrack* track = disc_->track_at(from);
  if (from != to) {
    if (track == nullptr || track->kind != optical::TrackKind::Audio) {
      fail(kIllegalRequest, kWrongTrack, clock);
      return;
    }
    repeats_ = muted_ = false;
    play(from, to);
    audio_ = Audio::Playing;
  }
  good(clock);
}

std::int32_t NecCdFx::track_start(int number) const {
  for (const optical::CdTrack& track : disc_->tracks()) {
    if (track.number == number) {
      return track.start;
    }
  }
  return -1;
}

std::int32_t NecCdFx::nec_address() const {
  switch (command_[9] >> 6) {
  case 0:
    return static_cast<std::int32_t>(std::uint32_t{command_[3]} << 16 | word_at(&command_[4]));
  case 1:
    return (from_bcd(command_[2]) * 60 + from_bcd(command_[3])) * kFramesASecond + from_bcd(command_[4]) -
           optical::kLeadInFrames;
  case 2: {
    const int number = from_bcd(command_[2]);
    return number == disc_->tracks().back().number + 1 ? disc_->leadout() : track_start(number);
  }
  default:
    return -1;
  }
}

// From here to the disc's end, at once or when it is told to go on.
void NecCdFx::set_start(std::int64_t clock) {
  const std::int32_t from = nec_address();
  if (from < 0 || from > disc_->leadout()) {
    fail(kIllegalRequest, kBadField, clock);
    return;
  }
  repeats_ = muted_ = false;
  play(from, disc_->leadout());
  audio_ = (command_[1] & 1) != 0 ? Audio::Playing : Audio::Paused;
  good(clock);
}

// To there, from where the command before said, and in which way.
void NecCdFx::set_end(std::int64_t clock) {
  constexpr int kMute = 0, kRepeat = 4;
  if (audio_ == Audio::Stopped) {
    fail(kIllegalRequest, kNotPlaying, clock);
    return;
  }
  const std::int32_t to = nec_address();
  if (to < 0) {
    fail(kIllegalRequest, kBadField, clock);
    return;
  }
  const int way = command_[1] & 7;
  repeats_ = way == kRepeat;
  muted_ = way == kMute;
  play(audio_ == Audio::Playing ? audio_from_ : audio_at_, to);
  audio_ = Audio::Playing;
  good(clock);
}

// Mode 1 of the Q channel as it is on the disc, with its check.
std::array<std::uint8_t, 12> NecCdFx::q_at(std::int32_t block) const {
  const optical::QSubcode place = disc_->subcode_q(block);
  constexpr std::uint8_t kLeadOut = 0xAA;
  std::array<std::uint8_t, 12> q{};
  q[0] = static_cast<std::uint8_t>(place.control << 4 | 1);
  q[1] = place.track == kLeadOut ? kLeadOut : to_bcd(place.track);
  q[2] = to_bcd(place.index);
  q[3] = to_bcd(place.relative.minute);
  q[4] = to_bcd(place.relative.second);
  q[5] = to_bcd(place.relative.frame);
  q[7] = to_bcd(place.absolute.minute);
  q[8] = to_bcd(place.absolute.second);
  q[9] = to_bcd(place.absolute.frame);
  unsigned check = 0;
  for (std::size_t index = 0; index < 10; ++index) {
    check ^= unsigned{q[index]} << 8;
    for (int bit = 0; bit < 8; ++bit) {
      check = check << 1 ^ ((check & 0x8000) != 0 ? 0x1021U : 0U);
    }
  }
  q[10] = static_cast<std::uint8_t>(~check >> 8);
  q[11] = static_cast<std::uint8_t>(~check);
  return q;
}

void NecCdFx::read_q(std::int64_t clock) {
  const auto q = q_at(audio_ == Audio::Stopped ? audio_from_ : audio_at_);
  std::array<std::uint8_t, 10> answer{static_cast<std::uint8_t>(audio_)};
  std::copy_n(q.begin(), 6, answer.begin() + 1);
  std::copy_n(q.begin() + 7, 3, answer.begin() + 7);
  reply(answer, command_[1], clock);
}

// SCSI-2's command for the same.
void NecCdFx::read_place(std::int64_t clock) {
  constexpr std::uint8_t kPlaying = 0x11, kPaused = 0x12, kNoneToTell = 0x15;
  std::array<std::uint8_t, 16> answer{};
  answer[1] = audio_ == Audio::Playing ? kPlaying : audio_ == Audio::Stopped ? kNoneToTell : kPaused;
  std::size_t size = 4;
  if ((command_[2] & 0x40) != 0) {
    const std::int32_t block = audio_ == Audio::Stopped ? audio_from_ : audio_at_;
    const optical::QSubcode place = disc_->subcode_q(block);
    const bool as_time = (command_[1] & 2) != 0;
    const auto put = [&](std::size_t at, std::int32_t blocks) {
      if (as_time) {
        const auto time = optical::Msf::from_frames(blocks);
        answer[at + 1] = time.minute;
        answer[at + 2] = time.second;
        answer[at + 3] = time.frame;
      } else {
        for (unsigned index = 0; index < 4; ++index) {
          answer[at + index] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(blocks) >> (24 - index * 8));
        }
      }
    };
    answer[3] = 12;
    answer[4] = 1;
    answer[5] = static_cast<std::uint8_t>(0x10 | place.control);
    answer[6] = place.track;
    answer[7] = place.index;
    put(8, as_time ? block + optical::kLeadInFrames : block);
    put(12, place.relative.frames());
    size = answer.size();
  }
  reply(std::span(answer).first(size), word_at(&command_[7]), clock);
}

void NecCdFx::read_directory(std::int64_t clock) {
  constexpr std::uint8_t kFirstPoint = 0xA0, kLastPoint = 0xA1, kEndPoint = 0xA2, kNothingMore = 0xB0;
  const auto& tracks = disc_->tracks();
  std::array<std::uint8_t, 4> answer{};
  switch (command_[1] & 3) {
  case 0:
    answer[0] = to_bcd(tracks.front().number);
    answer[1] = to_bcd(tracks.back().number);
    break;
  case 1:
    put_time(answer.data(), disc_->leadout());
    break;
  case 2: {
    const int number = from_bcd(command_[2]);
    const auto track = std::ranges::find(tracks, number, &optical::CdTrack::number);
    if (track == tracks.end()) {
      fail(kIllegalRequest, kBadField, clock);
      return;
    }
    put_time(answer.data(), track->start);
    answer[3] = control_of(*track);
    break;
  }
  default: { // the lead-in's own entries
    const std::uint8_t wanted = command_[2];
    if (wanted != 0 && (wanted < kFirstPoint || wanted > kEndPoint) && wanted != kNothingMore) {
      fail(kIllegalRequest, kBadField, clock);
      return;
    }
    std::array<std::uint8_t, 2 + 10 * 103> entries{};
    std::size_t size = 2;
    std::int32_t place = -optical::kLeadInFrames;
    const auto put = [&](std::uint8_t point, std::int32_t where, std::uint8_t control) {
      if (wanted != 0 && wanted != point) {
        return;
      }
      std::uint8_t* const entry = &entries[size];
      entry[0] = static_cast<std::uint8_t>(control << 4);
      entry[2] = point;
      put_time(entry + 3, place++);
      put_time(entry + 7, where);
      size += 10;
    };
    const auto as_minute = [](int number) { return number * 60 * kFramesASecond - optical::kLeadInFrames; };
    put(kFirstPoint, as_minute(tracks.front().number), control_of(tracks.front()));
    put(kLastPoint, as_minute(tracks.back().number), control_of(tracks.back()));
    put(kEndPoint, disc_->leadout(), control_of(tracks.back()));
    if (wanted == 0) {
      for (const optical::CdTrack& track : tracks) {
        const std::uint8_t number = to_bcd(track.number);
        std::uint8_t* const entry = &entries[size];
        entry[0] = static_cast<std::uint8_t>(control_of(track) << 4);
        entry[2] = number;
        put_time(entry + 3, place++);
        put_time(entry + 7, track.start);
        size += 10;
      }
    } else if (wanted == kNothingMore) {
      size += 20;
    }
    entries[0] = static_cast<std::uint8_t>((size - 2) >> 8);
    entries[1] = static_cast<std::uint8_t>(size - 2);
    reply(std::span(entries).first(size), size, clock);
    return;
  }
  }
  reply(answer, answer.size(), clock);
}

NecCdFx::Sound NecCdFx::sample() {
  Sound sound;
  if (audio_ != Audio::Playing || disc_ == nullptr) {
    return sound;
  }
  if (audio_at_ >= audio_to_) {
    if (!repeats_ || audio_from_ >= audio_to_) {
      audio_ = Audio::Stopped;
      return sound;
    }
    audio_at_ = audio_from_;
    audio_sample_ = 0;
  }
  if (audio_sample_ % kSamplesASymbol == 0) { // two for the block's beginning, then its 96
    const int symbol = audio_sample_ / kSamplesASymbol;
    sound.symbol = true;
    if (symbol == 0) {
      q_ = q_at(audio_at_);
    } else if (symbol == 1) {
      sound.subcode = 0x80;
    } else {
      const auto bit = static_cast<unsigned>(symbol - 2);
      sound.subcode = static_cast<std::uint8_t>((q_[bit / 8] >> (7 - bit % 8) & 1) << 6);
    }
  }
  if (audio_sector_held_ != audio_at_) {
    audio_sector_held_ = audio_at_;
    const optical::CdTrack* track = disc_->track_at(audio_at_);
    if (track == nullptr || track->kind != optical::TrackKind::Audio || !disc_->read_raw(audio_at_, audio_sector_)) {
      audio_sector_.fill(0);
    }
  }
  if (!muted_) {
    const std::uint8_t* const at = &audio_sector_[static_cast<std::size_t>(audio_sample_) * 4];
    sound.left = static_cast<std::int16_t>(at[0] | at[1] << 8);
    sound.right = static_cast<std::int16_t>(at[2] | at[3] << 8);
  }
  if (++audio_sample_ == kSamplesASector) {
    audio_sample_ = 0;
    ++audio_at_;
    head_ = audio_at_;
  }
  return sound;
}

void NecCdFx::sync_state(emu::StateArchive& archive) {
  archive.section("nec_cd_fx", 1, [&] {
    plain_.sync_state(archive);
    archive.sync("changed", changed_);
    archive.sync("sense_key", sense_key_);
    archive.sync("sense_code", sense_code_);
    archive.sync("busy", busy_);
    archive.sync("request", request_);
    archive.sync("attention", attention_);
    archive.sync("phase", phase_);
    archive.sync("next_event", next_event_);
    archive.sync_array("command", std::span(command_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("status", status_);
    archive.sync("message", message_);
    archive.sync("block", block_);
    archive.sync("blocks", blocks_);
    archive.sync("to_read", to_read_);
    archive.sync("held", held_);
    archive.sync("read_done", read_done_);
    archive.sync("head", head_);
    archive.sync("audio", audio_);
    archive.sync("repeats", repeats_);
    archive.sync("muted", muted_);
    archive.sync("audio_from", audio_from_);
    archive.sync("audio_at", audio_at_);
    archive.sync("audio_to", audio_to_);
    archive.sync("audio_sample", audio_sample_);
    archive.sync_array("q", std::span(q_));
  });
  if (archive.is_reading()) {
    audio_sector_held_ = INT32_MIN;
    // a damaged state must not lead outside the command or the buffer
    const auto room = static_cast<std::uint32_t>(phase_ == kCommand ? command_.size() : buffer_.size());
    length_ = std::min(length_, room);
    position_ = std::min(position_, length_);
    if (position_ == length_) {
      request_ = false;
    }
    audio_sample_ = std::clamp(audio_sample_, 0, kSamplesASector - 1);
    if (disc_ == nullptr) {
      blocks_ = 0;
    }
  }
}

} // namespace vitrine::devices
