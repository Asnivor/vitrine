// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdicdic.cpp, Copyright (c) Ryan Holtz, Vincent Halver

#include "devices/storage/optical/cdic/cdic.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// Where things are in a sector.
constexpr std::size_t kHeader = 12;
constexpr std::size_t kMode = 15;
constexpr std::size_t kSubheader = 20; // the second copy: file, channel, submode, coding
constexpr std::size_t kData = 24;
constexpr std::size_t kSubheaderInRam = kSubheader - kHeader;

// The submode.
constexpr std::uint8_t kEndOfRecord = 0x01;
constexpr std::uint8_t kVideo = 0x02;
constexpr std::uint8_t kSound = 0x04;
constexpr std::uint8_t kProgram = 0x08;
constexpr std::uint8_t kTrigger = 0x10;
constexpr std::uint8_t kSecondForm = 0x20;
constexpr std::uint8_t kEndOfFile = 0x80;

constexpr std::uint16_t kNowhere = 0xFFFF;
constexpr int kPlainRate = 44'100;

constexpr std::uint8_t to_digits(int value) { return static_cast<std::uint8_t>((value / 10) << 4 | value % 10); }
constexpr int from_digits(unsigned digits) { return static_cast<int>((digits >> 4 & 15) * 10 + (digits & 15)); }

std::uint16_t checksum(std::span<const std::uint8_t> bytes) {
  constexpr unsigned kPolynomial = 0x1021;
  unsigned sum = 0;
  for (const std::uint8_t byte : bytes) {
    sum ^= static_cast<unsigned>(byte) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      sum = (sum << 1) ^ ((sum & 0x8000) != 0 ? kPolynomial : 0);
    }
  }
  return static_cast<std::uint16_t>(sum);
}

} // namespace

void Cdic::reset() {
  command_ = 0;
  time_ = 0;
  file_ = 0;
  channels_ = 0xFFFFFFFF;
  sound_channels_ = 0xFFFF;
  sound_buffer_ = 0;
  sector_buffer_ = 0;
  sound_control_ = 0;
  vector_ = 0x0F;
  data_control_ = 0;
  stop_reading();
  sound_left_ = 0;
  sound_length_ = 0;
  plays_ram_ = false;
  sound_place_ = kNowhere;
  decoder_.reset();
  attenuation_.fill(0xFF);
  muted_ = false;
  sound_.clear();
  played_ = 0;
}

// ---- the memory and the registers ----

std::uint16_t Cdic::ram_word(std::uint32_t offset) const {
  offset &= 0x3FFE;
  return offset < kRamSize ? static_cast<std::uint16_t>(ram_[offset] << 8 | ram_[offset + 1]) : std::uint16_t{0};
}

void Cdic::set_ram_word(std::uint32_t offset, std::uint16_t value) {
  offset &= 0x3FFE;
  if (offset < kRamSize) {
    ram_[offset] = static_cast<std::uint8_t>(value >> 8);
    ram_[offset + 1] = static_cast<std::uint8_t>(value);
  }
}

std::uint16_t Cdic::peek(std::uint32_t offset) const {
  switch (offset & 0x3FFE) {
  case 0x3C00:
    return command_;
  case 0x3C02:
    return static_cast<std::uint16_t>(time_ >> 16);
  case 0x3C04:
    return static_cast<std::uint16_t>(time_);
  case 0x3C06:
    return file_;
  case 0x3C08:
    return static_cast<std::uint16_t>(channels_ >> 16);
  case 0x3C0A:
    return static_cast<std::uint16_t>(channels_);
  case 0x3C0C:
    return sound_channels_;
  case 0x3FF4:
    return sound_buffer_;
  case 0x3FF6:
    return sector_buffer_;
  case 0x3FFA: // whether it plays out of the memory just now
    return static_cast<std::uint16_t>((sound_control_ & 0xF7FF) |
                                      (plays_ram_ && sound_place_ != kNowhere ? 0x0800 : 0));
  case 0x3FFE:
    return data_control_;
  default:
    return ram_word(offset);
  }
}

std::uint16_t Cdic::read(std::uint32_t offset) {
  const std::uint16_t value = peek(offset);
  switch (offset & 0x3FFE) {
  case 0x3FF4:
    sound_buffer_ &= 0x7FFF;
    break;
  case 0x3FF6:
    sector_buffer_ &= 0x7FFF;
    break;
  case 0x3FFA: // that it has become idle is told once
    sound_control_ &= 0xFFFE;
    break;
  default:
    break;
  }
  return value;
}

void Cdic::write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  const auto combine = [value, mask](std::uint32_t before) {
    return static_cast<std::uint16_t>((before & ~std::uint32_t{mask}) | (value & mask));
  };
  offset &= 0x3FFE;
  switch (offset) {
  case 0x3C00:
    command_ = combine(command_);
    break;
  case 0x3C02:
    time_ = static_cast<std::uint32_t>(combine(time_ >> 16)) << 16 | (time_ & 0xFFFF);
    break;
  case 0x3C04:
    time_ = (time_ & 0xFFFF0000) | combine(time_ & 0xFFFF);
    break;
  case 0x3C06:
    file_ = combine(file_);
    break;
  case 0x3C08:
    channels_ = static_cast<std::uint32_t>(combine(channels_ >> 16)) << 16 | (channels_ & 0xFFFF);
    break;
  case 0x3C0A:
    channels_ = (channels_ & 0xFFFF0000) | combine(channels_ & 0xFFFF);
    break;
  case 0x3C0C:
    sound_channels_ = combine(sound_channels_);
    break;
  case 0x3FF4:
    sound_buffer_ = combine(sound_buffer_);
    break;
  case 0x3FF6:
    sector_buffer_ = combine(sector_buffer_);
    break;
  case 0x3FFA:
    sound_control_ = combine(sound_control_);
    if ((sound_control_ & 0x2000) == 0) {
      if ((sound_control_ & 0x0800) != 0 && sound_left_ == 0) { // it is asked whether it is idle
        sound_control_ |= 1;
      }
      if (plays_ram_) {
        plays_ram_ = false;
        sound_left_ = 0;
        sound_length_ = 0;
      }
    } else if (!plays_ram_ || sound_place_ == kNowhere) {
      if (sound_place_ == kNowhere) {
        sound_place_ = sound_control_ & 0x3A00;
      }
      sound_length_ = 0;
      sound_left_ = 1;
      plays_ram_ = true;
      decoder_.reset();
    }
    break;
  case 0x3FFC:
    vector_ = combine(vector_);
    break;
  case 0x3FFE:
    data_control_ = combine(data_control_);
    if ((data_control_ & 0x8000) != 0) {
      command();
    }
    if ((data_control_ & 0x4000) == 0) {
      stop_reading();
      sector_buffer_ &= 0x7FFF; // the interrupt is only given while this bit is set
    }
    break;
  default:
    set_ram_word(offset, combine(ram_word(offset)));
    break;
  }
}

// ---- the commands ----

// The time as digits: minutes, seconds and frames, and in the frames' upper bit that a second's first one is meant.
std::int32_t Cdic::place() const {
  std::int32_t sector = (from_digits(time_ >> 24) * 60 + from_digits(time_ >> 16)) * kSectorsInSecond;
  if ((time_ & 0x8000) == 0) {
    sector += from_digits(time_ >> 8);
  }
  return sector >= optical::kLeadInFrames ? sector - optical::kLeadInFrames : sector;
}

void Cdic::begin_reading(Reading reading) {
  constexpr std::uint8_t kSearch = 6; // a shorter one is too fast for some programs
  reading_ = reading;
  sector_ = place();
  searches_ = kSearch;
}

void Cdic::stop_reading() {
  reading_ = Reading::None;
  sector_ = 0;
  searches_ = 0;
}

void Cdic::command() {
  data_control_ &= 0x7FFF;
  switch (command_) {
  case 0x23: // reset
  case 0x24:
    if (reading_ == Reading::None) {
      begin_reading(Reading::Mode1);
    }
    break;
  case 0x27:
    begin_reading(Reading::Contents);
    break;
  case 0x28:
    begin_reading(Reading::Sound);
    break;
  case 0x29:
  case 0x2C: // only to go there
    begin_reading(Reading::Mode1);
    break;
  case 0x2A:
    begin_reading(Reading::Mode2);
    break;
  case 0x2B:
    stop_reading();
    break;
  default: // 2Eh takes new channels, which count at once
    break;
  }
}

// ---- 75 times in a second ----

void Cdic::tick() {
  sound_tick();
  sector_tick();
}

void Cdic::sound_tick() {
  if (sound_left_ > 0 && --sound_left_ > 0) {
    return;
  }
  if (plays_ram_) {
    play_out_of_ram();
  }
}

// Two places in the memory hold a sector's sound each, and are played in turn. One without a coding ends it.
void Cdic::play_out_of_ram() {
  if (sound_place_ == kNowhere) {
    sound_left_ = 0;
    sound_length_ = 0;
    plays_ram_ = false;
    return;
  }
  const std::size_t at = sound_place_ & 0x3FFE;
  sound_place_ ^= 0x1A00;
  const bool goes_on = sound_length_ != 0;
  const std::size_t data = at + kData - kHeader;
  const std::uint8_t coding = data <= kRamSize ? ram_[at + kSubheaderInRam + 3] : std::uint8_t{0xFF};
  if (coding != 0xFF && data + XaAdpcm::kSectorBytes <= kRamSize) {
    const XaAdpcm::Coding kind(coding);
    sound_length_ = kind.is_known() ? static_cast<std::uint8_t>(kind.sectors()) : std::uint8_t{0};
    sound_left_ = sound_length_;
    std::array<std::uint8_t, XaAdpcm::kSectorBytes> packed{};
    std::copy_n(ram_.begin() + static_cast<std::ptrdiff_t>(data), packed.size(), packed.begin());
    play_packed(kind, packed);
  } else {
    sound_place_ = kNowhere;
    sound_left_ = 0;
    sound_control_ |= 1;
  }
  if (goes_on) {
    sound_buffer_ |= 0x8000;
  }
}

void Cdic::sector_tick() {
  if (reading_ == Reading::None) {
    return;
  }
  if (searches_ != 0) {
    --searches_;
    return;
  }
  read_sector();
  if (reading_ != Reading::None) {
    ++sector_;
  }
}

// ---- sectors ----

// Takes the sectors of the wanted file, and of its wanted channels.
bool Cdic::selects(const Sector& sector) {
  const std::uint8_t submode = sector[kSubheader + 2];
  if (sector[kSubheader] << 8 != file_) {
    return false;
  }
  if ((submode & kEndOfFile) != 0) {
    reading_ = Reading::None; // once this one is in
  }
  if ((submode & (kEndOfFile | kTrigger | kEndOfRecord)) != 0) {
    return true;
  }
  return (submode & (kProgram | kSound | kVideo)) != 0 && (channels_ >> (sector[kSubheader + 1] & 31) & 1) != 0;
}

bool Cdic::selects_sound(const Sector& sector) const {
  const std::uint8_t submode = sector[kSubheader + 2];
  const unsigned channel = sector[kSubheader + 1];
  return (submode & kSecondForm) != 0 && (submode & kSound) != 0 && channel < 16 &&
         (sound_channels_ >> channel & 1) != 0;
}

void Cdic::read_sector() {
  Sector sector{};
  if (disc_ != nullptr) {
    disc_->read_raw(sector_, sector);
  }
  const Reading reading = reading_;
  bool is_sound = false;
  if (reading == Reading::Mode2 && sector[kMode] == 2) {
    if (!selects(sector)) {
      return;
    }
    is_sound = selects_sound(sector);
    if (is_sound) {
      const XaAdpcm::Coding coding(sector[kSubheader + 3]);
      sound_left_ = coding.is_known() ? static_cast<std::uint8_t>(coding.sectors()) : std::uint8_t{0};
      plays_ram_ = false;
      sound_place_ = kNowhere;
      play_packed(coding, std::span(sector).subspan<kData, XaAdpcm::kSectorBytes>());
    }
  } else if (reading == Reading::Sound) {
    sound_left_ = 2;
    plays_ram_ = false;
    sound_place_ = kNowhere;
    play_plain(sector);
  }
  store(sector, reading == Reading::Contents ? contents() : position());
  if (reading_ == Reading::None || command_ == 0x23 || command_ == 0x24) {
    stop_reading();
  }
}

// The disc's list of contents, as it is said over and over before the first track: the sound tracks, then what the
// first and the last one are and where the disc ends, each three times. CD-i tracks aren't in it.
Cdic::Subcode Cdic::contents() const {
  struct Entry {
    std::uint8_t control, point;
    std::array<std::uint8_t, 3> time;
  };
  constexpr std::uint8_t kSoundTrack = 0x01;
  constexpr std::uint8_t kDataTrack = 0x41;
  std::vector<Entry> entries;
  int first = 0;
  int last = 0;
  bool has_data = false;
  const auto digits = [](std::int32_t sector) {
    const optical::Msf time = optical::Msf::from_frames(sector + optical::kLeadInFrames);
    return std::array{to_digits(time.minute), to_digits(time.second), to_digits(time.frame)};
  };
  if (disc_ != nullptr) {
    for (const optical::CdTrack& track : disc_->tracks()) {
      if (track.kind != optical::TrackKind::Audio) {
        has_data = true;
        continue;
      }
      first = first != 0 ? first : track.number;
      last = track.number;
      entries.push_back({kSoundTrack, to_digits(track.number), digits(track.start)});
    }
  }
  const std::uint8_t control = last != 0 ? kSoundTrack : kDataTrack;
  const std::uint8_t kind = has_data ? 0x10 : 0x00; // a CD-i disc
  entries.push_back({has_data ? kDataTrack : kSoundTrack, 0xA0, {to_digits(first != 0 ? first : 1), kind, 0}});
  entries.push_back({control, 0xA1, {to_digits(last), 0, 0}});
  entries.push_back({control, 0xA2, digits(disc_ != nullptr ? disc_->leadout() : 0)});
  const auto turn = static_cast<std::size_t>(std::max(sector_, 0)) / 3 % entries.size();
  const Entry& entry = entries[turn];
  const auto now = digits(sector_);
  return {entry.control, 0, entry.point, now[0], now[1], now[2], 0, entry.time[0], entry.time[1], entry.time[2]};
}

Cdic::Subcode Cdic::position() const {
  const optical::QSubcode now = disc_ != nullptr ? disc_->subcode_q(sector_) : optical::QSubcode{};
  const auto control = static_cast<std::uint8_t>(now.control << 4 | 1);
  const std::uint8_t track = now.track == 0xAA ? now.track : to_digits(now.track);
  return {control,
          track,
          to_digits(now.index),
          to_digits(now.relative.minute),
          to_digits(now.relative.second),
          to_digits(now.relative.frame),
          0,
          to_digits(now.absolute.minute),
          to_digits(now.absolute.second),
          to_digits(now.absolute.frame)};
}

// Into one of two places in turn; sound for the listener goes into two others, so that it doesn't push out the data.
void Cdic::store(const Sector& sector, const Subcode& subcode) {
  constexpr std::size_t kPlace = 0x0A00;
  data_control_ = static_cast<std::uint16_t>((data_control_ ^ 1) & 0xFFFB);
  std::size_t at = (data_control_ & 1U) * kPlace;
  std::copy_n(sector.begin() + kHeader, kSubheaderInRam, ram_.begin() + static_cast<std::ptrdiff_t>(at));
  if (command_ == 0x2A && selects_sound(sector)) {
    data_control_ |= 4;
    at += 4 * kPlace;
  }
  at += kSubheaderInRam;
  std::copy(sector.begin() + kSubheader, sector.end(), ram_.begin() + static_cast<std::ptrdiff_t>(at));
  at += sector.size() - kSubheader;
  Subcode whole = subcode;
  const std::uint16_t sum = checksum(std::span(whole).first(kSubcode - 2));
  whole[kSubcode - 2] = static_cast<std::uint8_t>(sum >> 8);
  whole[kSubcode - 1] = static_cast<std::uint8_t>(sum);
  for (const std::uint8_t byte : whole) { // each in the lower half of a word
    set_ram_word(static_cast<std::uint32_t>(at), byte);
    at += 2;
  }
  sector_buffer_ |= 0x8000;
  data_control_ |= 0x4000;
}

// ---- the sound ----

void Cdic::begin_sound(int rate) {
  constexpr std::size_t kMostWaiting = 1024;
  sound_.erase(sound_.begin(), sound_.begin() + static_cast<std::ptrdiff_t>(played_));
  played_ = 0;
  if (rate != sound_rate_) {
    sound_.clear();
    sound_rate_ = rate;
  }
  if (sound_.size() > kMostWaiting) { // what was to come of another piece
    sound_.erase(sound_.begin(), sound_.end() - static_cast<std::ptrdiff_t>(kMostWaiting));
  }
  muted_ = false;
}

void Cdic::play_packed(XaAdpcm::Coding coding, std::span<const std::uint8_t, XaAdpcm::kSectorBytes> data) {
  constexpr int kFull = 255;
  begin_sound(XaAdpcm::kRate);
  const std::size_t from = sound_.size();
  decoder_.decode(coding, data, sound_);
  for (Sample& sample : std::span(sound_).subspan(from)) {
    const int left = sample[0] * attenuation_[0] + sample[1] * attenuation_[3];
    const int right = sample[0] * attenuation_[1] + sample[1] * attenuation_[2];
    sample[0] = static_cast<std::int16_t>(std::clamp(left / kFull, -32'768, 32'767));
    sample[1] = static_cast<std::int16_t>(std::clamp(right / kFull, -32'768, 32'767));
  }
}

void Cdic::play_plain(const Sector& sector) {
  begin_sound(kPlainRate);
  for (std::size_t at = 0; at < sector.size(); at += 4) {
    const auto level = [&](std::size_t place) {
      return static_cast<std::int16_t>(static_cast<std::uint16_t>(sector[place] | sector[place + 1] << 8));
    };
    sound_.push_back({level(at), level(at + 2)});
  }
}

Cdic::Sample Cdic::next_sample() {
  if (played_ >= sound_.size()) {
    return {};
  }
  const Sample sample = sound_[played_++];
  return muted_ ? Sample{} : sample;
}

void Cdic::sync_state(emu::StateArchive& archive) {
  constexpr std::uint32_t kMost = 0x10000;
  archive.section("cdic", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("command", command_);
    archive.sync("time", time_);
    archive.sync("file", file_);
    archive.sync("channels", channels_);
    archive.sync("sound_channels", sound_channels_);
    archive.sync("sound_buffer", sound_buffer_);
    archive.sync("sector_buffer", sector_buffer_);
    archive.sync("sound_control", sound_control_);
    archive.sync("vector", vector_);
    archive.sync("data_control", data_control_);
    archive.sync("reading", reading_);
    archive.sync("searches", searches_);
    archive.sync("sector", sector_);
    archive.sync("sound_left", sound_left_);
    archive.sync("sound_length", sound_length_);
    archive.sync("plays_ram", plays_ram_);
    archive.sync("sound_place", sound_place_);
    decoder_.sync_state(archive);
    archive.sync_array("attenuation", std::span(attenuation_));
    archive.sync("muted", muted_);
    archive.sync("sound_rate", sound_rate_);
    sound_.erase(sound_.begin(), sound_.begin() + static_cast<std::ptrdiff_t>(played_));
    played_ = 0;
    auto count = static_cast<std::uint32_t>(sound_.size());
    archive.sync("samples", count);
    sound_.resize(std::min(count, kMost));
    for (Sample& sample : sound_) {
      archive.sync_array("sample", std::span(sample));
    }
  });
}

} // namespace vitrine::devices
