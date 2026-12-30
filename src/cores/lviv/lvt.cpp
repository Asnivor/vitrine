// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The .lvt layout is documented by MAME's reader of it (src/lib/formats/lviv_lvt.cpp, BSD-3-Clause, Krzysztof
// Strzecha); the signal's lengths are those the machine's own ROM writes.

#include "cores/lviv/lvt.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string>

namespace vitrine::cores::lviv {
namespace {

constexpr std::string_view kSignature = "LVOV/2.0/";
constexpr std::size_t kNameSize = 6;
constexpr std::size_t kHeaderSize = kSignature.size() + 1 + kNameSize;

// The ROM's delay loops at &E2D2, which at 20/9 MHz give half waves of 1398 and 680 states, in the deck's periods of
// 1/3.5 MHz.
constexpr int kLongHalfWave = 2202;
constexpr int kShortHalfWave = 1071;
constexpr int kHeaderLeaderBits = 5120;
constexpr int kDataLeaderBits = 1280;
constexpr int kPauseMs = 1415;
constexpr int kTypeRepeats = 10;

bool is_recording(std::span<const std::uint8_t> image) {
  return image.size() > kHeaderSize && std::equal(kSignature.begin(), kSignature.end(), image.begin());
}

class SignalWriter {
public:
  explicit SignalWriter(devices::TapeBlock& block) : block_(block) {}

  void leader(int bits) {
    for (int bit = 0; bit < bits; ++bit) {
      write_bit(true);
    }
  }

  void write_byte(std::uint8_t value) {
    write_bit(false);
    for (int bit = 0; bit < 8; ++bit) {
      write_bit(((value >> bit) & 1) != 0);
    }
    write_bit(true);
    write_bit(true);
  }

private:
  void write_bit(bool one) {
    const int waves = one ? 2 : 1;
    const int half = one ? kShortHalfWave : kLongHalfWave;
    for (int wave = 0; wave < waves; ++wave) {
      block_.add_period(half, false);
      block_.add_period(half, true);
    }
  }

  devices::TapeBlock& block_;
};

const char* kind_of(std::uint8_t type) {
  switch (type) {
  case Recording::kMachineCode:
    return "machine code";
  case Recording::kBasic:
    return "BASIC";
  default:
    return "text";
  }
}

} // namespace

std::vector<Recording> read_lvt(std::span<const std::uint8_t> image) {
  if (!is_recording(image)) {
    throw devices::TapeFormatError("Not a PK-01 Lviv recording (.lvt): it doesn't begin with LVOV/2.0/");
  }
  std::vector<Recording> recordings;
  while (is_recording(image)) {
    const auto next = std::search(image.begin() + kHeaderSize, image.end(), kSignature.begin(), kSignature.end());
    Recording& recording = recordings.emplace_back();
    recording.type = image[kSignature.size()];
    const auto name = image.subspan(kSignature.size() + 1, kNameSize);
    recording.name.assign(name.begin(), name.end());
    recording.data.assign(image.begin() + kHeaderSize, next);
    image = image.subspan(static_cast<std::size_t>(next - image.begin()));
  }
  return recordings;
}

std::optional<std::vector<std::uint8_t>> join_parts(std::span<const emu::NamedFile> files) {
  constexpr int kFirstRank = 0, kPartRank = 1;
  constexpr std::array<std::uint8_t, 4> kReadKey{0xD4, '(', '8', ')'}; // FRE(8)
  struct Part {
    int rank;
    std::span<const std::uint8_t> data;
  };
  std::vector<Part> parts;
  std::string title;
  int firsts = 0;
  bool reads_keys = false;
  std::array<std::span<const std::uint8_t>, 2> extensions;
  for (const auto& file : files) {
    if (!is_recording(file.data)) {
      return std::nullopt;
    }
    std::string name = file.name;
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto dot = name.rfind('.');
    if (dot == std::string::npos || name.size() != dot + 4 || !name.substr(dot).starts_with(".lv")) {
      return std::nullopt;
    }
    if (name == "rashir.lvt" || name == "rashir2.lvt") {
      extensions[name == "rashir.lvt" ? 0 : 1] = file.data;
      continue;
    }
    const char kind = name.back();
    const bool first = kind == 't' || kind == 'r';
    if (!first && (kind < '0' || kind > '9')) {
      return std::nullopt;
    }
    name.resize(dot);
    if (!title.empty() && title != name) {
      return std::nullopt; // several programs
    }
    title = name;
    firsts += first ? 1 : 0;
    reads_keys = reads_keys || (first && !std::ranges::search(file.data, kReadKey).empty());
    parts.push_back({first ? kFirstRank : kPartRank + (kind - '0'), file.data});
  }
  const auto wanted = extensions[reads_keys ? 1 : 0];
  const auto extension = wanted.empty() ? extensions[reads_keys ? 0 : 1] : wanted;
  if (firsts != 1 || (parts.size() < 2 && extension.empty())) {
    return std::nullopt;
  }
  std::ranges::stable_sort(parts, {}, &Part::rank);
  parts.insert(parts.begin(), {0, extension});
  std::vector<std::uint8_t> tape;
  for (const Part& part : parts) {
    tape.insert(tape.end(), part.data.begin(), part.data.end());
  }
  return tape;
}

std::vector<devices::TapeBlock> tape_blocks(const Recording& recording) {
  std::vector<devices::TapeBlock> blocks(2);
  devices::TapeBlock& header = blocks[0];
  header.type = devices::TapeBlockType::PureData;
  header.add_info(devices::TapeInfo::Title, "Header: " + recording.name + ", " + kind_of(recording.type));
  SignalWriter header_signal(header);
  header_signal.leader(kHeaderLeaderBits);
  for (int repeat = 0; repeat < kTypeRepeats; ++repeat) {
    header_signal.write_byte(recording.type);
  }
  for (const char character : recording.name) {
    header_signal.write_byte(static_cast<std::uint8_t>(character));
  }
  header.pause_ms = kPauseMs;

  devices::TapeBlock& data = blocks[1];
  data.type = devices::TapeBlockType::PureData;
  data.add_info(devices::TapeInfo::Title,
                "Data: " + recording.name + ", " + std::to_string(recording.data.size()) + " bytes");
  SignalWriter data_signal(data);
  data_signal.leader(kDataLeaderBits);
  for (const std::uint8_t value : recording.data) {
    data_signal.write_byte(value);
  }
  data.pause_ms = kPauseMs;
  return blocks;
}

} // namespace vitrine::cores::lviv
