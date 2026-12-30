// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/bus/nscsi/cd.cpp (the Apple drive's commands and answers)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/scsi/apple_cd/apple_cd.h"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace vitrine::devices {
namespace {

enum Opcode : std::uint8_t {
  kTestUnitReady = 0x00,
  kRezero = 0x01,
  kRequestSense = 0x03,
  kRead6 = 0x08,
  kSeek6 = 0x0b,
  kInquiry = 0x12,
  kModeSelect = 0x15,
  kReserve = 0x16,
  kRelease = 0x17,
  kModeSense = 0x1a,
  kStartStop = 0x1b,
  kPreventRemoval = 0x1e,
  kReadCapacity = 0x25,
  kRead10 = 0x28,
  kSeek10 = 0x2b,
  // Apple's own ("Apple CD-ROM SCSI Command Set", 1988)
  kEject = 0xc0,
  kReadToc = 0xc1,
  kReadQ = 0xc2,
  kReadHeader = 0xc3,
  kAudioSearch = 0xc8,
  kAudioPlay = 0xc9,
  kAudioPause = 0xca,
  kAudioStop = 0xcb,
  kAudioStatus = 0xcc,
  kAudioScan = 0xcd,
  kAudioControl = 0xce
};

constexpr std::uint8_t kNotReady = 0x02;
constexpr std::uint8_t kWrongTrack = 0x64;
constexpr std::uint8_t kRemovalPrevented = 0x80;
// "No disc". The Mac's driver doesn't believe the usual 3A, and takes the drive to be broken.
constexpr std::uint8_t kNoDisc = 0xb0;

constexpr int kFramesASecond = 75; // sectors, at the drive's one speed
constexpr int kSamplesASector = static_cast<int>(optical::kRawSectorBytes / 4);
constexpr std::uint32_t kSmallBlock = 512;
constexpr std::uint8_t kPlayBit = 0x10; // in the second byte of the audio commands
constexpr std::uint8_t kDataTrack = 0x14;
constexpr std::uint8_t kAudioTrack = 0x10;

// What the drive calls itself, from an AppleCD 150.
constexpr std::string_view kName = "SONY    CD-ROM CDU-8002 1.8g";
constexpr std::array<std::uint8_t, 12> kNameTail{0xd0, 0x90, 0x27, 0x3e, 0x01, 0x04,
                                                 0x91, 0x00, 0x18, 0x06, 0xf0, 0xfe};
constexpr std::string_view kApplePage = "APPLE COMPUTER, INC   ";

std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); }
int from_bcd(int value) { return (value >> 4) * 10 + (value & 15); }

void put_time(std::uint8_t* at, std::int32_t frames) {
  const auto time = optical::Msf::from_frames(std::max(frames, 0));
  at[0] = to_bcd(time.minute);
  at[1] = to_bcd(time.second);
  at[2] = to_bcd(time.frame);
}
void put_long(std::uint8_t* at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    at[i] = static_cast<std::uint8_t>(value >> (24 - i * 8));
  }
}

std::uint8_t track_control(const optical::CdTrack& track) {
  return track.kind == optical::TrackKind::Audio ? kAudioTrack : kDataTrack;
}

} // namespace

AppleCd::AppleCd(int id, std::uint32_t clock) : AppleCd(id, clock, Speed{}) {}

AppleCd::AppleCd(int id, std::uint32_t clock, const Speed& speed)
    : ScsiBusTarget(id, clock, optical::kDataSectorBytes), speed_(speed) {
  set_attached(true);
}

void AppleCd::set_disc(const optical::CdImage* disc) {
  disc_ = disc;
  audio_ = Audio::kNone;
  audio_at_ = 0;
  audio_sample_ = 0;
  stop_at_ = disc != nullptr ? disc->leadout() : 0;
  sector_held_ = -1;
}

bool AppleCd::take_ejected() {
  const bool ejected = ejected_;
  ejected_ = false;
  return ejected;
}

void AppleCd::reset() {
  audio_ = Audio::kNone;
  locked_ = false;
  volume_ = {0xff, 0xff};
  set_block_bytes(optical::kDataSectorBytes);
  set_sense(0, 0);
}

std::uint32_t AppleCd::blocks_a_sector() const { return optical::kDataSectorBytes / block_bytes(); }

// ---- where things are on the disc ----

std::int32_t AppleCd::track_start(int number) const {
  for (const optical::CdTrack& track : disc_->tracks()) {
    if (track.number >= number) {
      return track.start;
    }
  }
  return disc_->leadout();
}

std::int32_t AppleCd::track_end(int number) const { return track_start(number + 1); }

std::int32_t AppleCd::address() const {
  constexpr int kKindShift = 6;
  constexpr int kTime = 1;
  constexpr int kTrack = 2;
  const auto bytes = command();
  const int kind = bytes[9] >> kKindShift;
  if (kind == kTime) {
    // The time is in the last three bytes of the address, or runs on from its last one: MAME's notes have it both
    // ways. A time on the disc is never less than two seconds, so whichever place holds anything is the one.
    const std::size_t at = (bytes[3] | bytes[4]) != 0 ? 3 : 5;
    return (from_bcd(bytes[at]) * 60 + from_bcd(bytes[at + 1])) * kFramesASecond + from_bcd(bytes[at + 2]) -
           optical::kLeadInFrames;
  }
  if (kind == kTrack) {
    return track_start(from_bcd(bytes[5]));
  }
  return static_cast<std::int32_t>(std::min(lba10(), static_cast<std::uint32_t>(disc_->leadout())));
}

// ---- data ----

// The pickup gains speed and loses it again, so the time goes with the root of the distance.
std::uint64_t AppleCd::seek_time(std::uint32_t lba) const {
  constexpr std::uint64_t kWholeDisc = 333'000; // sectors
  constexpr std::uint64_t kParts = 1000;
  const std::uint64_t distance = (lba > head() ? lba - head() : head() - lba) / blocks_a_sector();
  const std::uint64_t square = std::min(distance, kWholeDisc) * kParts * kParts / kWholeDisc;
  std::uint64_t root = 0;
  for (std::uint64_t bit = 512; bit != 0; bit /= 2) {
    if ((root + bit) * (root + bit) <= square) {
      root += bit;
    }
  }
  const std::uint64_t microseconds =
      speed_.nearest_ms * 1000ULL + (speed_.farthest_ms - speed_.nearest_ms) * root * 1000 / kParts;
  return clock() * microseconds / 1'000'000;
}

// The time to find another place, and then the drive's speed. The drive reads on into its buffer meanwhile, so that
// blocks in order cost only what the computer has not given it time for.
std::uint64_t AppleCd::read_time(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now) {
  const std::uint64_t sector_time = clock() / (kFramesASecond * std::uint64_t{speed_.times});
  const std::uint64_t sectors = (blocks + blocks_a_sector() - 1) / blocks_a_sector();
  std::uint64_t delay = sectors * sector_time;
  if (lba == head() && read_ahead_from_ != 0) {
    const std::uint64_t held = std::min((now - read_ahead_from_) / sector_time, std::uint64_t{speed_.buffer});
    delay = (sectors - std::min(held, sectors)) * sector_time;
    read_ahead_from_ += std::min(held, sectors) * sector_time;
    if (delay != 0) {
      read_ahead_from_ = now + delay;
    }
  } else {
    delay += seek_time(lba);
    read_ahead_from_ = now + delay;
  }
  return std::max<std::uint64_t>(delay, clock() / 1000);
}

void AppleCd::read(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now) {
  audio_ = Audio::kNone;
  const std::uint32_t end = static_cast<std::uint32_t>(disc_->leadout()) * blocks_a_sector();
  if (lba >= end || blocks > end - lba) {
    fail(kIllegalRequest, kBadAddress, now);
    return;
  }
  const optical::CdTrack* track = disc_->track_at(static_cast<std::int32_t>(lba / blocks_a_sector()));
  if (track == nullptr || track->kind == optical::TrackKind::Audio) {
    fail(kIllegalRequest, kWrongTrack, now);
    return;
  }
  send_blocks(lba, blocks, now, read_time(lba, blocks, now));
}

void AppleCd::read_block(std::uint32_t lba) {
  const std::uint32_t part = lba % blocks_a_sector() * block_bytes();
  if (disc_ == nullptr || !disc_->read_data(static_cast<std::int32_t>(lba / blocks_a_sector()),
                                            std::span(buffer_).first<optical::kDataSectorBytes>())) {
    std::ranges::fill(buffer_, std::uint8_t{0});
  }
  if (part != 0) {
    std::memmove(buffer_.data(), buffer_.data() + part, block_bytes());
  }
}

// ---- commands ----

void AppleCd::inquiry(std::uint64_t now) {
  constexpr std::size_t kNameAt = 8;
  constexpr std::size_t kTailAt = 39;
  std::array<std::uint8_t, 54> data{0x05, 0x80, 0x01, 0x01, 0x31};
  std::ranges::copy(kName, data.begin() + kNameAt);
  std::ranges::copy(kNameTail, data.begin() + kTailAt);
  if ((command()[1] >> 5) != 0) {
    data[0] = 0x7f; // no such unit
  }
  reply(data, command()[4], now);
}

void AppleCd::mode_sense(std::uint64_t now) {
  constexpr int kEveryPage = 0x3f;
  const int page = command()[2] & kEveryPage;
  std::array<std::uint8_t, 96> data{};
  std::size_t size = 4;
  data[2] = 0x80; // it can't be written
  if ((command()[1] & 8) == 0) {
    data[3] = 8; // one block descriptor
    const std::uint32_t blocks =
        disc_ != nullptr ? static_cast<std::uint32_t>(disc_->leadout()) * blocks_a_sector() : 0u;
    put_long(&data[4], blocks);
    put_long(&data[8], block_bytes());
    size += 8;
  }
  const auto put = [&](std::span<const std::uint8_t> bytes) {
    if (page == kEveryPage || page == (bytes[0] & kEveryPage)) {
      std::ranges::copy(bytes, data.begin() + static_cast<std::ptrdiff_t>(size));
      size += bytes.size();
    }
  };
  std::array<std::uint8_t, 2 + kApplePage.size()> apple{0x30, static_cast<std::uint8_t>(kApplePage.size())};
  std::ranges::copy(kApplePage, apple.begin() + 2);
  constexpr std::array<std::uint8_t, 8> kErrorPage{0x01, 0x06};
  constexpr std::array<std::uint8_t, 12> kDisconnectPage{0x02, 0x0a, 0xe6, 0x1a};
  const std::size_t header = size;
  put(kErrorPage);
  put(kDisconnectPage);
  put(apple);
  if (size == header && page != 0) {
    fail(kIllegalRequest, kBadField, now);
    return;
  }
  data[0] = static_cast<std::uint8_t>(size - 1);
  reply(std::span(data).first(size), command()[4], now);
}

// MODE SELECT's block size, or AUDIO CONTROL's volumes.
void AppleCd::take_parameters(std::span<const std::uint8_t> data) {
  if (command()[0] == kAudioControl) {
    for (std::size_t side = 0; side < volume_.size() && side < data.size(); ++side) {
      volume_[side] = data[side];
    }
    return;
  }
  constexpr std::size_t kDescriptorEnd = 12;
  if (data.size() >= kDescriptorEnd && data[3] == 8) {
    const std::uint32_t bytes =
        static_cast<std::uint32_t>(data[9]) << 16 | static_cast<std::uint32_t>(data[10]) << 8 | data[11];
    if (bytes == kSmallBlock || bytes == optical::kDataSectorBytes) {
      set_block_bytes(bytes);
      read_ahead_from_ = 0;
    } else if (bytes != 0) {
      constexpr std::uint8_t kBadParameter = 0x26;
      set_sense(kIllegalRequest, kBadParameter);
    }
  }
}

void AppleCd::read_toc(std::uint64_t now) {
  constexpr int kLeadout = 0x40;
  constexpr int kTracks = 0x80;
  const auto limit = static_cast<std::size_t>(blocks10());
  const auto& tracks = disc_->tracks();
  const int kind = command()[9] & 0xc0;
  if (kind == kTracks) {
    // As many tracks as there is room for, from the one asked for; the last again when there are no more.
    std::array<std::uint8_t, 400> toc{};
    const int first = std::max(from_bcd(command()[5]), 1);
    const std::size_t count = std::min(limit, toc.size()) / 4;
    for (std::size_t i = 0; i < count; ++i) {
      const auto found = std::ranges::find_if(
          tracks, [&](const optical::CdTrack& track) { return track.number >= first + static_cast<int>(i); });
      const optical::CdTrack& track = found != tracks.end() ? *found : tracks.back();
      toc[i * 4] = track_control(track);
      put_time(&toc[i * 4 + 1], track.start + optical::kLeadInFrames);
    }
    reply(std::span(toc).first(count * 4), limit, now);
    return;
  }
  std::array<std::uint8_t, 4> toc{};
  if (kind == kLeadout) {
    put_time(toc.data(), disc_->leadout() + optical::kLeadInFrames);
  } else {
    toc[0] = to_bcd(tracks.front().number);
    toc[1] = to_bcd(tracks.back().number);
  }
  reply(toc, limit, now);
}

void AppleCd::read_header(std::uint64_t now) {
  const auto sector = static_cast<std::int32_t>(std::min(lba10(), static_cast<std::uint32_t>(disc_->leadout() - 1)));
  const optical::CdTrack* track = disc_->track_at(sector);
  std::array<std::uint8_t, 4> header{};
  put_time(header.data(), sector + optical::kLeadInFrames);
  header[3] = track != nullptr && track->kind == optical::TrackKind::Mode2 ? 2 : 1;
  reply(header, blocks10(), now);
}

void AppleCd::read_q(std::uint64_t now) {
  const optical::QSubcode position = disc_->subcode_q(audio_at_);
  std::array<std::uint8_t, 9> data{};
  data[0] = position.control;
  data[1] = to_bcd(position.track);
  data[2] = to_bcd(position.index);
  put_time(&data[3], position.relative.frames());
  put_time(&data[6], position.absolute.frames());
  reply(data, blocks10() == 0 ? data.size() : blocks10(), now);
}

void AppleCd::audio_status(std::uint64_t now) {
  constexpr std::uint8_t kVolumes = 1;
  std::array<std::uint8_t, 6> data{};
  if (command()[3] == kVolumes) {
    std::ranges::copy(volume_, data.begin());
  } else {
    data[0] = static_cast<std::uint8_t>(audio_);
    data[2] = disc_->subcode_q(audio_at_).control;
    put_time(&data[3], audio_at_ + optical::kLeadInFrames);
  }
  reply(data, command()[8] == 0 ? data.size() : command()[8], now);
}

void AppleCd::start_audio(std::int32_t from, bool paused) {
  const optical::CdTrack* track = disc_->track_at(from);
  audio_at_ = from;
  audio_end_ = stop_at_ > from ? std::min(stop_at_, disc_->leadout()) : disc_->leadout();
  audio_sample_ = 0;
  audio_ = track == nullptr || track->kind != optical::TrackKind::Audio ? Audio::kNone
           : paused                                                     ? Audio::kPaused
                                                                        : Audio::kPlaying;
}

// AUDIO TRACK SEARCH: to a place on the disc, to wait there or to play from it to the end that AUDIO STOP set.
void AppleCd::search(std::uint64_t now) {
  const auto bytes = command();
  if ((bytes[9] & 0xc0) == 0x80) {
    const int track = from_bcd(bytes[5]);
    if (track == 0) {
      audio_ = Audio::kNone;
      finish(now);
      return;
    }
    stop_at_ = track_end(track);
  }
  start_audio(address(), (bytes[1] & kPlayBit) == 0);
  finish(now);
}

// AUDIO PLAY: from an address to the end that AUDIO STOP set; or, with the bit, from where AUDIO TRACK SEARCH went to
// the address.
void AppleCd::play(std::uint64_t now) {
  const auto bytes = command();
  const bool by_track = (bytes[9] & 0xc0) == 0x80;
  if (by_track && bytes[5] == 0) {
    audio_ = Audio::kNone; // how Apple's own player stops
    finish(now);
    return;
  }
  if ((bytes[1] & kPlayBit) != 0) {
    // a track as the end is played to its own end
    stop_at_ = by_track ? track_end(from_bcd(bytes[5])) : address();
    if (audio_ == Audio::kPaused || audio_ == Audio::kPlaying) {
      audio_end_ = std::min(stop_at_, disc_->leadout());
      audio_ = audio_at_ < audio_end_ ? Audio::kPlaying : Audio::kEnded;
    } else {
      start_audio(audio_at_, false);
    }
  } else {
    start_audio(address(), false);
  }
  finish(now);
}

void AppleCd::stop(std::uint64_t now) {
  const bool by_track = (command()[9] & 0xc0) == 0x80;
  stop_at_ = by_track ? track_end(from_bcd(command()[5])) : address();
  if (audio_ == Audio::kPlaying || audio_ == Audio::kPaused) {
    if (audio_at_ >= stop_at_) {
      audio_ = Audio::kNone;
    } else {
      audio_end_ = std::min(stop_at_, disc_->leadout());
    }
  }
  finish(now);
}

void AppleCd::eject(std::uint64_t now) {
  if (locked_) {
    fail(kIllegalRequest, kRemovalPrevented, now);
    return;
  }
  set_disc(nullptr);
  ejected_ = true;
  finish(now);
}

void AppleCd::run_command(std::uint64_t now) {
  const std::uint8_t opcode = command()[0];
  if (opcode == kRequestSense) {
    request_sense(now);
    return;
  }
  set_sense(0, 0);
  if (opcode == kInquiry) {
    inquiry(now);
    return;
  }
  if ((command()[1] >> 5) != 0) {
    fail(kIllegalRequest, kNoSuchUnit, now);
    return;
  }

  switch (opcode) { // what it does without a disc
  case kModeSense:
    mode_sense(now);
    return;
  case kModeSelect:
    receive(command()[4], now);
    return;
  case kReserve:
  case kRelease:
  case kRezero:
    finish(now);
    return;
  case kPreventRemoval:
    locked_ = (command()[4] & 1) != 0;
    finish(now);
    return;
  case kEject:
    eject(now);
    return;
  default:
    break;
  }
  static constexpr std::array<std::uint8_t, 17> kNeedDisc{
      kTestUnitReady, kRead6,     kSeek6,       kStartStop,  kReadCapacity, kRead10,
      kSeek10,        kReadToc,   kReadQ,       kReadHeader, kAudioSearch,  kAudioPlay,
      kAudioPause,    kAudioStop, kAudioStatus, kAudioScan,  kAudioControl};
  if (std::ranges::find(kNeedDisc, opcode) == kNeedDisc.end()) {
    fail(kIllegalRequest, kBadOpcode, now);
    return;
  }
  if (disc_ == nullptr) {
    fail(kNotReady, kNoDisc, now);
    return;
  }

  switch (opcode) {
  case kStartStop: {
    constexpr int kStart = 1;
    constexpr int kLoadEject = 2;
    if ((command()[4] & (kStart | kLoadEject)) == kLoadEject) {
      eject(now);
    } else {
      finish(now);
    }
    break;
  }
  case kRead6:
    read(lba6(), blocks6(), now);
    break;
  case kRead10:
    read(lba10(), blocks10(), now);
    break;
  case kReadCapacity: {
    std::array<std::uint8_t, 8> data{};
    put_long(data.data(), static_cast<std::uint32_t>(disc_->leadout()) * blocks_a_sector() - 1);
    put_long(&data[4], block_bytes());
    reply(data, data.size(), now);
    break;
  }
  case kReadToc:
    read_toc(now);
    break;
  case kReadQ:
    read_q(now);
    break;
  case kReadHeader:
    read_header(now);
    break;
  case kAudioSearch:
    search(now);
    break;
  case kAudioPlay:
    play(now);
    break;
  case kAudioPause:
    if (audio_ == Audio::kPlaying || audio_ == Audio::kPaused) {
      audio_ = (command()[1] & kPlayBit) != 0 ? Audio::kPaused : Audio::kPlaying;
    }
    finish(now);
    break;
  case kAudioStop:
    stop(now);
    break;
  case kAudioStatus:
    audio_status(now);
    break;
  case kAudioScan: // played from there, and not skipped through
    start_audio(address(), false);
    finish(now);
    break;
  case kAudioControl:
    receive(command()[8], now);
    break;
  default: // TEST UNIT READY and the seeks
    finish(now);
    break;
  }
}

// ---- audio ----

std::array<std::int16_t, 2> AppleCd::next_sample() {
  if (audio_ != Audio::kPlaying || disc_ == nullptr) {
    return {0, 0};
  }
  if (sector_held_ != audio_at_) {
    sector_held_ = audio_at_;
    const optical::CdTrack* track = disc_->track_at(audio_at_);
    if (track == nullptr || track->kind != optical::TrackKind::Audio || !disc_->read_raw(audio_at_, sector_)) {
      sector_.fill(0);
    }
  }
  constexpr int kFullVolume = 255;
  const auto at = static_cast<std::size_t>(audio_sample_) * 4;
  std::array<std::int16_t, 2> result{};
  for (std::size_t side = 0; side < 2; ++side) {
    const auto sample = static_cast<std::int16_t>(sector_[at + side * 2] | sector_[at + side * 2 + 1] << 8);
    result[side] = static_cast<std::int16_t>(sample * volume_[side] / kFullVolume);
  }
  if (++audio_sample_ == kSamplesASector) {
    audio_sample_ = 0;
    if (++audio_at_ >= audio_end_) {
      audio_ = Audio::kEnded;
    }
  }
  return result;
}

void AppleCd::sync_state(emu::StateArchive& archive) {
  archive.section("AppleCd", 1, [&] {
    sync_target(archive);
    archive.sync("Ejected", ejected_);
    archive.sync("Locked", locked_);
    archive.sync("ReadAheadFrom", read_ahead_from_);
    archive.sync("Audio", audio_);
    archive.sync("AudioAt", audio_at_);
    archive.sync("AudioEnd", audio_end_);
    archive.sync("StopAt", stop_at_);
    archive.sync("AudioSample", audio_sample_);
    archive.sync_array("Volume", std::span(volume_));
  });
  if (archive.is_reading()) {
    sector_held_ = -1;
  }
}

} // namespace vitrine::devices
