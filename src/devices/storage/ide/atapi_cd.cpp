// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ide/atapi_cd.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kFramesASecond = 75;
constexpr int kSamplesASector = static_cast<int>(optical::kRawSectorBytes / 4);

// Sense keys and additional codes.
constexpr int kNotReady = 0x02;
constexpr int kIllegalRequest = 0x05;
constexpr int kUnitAttention = 0x06;
constexpr int kInvalidCommand = 0x20;
constexpr int kOutOfRange = 0x21;
constexpr int kInvalidField = 0x24;
constexpr int kMediumChanged = 0x28;
constexpr int kNoMedium = 0x3A;
constexpr int kWrongTrack = 0x64;

int word_at(const std::uint8_t* at) { return at[0] << 8 | at[1]; }

std::uint32_t long_at(const std::uint8_t* at) {
  return static_cast<std::uint32_t>(word_at(at)) << 16 | static_cast<std::uint32_t>(word_at(at + 2));
}

void put_long(std::uint8_t* at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    at[i] = static_cast<std::uint8_t>(value >> (24 - i * 8));
  }
}

int to_bcd(int value) { return value / 10 << 4 | value % 10; }
int from_bcd(int value) { return (value >> 4) * 10 + (value & 15); }

// The mode pages: read errors, the drive's times, audio and what the drive can do (a double-speed one).
constexpr std::array<std::uint8_t, 8> kErrorPage{0x01, 0x06};
constexpr std::array<std::uint8_t, 8> kDevicePage{0x0D, 0x06, 0, 0, 0, 60, 0, kFramesASecond};
constexpr std::array<std::uint8_t, 16> kAudioPage{0x0E, 0x0E, 0x04, 0, 0, 0, 0, kFramesASecond, 0x01, 0xFF, 0x02, 0xFF};
constexpr std::array<std::uint8_t, 20> kAbilityPage{0x2A, 0x12, 0,    0,    0x71, 0x65, 0x29, 0x03, 0x01, 0x61,
                                                    0x01, 0x00, 0x00, 0x80, 0x01, 0x61, 0,    0,    0,    0};
// NEC's own page, which its MS-DOS driver looks at first. What is known of it is Neko Project II's.
constexpr std::array<std::uint8_t, 16> kNecPage{0x0F, 0x10, 0, 0, 0x11, 0x18};

} // namespace

void AtapiCd::reset() {
  data_.reserve(4096);
  data_.clear();
  blocks_left_ = 0;
  sense_key_ = 0;
  sense_code_ = 0;
  bcd_times_ = false;
  audio_ = Audio::None;
  audio_sample_ = 0;
  volume_ = {0xFF, 0xFF, 0, 0};
}

void AtapiCd::set_disc(const optical::CdImage* disc) {
  disc_ = disc;
  changed_ = disc != nullptr;
  audio_ = Audio::None;
  blocks_left_ = 0;
  sector_held_ = -1;
}

// ---- answers ----

AtapiCd::Result AtapiCd::fail(int key, int code) {
  sense_key_ = static_cast<std::uint8_t>(key);
  sense_code_ = static_cast<std::uint8_t>(code);
  data_.clear();
  blocks_left_ = 0;
  Result result;
  result.good = false;
  return result;
}

AtapiCd::Result AtapiCd::reply(std::span<const std::uint8_t> bytes, std::size_t limit) {
  const auto part = bytes.first(std::min(bytes.size(), limit));
  data_.assign(part.begin(), part.end());
  return {};
}

void AtapiCd::put_time(std::uint8_t* at, std::int32_t block, bool msf) const {
  if (!msf) {
    put_long(at, static_cast<std::uint32_t>(block));
    return;
  }
  const auto time = optical::Msf::from_frames(std::max(block, 0));
  at[0] = 0;
  at[1] = static_cast<std::uint8_t>(bcd_times_ ? to_bcd(time.minute) : time.minute);
  at[2] = static_cast<std::uint8_t>(bcd_times_ ? to_bcd(time.second) : time.second);
  at[3] = static_cast<std::uint8_t>(bcd_times_ ? to_bcd(time.frame) : time.frame);
}

std::int32_t AtapiCd::time_at(const std::uint8_t* at) const {
  const auto part = [&](int i) { return bcd_times_ ? from_bcd(at[i]) : static_cast<int>(at[i]); };
  return (part(0) * 60 + part(1)) * kFramesASecond + part(2) - optical::kLeadInFrames;
}

// ---- commands ----

AtapiCd::Result AtapiCd::execute(std::span<const std::uint8_t, kPacket> packet) {
  data_.clear();
  blocks_left_ = 0;
  const int command = packet[0];
  if (command == 0x03) { // REQUEST SENSE
    std::array<std::uint8_t, 18> sense{0x70};
    sense[2] = sense_key_;
    sense[7] = 10;
    sense[12] = sense_code_;
    sense_key_ = 0;
    sense_code_ = 0;
    return reply(sense, packet[4]);
  }
  if (command == 0x12) { // INQUIRY
    std::array<std::uint8_t, 36> inquiry{0x05, 0x80, 0x00, 0x21, 31};
    std::copy_n(vendor_.begin(), 8, inquiry.begin() + 8);
    std::copy_n(product_.begin(), 16, inquiry.begin() + 16);
    std::ranges::copy(std::string_view("1.0 "), inquiry.begin() + 32);
    return reply(inquiry, packet[4]);
  }
  sense_key_ = 0;
  sense_code_ = 0;
  if (changed_) {
    changed_ = false;
    return fail(kUnitAttention, kMediumChanged);
  }

  switch (command) {
  case 0x1E:
    return {}; // PREVENT/ALLOW MEDIUM REMOVAL
  case 0x55: { // MODE SELECT
    Result result;
    result.parameters = word_at(&packet[7]);
    return result;
  }
  case 0x5A:
    return mode_sense(packet);
  case 0xBB:
    return {}; // SET CD SPEED
  case 0xBD: { // MECHANISM STATUS
    std::array<std::uint8_t, 8> status{};
    status[5] = 1;
    return reply(status, static_cast<std::size_t>(word_at(&packet[8])));
  }
  default:
    break;
  }

  static constexpr std::array<std::uint8_t, 15> kNeedDisc{0x00, 0x1B, 0x25, 0x28, 0x2B, 0x42, 0x43, 0x45,
                                                          0x47, 0x4B, 0x4E, 0xA5, 0xA8, 0xB9, 0xBE};
  if (std::ranges::find(kNeedDisc, command) == kNeedDisc.end()) {
    return fail(kIllegalRequest, kInvalidCommand);
  }
  if (disc_ == nullptr) {
    return fail(kNotReady, kNoMedium);
  }
  switch (command) {
  case 0x1B: // START/STOP UNIT
  case 0x4E: // STOP PLAY
    audio_ = Audio::None;
    return {};
  case 0x25: { // READ CAPACITY
    std::array<std::uint8_t, 8> capacity{};
    put_long(capacity.data(), static_cast<std::uint32_t>(disc_->leadout() - 1));
    capacity[6] = optical::kDataSectorBytes >> 8;
    return reply(capacity, capacity.size());
  }
  case 0x28:
    return read(long_at(&packet[2]), static_cast<std::uint32_t>(word_at(&packet[7])), optical::kDataSectorBytes);
  case 0xA8:
    return read(long_at(&packet[2]), long_at(&packet[6]), optical::kDataSectorBytes);
  case 0x2B: { // SEEK
    audio_ = Audio::None;
    Result result;
    result.seeks = true;
    return result;
  }
  case 0x42:
    return read_subchannel(packet);
  case 0x43:
    return read_toc(packet);
  case 0x45: // PLAY AUDIO, by block
  case 0xA5: {
    const auto from = static_cast<std::int32_t>(long_at(&packet[2]));
    const auto length = command == 0x45 ? word_at(&packet[7]) : static_cast<std::int32_t>(long_at(&packet[6]));
    const std::int64_t start = from == -1 ? audio_at_ : from;
    return play(static_cast<std::int32_t>(start),
                static_cast<std::int32_t>(std::min<std::int64_t>(start + length, disc_->leadout())));
  }
  case 0x47: { // PLAY AUDIO, by time
    const bool here = packet[3] == 0xFF && packet[4] == 0xFF && packet[5] == 0xFF;
    return play(here ? audio_at_ : time_at(&packet[3]), time_at(&packet[6]));
  }
  case 0x4B: // PAUSE/RESUME
    if (audio_ != Audio::Playing && audio_ != Audio::Paused) {
      return fail(kIllegalRequest, kInvalidField);
    }
    audio_ = (packet[8] & 1) != 0 ? Audio::Playing : Audio::Paused;
    return {};
  case 0xB9:   // READ CD, by time
  case 0xBE: { // and by block
    const bool by_time = command == 0xB9;
    const std::int32_t from = by_time ? time_at(&packet[3]) : static_cast<std::int32_t>(long_at(&packet[2]));
    const std::int32_t count = by_time ? time_at(&packet[6]) - from : packet[6] << 16 | word_at(&packet[7]);
    const int fields = packet[9] & 0xF8;
    if (count <= 0 || fields == 0) {
      return {};
    }
    const optical::CdTrack* track = disc_->track_at(from);
    const bool audio = track != nullptr && track->kind == optical::TrackKind::Audio;
    const bool whole = audio || fields == 0xF8;
    if (!whole && fields != 0x10) {
      return fail(kIllegalRequest, kInvalidField);
    }
    return read(static_cast<std::uint32_t>(from), static_cast<std::uint32_t>(count),
                static_cast<int>(whole ? optical::kRawSectorBytes : optical::kDataSectorBytes));
  }
  default:
    return {}; // TEST UNIT READY
  }
}

AtapiCd::Result AtapiCd::read(std::uint32_t block, std::uint32_t count, int sector_bytes) {
  audio_ = Audio::None;
  if (count == 0) {
    return {};
  }
  const auto end = static_cast<std::uint32_t>(disc_->leadout());
  if (block >= end || count > end - block) {
    return fail(kIllegalRequest, kOutOfRange);
  }
  const optical::CdTrack* track = disc_->track_at(static_cast<std::int32_t>(block));
  if (sector_bytes == static_cast<int>(optical::kDataSectorBytes) && track != nullptr &&
      track->kind == optical::TrackKind::Audio) {
    return fail(kIllegalRequest, kWrongTrack);
  }
  block_ = block;
  blocks_left_ = count;
  sector_bytes_ = sector_bytes;
  Result result;
  result.seeks = true;
  result.sectors = static_cast<int>(count);
  more();
  return result;
}

bool AtapiCd::more() {
  if (blocks_left_ == 0 || disc_ == nullptr) {
    data_.clear();
    return false;
  }
  data_.assign(static_cast<std::size_t>(sector_bytes_), 0);
  const auto block = static_cast<std::int32_t>(block_);
  if (sector_bytes_ == static_cast<int>(optical::kRawSectorBytes)) {
    disc_->read_raw(block, std::span(data_).first<optical::kRawSectorBytes>());
  } else {
    disc_->read_data(block, std::span(data_).first<optical::kDataSectorBytes>());
  }
  ++block_;
  --blocks_left_;
  return true;
}

AtapiCd::Result AtapiCd::read_toc(std::span<const std::uint8_t, kPacket> packet) {
  const bool msf = (packet[1] & 2) != 0;
  const auto limit = static_cast<std::size_t>(word_at(&packet[7]));
  const int format = (packet[2] & 7) != 0 ? packet[2] & 7 : packet[9] >> 6;
  const auto& tracks = disc_->tracks();
  std::array<std::uint8_t, 4 + 100 * 8> toc{};
  std::size_t size = 4;
  const auto put = [&](int number, bool data, std::int32_t start) {
    std::uint8_t* entry = &toc[size];
    entry[1] = static_cast<std::uint8_t>(data ? 0x14 : 0x10);
    entry[2] = static_cast<std::uint8_t>(number);
    put_time(entry + 4, msf ? start + optical::kLeadInFrames : start, msf);
    size += 8;
  };
  const auto is_data = [](const optical::CdTrack& track) { return track.kind != optical::TrackKind::Audio; };
  toc[2] = static_cast<std::uint8_t>(tracks.front().number);
  toc[3] = static_cast<std::uint8_t>(tracks.back().number);
  if (format == 0) {
    if (packet[6] > tracks.back().number && packet[6] != 0xAA) {
      return fail(kIllegalRequest, kInvalidField);
    }
    for (const optical::CdTrack& track : tracks) {
      if (track.number >= packet[6]) {
        put(track.number, is_data(track), track.start);
      }
    }
    put(0xAA, is_data(tracks.back()), disc_->leadout());
  } else if (format == 1) {
    // The one session.
    toc[2] = 1;
    toc[3] = 1;
    put(tracks.front().number, is_data(tracks.front()), tracks.front().start);
  } else {
    return fail(kIllegalRequest, kInvalidField);
  }
  toc[0] = static_cast<std::uint8_t>((size - 2) >> 8);
  toc[1] = static_cast<std::uint8_t>(size - 2);
  return reply(std::span(toc).first(size), limit);
}

AtapiCd::Result AtapiCd::read_subchannel(std::span<const std::uint8_t, kPacket> packet) {
  const bool msf = (packet[1] & 2) != 0;
  const auto limit = static_cast<std::size_t>(word_at(&packet[7]));
  std::array<std::uint8_t, 24> answer{};
  answer[1] = static_cast<std::uint8_t>(audio_);
  if (audio_ == Audio::Ended) {
    audio_ = Audio::None; // it says so once
  }
  if ((packet[2] & 0x40) == 0) {
    return reply(std::span(answer).first(4), limit);
  }
  if (packet[3] == 2 || packet[3] == 3) { // the disc's number, or the track's: none is known
    answer[3] = 20;
    answer[4] = packet[3];
    return reply(answer, limit);
  }
  const optical::QSubcode position = disc_->subcode_q(audio_at_);
  answer[3] = 12;
  answer[4] = 1;
  answer[5] = static_cast<std::uint8_t>(0x10 | position.control);
  answer[6] = position.track;
  answer[7] = position.index;
  put_time(&answer[8], msf ? audio_at_ + optical::kLeadInFrames : audio_at_, msf);
  put_time(&answer[12], position.relative.frames(), msf);
  return reply(std::span(answer).first(16), limit);
}

AtapiCd::Result AtapiCd::mode_sense(std::span<const std::uint8_t, kPacket> packet) {
  const auto limit = static_cast<std::size_t>(word_at(&packet[7]));
  const int page = packet[2] & 0x3F;
  const bool changeable = packet[2] >> 6 == 1;
  std::array<std::uint8_t, 96> answer{};
  std::size_t size = 8;
  // The disc: none, data, audio, or both.
  answer[2] = 0x70;
  if (disc_ != nullptr) {
    bool audio = false;
    bool data = false;
    for (const optical::CdTrack& track : disc_->tracks()) {
      (track.kind == optical::TrackKind::Audio ? audio : data) = true;
    }
    answer[2] = audio && data ? 3 : audio ? 2 : 1;
  }
  const auto put = [&](std::span<const std::uint8_t> bytes) {
    if (page != 0x3F && page != bytes[0]) {
      return;
    }
    std::ranges::copy(bytes, answer.begin() + static_cast<std::ptrdiff_t>(size));
    if (changeable) {
      std::fill_n(answer.begin() + static_cast<std::ptrdiff_t>(size) + 2, bytes.size() - 2, std::uint8_t{0});
    } else if (bytes[0] == 0x0E) {
      for (std::size_t port = 0; port < volume_.size(); ++port) {
        answer[size + 9 + port * 2] = volume_[port];
      }
    }
    size += bytes.size();
  };
  put(kErrorPage);
  put(kDevicePage);
  put(kAudioPage);
  put(kAbilityPage);
  if (page == kNecPage[0]) {
    put(kNecPage);
    bcd_times_ = true;
  }
  if (size == 8) {
    return fail(kIllegalRequest, kInvalidField);
  }
  answer[1] = static_cast<std::uint8_t>(size - 2);
  return reply(std::span(answer).first(size), limit);
}

void AtapiCd::take_parameters(std::span<const std::uint8_t> data) {
  // MODE SELECT's: only the audio page's volumes mean anything here.
  std::size_t at = 8;
  while (at + 2 <= data.size()) {
    const std::size_t size = std::size_t{data[at + 1]} + 2;
    if ((data[at] & 0x3F) == 0x0E && at + size <= data.size() && size == kAudioPage.size()) {
      for (std::size_t port = 0; port < volume_.size(); ++port) {
        volume_[port] = data[at + 9 + port * 2];
      }
    }
    at += size;
  }
}

// ---- audio ----

AtapiCd::Result AtapiCd::play(std::int32_t from, std::int32_t to) {
  if (from < 0 || from >= disc_->leadout() || to < from) {
    return fail(kIllegalRequest, kOutOfRange);
  }
  const optical::CdTrack* track = disc_->track_at(from);
  if (track == nullptr || track->kind != optical::TrackKind::Audio) {
    return fail(kIllegalRequest, kWrongTrack);
  }
  audio_at_ = from;
  audio_end_ = std::min(to, disc_->leadout());
  audio_sample_ = 0;
  audio_ = from == audio_end_ ? Audio::Ended : Audio::Playing;
  Result result;
  result.seeks = true;
  return result;
}

void AtapiCd::load_sector() {
  if (sector_held_ != audio_at_) {
    sector_held_ = audio_at_;
    const optical::CdTrack* track = disc_->track_at(audio_at_);
    if (track == nullptr || track->kind != optical::TrackKind::Audio || !disc_->read_raw(audio_at_, sector_)) {
      sector_.fill(0);
    }
  }
}

std::array<std::int16_t, 2> AtapiCd::next_sample() {
  if (audio_ != Audio::Playing || disc_ == nullptr) {
    return {0, 0};
  }
  load_sector();
  const auto at = static_cast<std::size_t>(audio_sample_) * 4;
  std::array<std::int16_t, 2> result{};
  for (std::size_t side = 0; side < 2; ++side) {
    const auto sample = static_cast<std::int16_t>(sector_[at + side * 2] | sector_[at + side * 2 + 1] << 8);
    result[side] = static_cast<std::int16_t>(sample * volume_[side] / 255);
  }
  if (++audio_sample_ == kSamplesASector) {
    audio_sample_ = 0;
    if (++audio_at_ >= audio_end_) {
      audio_ = Audio::Ended;
    }
  }
  return result;
}

void AtapiCd::sync_state(emu::StateArchive& archive) {
  archive.section("atapi_cd", 1, [&] {
    archive.sync("changed", changed_);
    archive.sync("sense_key", sense_key_);
    archive.sync("sense_code", sense_code_);
    archive.sync("bcd_times", bcd_times_);
    archive.sync_vector("data", data_);
    archive.sync("block", block_);
    archive.sync("blocks_left", blocks_left_);
    archive.sync("sector_bytes", sector_bytes_);
    archive.sync("audio", audio_);
    archive.sync("audio_at", audio_at_);
    archive.sync("audio_end", audio_end_);
    archive.sync("audio_sample", audio_sample_);
    archive.sync_array("volume", std::span(volume_));
  });
  if (archive.is_reading()) {
    sector_held_ = -1;
  }
}

} // namespace vitrine::devices
