// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/msu1/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/msu1.h"

#include "cores/shared/slot_bay.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>

namespace vitrine::cores::snes {

namespace {

constexpr std::string_view kMagic = "Vitrine MSU-1 01";
constexpr std::string_view kTrackMagic = "MSU1";
enum class Part : std::uint32_t { Rom, Data, Track };
constexpr std::size_t kCount = 4;
constexpr std::size_t kEntry = 16; // the part, a track's number, the size
constexpr std::size_t kSampleBytes = 4;
// More than any frame has, so that none is made room for while one runs.
constexpr std::size_t kMostSteps = 0x4000;

void put(std::vector<std::uint8_t>& out, std::uint64_t value, int bytes) {
  for (int i = 0; i < bytes; ++i) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}

std::uint64_t take(std::span<const std::uint8_t> bytes, std::size_t at, int count) {
  std::uint64_t value = 0;
  for (int i = 0; i < count; ++i) {
    value |= std::uint64_t{bytes[at + static_cast<std::size_t>(i)]} << (8 * i);
  }
  return value;
}

bool starts_with(std::span<const std::uint8_t> bytes, std::string_view text) {
  return bytes.size() >= text.size() &&
         std::equal(text.begin(), text.end(), bytes.begin(), [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; });
}

// "Game" for "folder/Game.sfc".
std::string stem(std::string_view name) {
  name.remove_prefix(std::min(name.find_last_of('/') + 1, name.size()));
  return std::string(name.substr(0, name.rfind('.')));
}

// 12 for "Game-12.pcm".
std::optional<std::uint16_t> track_number(const std::string& name) {
  const auto dash = name.rfind('-');
  if (dash == std::string::npos) {
    return std::nullopt;
  }
  std::uint16_t number = 0;
  const char* const end = name.data() + name.size();
  const auto [at, error] = std::from_chars(name.data() + dash + 1, end, number);
  return error == std::errc{} && at == end ? std::optional(number) : std::nullopt;
}

} // namespace

std::optional<std::vector<std::uint8_t>> Msu1Pack::bundle(std::span<const emu::NamedFile> files) {
  constexpr std::array<std::string_view, 5> kRoms = {"sfc", "smc", "swc", "fig", "bin"};
  const emu::NamedFile* data = nullptr;
  std::vector<std::pair<std::uint16_t, const emu::NamedFile*>> tracks;
  std::vector<const emu::NamedFile*> roms;
  for (const auto& file : files) {
    const auto type = file_extension(file.name);
    if (type == "msu") {
      data = &file;
    } else if (type == "pcm" && starts_with(file.data, kTrackMagic)) {
      if (const auto number = track_number(stem(file.name))) {
        tracks.emplace_back(*number, &file);
      }
    } else if (std::ranges::find(kRoms, type) != kRoms.end()) {
      roms.push_back(&file);
    }
  }
  if (roms.empty() || (data == nullptr && tracks.empty())) {
    return std::nullopt;
  }
  const auto* rom = roms.front();
  if (roms.size() > 1) { // the one that the data is named after
    const auto named = std::ranges::find_if(
        roms, [&](const emu::NamedFile* file) { return data != nullptr && stem(file->name) == stem(data->name); });
    if (named == roms.end()) {
      return std::nullopt;
    }
    rom = *named;
  }
  std::ranges::sort(tracks, {}, &std::pair<std::uint16_t, const emu::NamedFile*>::first);

  std::vector<std::uint8_t> out;
  std::size_t size = kMagic.size() + kCount + (tracks.size() + 2) * kEntry + rom->data.size();
  size += data != nullptr ? data->data.size() : 0;
  for (const auto& [number, file] : tracks) {
    size += file->data.size();
  }
  out.reserve(size);
  for (const char c : kMagic) {
    out.push_back(static_cast<std::uint8_t>(c));
  }
  put(out, tracks.size() + (data != nullptr ? 2U : 1U), kCount);
  const auto entry = [&](Part part, std::uint16_t number, const emu::NamedFile& file) {
    put(out, static_cast<std::uint32_t>(part), 4);
    put(out, number, 4);
    put(out, file.data.size(), 8);
  };
  const auto contents = [&](const emu::NamedFile& file) { out.insert(out.end(), file.data.begin(), file.data.end()); };
  entry(Part::Rom, 0, *rom);
  if (data != nullptr) {
    entry(Part::Data, 0, *data);
  }
  for (const auto& [number, file] : tracks) {
    entry(Part::Track, number, *file);
  }
  contents(*rom);
  if (data != nullptr) {
    contents(*data);
  }
  for (const auto& track : tracks) {
    contents(*track.second);
  }
  return out;
}

std::optional<Msu1Pack> Msu1Pack::open(std::span<const std::uint8_t> image) {
  const std::size_t head = kMagic.size() + kCount;
  if (image.size() < head || !starts_with(image, kMagic)) {
    return std::nullopt;
  }
  const auto count = static_cast<std::size_t>(take(image, kMagic.size(), kCount));
  if (count > (image.size() - head) / kEntry) {
    return std::nullopt;
  }
  Msu1Pack pack;
  std::size_t at = head + count * kEntry;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t entry = head + i * kEntry;
    const std::uint64_t size = take(image, entry + 8, 8);
    if (size > image.size() - at) {
      return std::nullopt;
    }
    const auto bytes = image.subspan(at, static_cast<std::size_t>(size));
    at += bytes.size();
    switch (static_cast<Part>(take(image, entry, 4))) {
    case Part::Rom: pack.rom = bytes; break;
    case Part::Data: pack.data = bytes; break;
    case Part::Track: pack.tracks.emplace_back(static_cast<std::uint16_t>(take(image, entry + 4, 4)), bytes); break;
    }
  }
  return pack;
}

Msu1::Msu1() { steps_.reserve(kMostSteps); }

void Msu1::insert(Msu1Pack pack) {
  there_ = !pack.rom.empty();
  pack_ = std::move(pack);
  open_track();
}

void Msu1::power_on(std::int64_t sample) {
  data_seek_ = data_place_ = 0;
  track_number_ = 0;
  place_ = 0;
  resume_track_ = kNoTrack;
  resume_place_ = 0;
  volume_ = 0;
  playing_ = repeats_ = false;
  sample_ = sample;
  left_ = right_ = 0;
  steps_.assign(1, {sample, 0, 0});
  open_track();
}

void Msu1::open_track() {
  const auto found =
      std::ranges::find(pack_.tracks, track_number_, &std::pair<std::uint16_t, std::span<const std::uint8_t>>::first);
  missing_ = found == pack_.tracks.end() || found->second.size() < kHeader;
  track_ = missing_ ? std::span<const std::uint8_t>{} : found->second;
  loop_ = kHeader;
  if (!missing_) {
    const std::uint64_t loop = kHeader + take(track_, kTrackMagic.size(), 4) * kSampleBytes;
    loop_ = loop > track_.size() ? kHeader : static_cast<std::uint32_t>(loop);
  }
}

void Msu1::run_to(std::int64_t sample, bool muted) {
  constexpr int kLoudest = 255;
  for (; sample_ < sample; ++sample_) {
    std::int32_t left = 0;
    std::int32_t right = 0;
    if (playing_) {
      if (std::size_t{place_} + kSampleBytes <= track_.size()) {
        left = static_cast<std::int16_t>(take(track_, place_, 2)) * volume_ / kLoudest;
        right = static_cast<std::int16_t>(take(track_, place_ + 2, 2)) * volume_ / kLoudest;
        place_ += kSampleBytes;
      } else if (repeats_) { // going back takes a sample's time
        place_ = loop_;
      } else {
        playing_ = false;
        place_ = kHeader;
      }
    }
    if (muted) {
      left = right = 0;
    }
    if ((left != left_ || right != right_) && steps_.size() < kMostSteps) {
      left_ = left;
      right_ = right;
      steps_.push_back({sample_, left, right});
    }
  }
}

std::uint8_t Msu1::read(unsigned number) {
  constexpr std::uint8_t kRevision = 2; // the one that can go on with a track where it was left
  constexpr std::string_view kName = "S-MSU1";
  switch (number) {
  case 0:
    return static_cast<std::uint8_t>(kRevision | (missing_ ? 0x08 : 0) | (playing_ ? 0x10 : 0) |
                                     (repeats_ ? 0x20 : 0)); // never busy: bits 6 and 7
  case 1: return data_place_ < pack_.data.size() ? pack_.data[data_place_++] : std::uint8_t{0};
  default: return static_cast<std::uint8_t>(kName[number - 2]);
  }
}

void Msu1::write(unsigned number, std::uint8_t value) {
  switch (number) {
  case 0:
  case 1:
  case 2:
  case 3: {
    const unsigned shift = number * 8;
    data_seek_ = (data_seek_ & ~(std::uint32_t{0xFF} << shift)) | std::uint32_t{value} << shift;
    if (number == 3) {
      data_place_ = data_seek_;
    }
    break;
  }
  case 4: track_number_ = static_cast<std::uint16_t>((track_number_ & 0xFF00) | value); break;
  case 5:
    track_number_ = static_cast<std::uint16_t>((track_number_ & 0x00FF) | value << 8);
    playing_ = repeats_ = false;
    place_ = kHeader;
    if (track_number_ == resume_track_) {
      place_ = resume_place_;
      resume_track_ = kNoTrack;
      resume_place_ = 0;
    }
    open_track();
    break;
  case 6: volume_ = value; break;
  default:
    if (missing_) {
      break;
    }
    playing_ = (value & 1) != 0;
    repeats_ = (value & 2) != 0;
    if (!playing_ && (value & 4) != 0) {
      resume_track_ = track_number_;
      resume_place_ = place_;
    }
    break;
  }
}

void Msu1::sync_state(emu::StateArchive& archive) {
  archive.sync("data_seek", data_seek_);
  archive.sync("data_place", data_place_);
  archive.sync("track", track_number_);
  archive.sync("place", place_);
  archive.sync("resume_track", resume_track_);
  archive.sync("resume_place", resume_place_);
  archive.sync("volume", volume_);
  archive.sync("playing", playing_);
  archive.sync("repeats", repeats_);
  archive.sync("sample", sample_);
  archive.sync("left", left_);
  archive.sync("right", right_);
  auto count = static_cast<std::uint32_t>(steps_.size());
  archive.sync("steps", count);
  steps_.resize(std::min<std::size_t>(count, kMostSteps));
  for (Step& step : steps_) {
    archive.sync("at", step.sample);
    archive.sync("left", step.left);
    archive.sync("right", step.right);
  }
  if (archive.is_reading()) {
    open_track();
  }
}

} // namespace vitrine::cores::snes
