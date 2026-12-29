// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari2600/supercharger_tape.h"

#include "devices/storage/tape/recording/tape_recording.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::cores::atari2600 {
namespace {

constexpr std::int64_t kFine = 256; // parts of a sample that a crossing is known to
constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kHeaderPages = 3;  // the byte with how many there are
constexpr std::size_t kHeaderNumber = 5; // and the one with the load's number, 0 for a program's first
constexpr std::size_t kMostPages = 24;
constexpr std::size_t kPage = 256;
constexpr std::size_t kBlock = 2 + kPage; // its place and its checksum come first
constexpr unsigned kSum = 0x55;           // of a header, and of each block
constexpr std::size_t kHeaderAt = 0x2000;
constexpr std::size_t kPlacesAt = 0x2010;
constexpr std::size_t kSumsAt = 0x2040;

// The lengths of the sound's cycles, from one passage through nought to the next the same way.
std::vector<std::int64_t> cycles(devices::TapeRecording& tape, int loudest, int sign) {
  constexpr int kNoise = 32; // the part of the loudest that doesn't count
  const int enough = std::max(loudest / kNoise, 1);
  std::vector<std::int64_t> lengths;
  std::int64_t last = -1;
  std::int64_t crossing = -1; // the newest, not yet sure
  int before = 0;
  bool low = false;
  for (std::int64_t time = 0; time < tape.length(); ++time) {
    const auto sample = tape.at(time);
    const int now = sign * (sample.left + sample.right) / 2;
    if (before < 0 && now >= 0) {
      crossing = (time - 1) * kFine + -before * kFine / (now - before);
    }
    if (now < -enough) {
      low = true;
    } else if (low && now > enough) {
      low = false;
      if (last >= 0) {
        lengths.push_back(crossing - last);
      }
      last = crossing;
    }
    before = now;
  }
  return lengths;
}

struct Load {
  std::vector<std::uint8_t> bytes;
  std::size_t end = 0; // the cycle after it
};

unsigned sum(std::span<const std::uint8_t> bytes) { return std::accumulate(bytes.begin(), bytes.end(), 0u) & 0xFF; }

// Reads the header and the blocks from a cycle on. `middle` divides the short cycles from the long ones.
std::optional<Load> read_load(std::span<const std::int64_t> lengths, std::size_t from, std::int64_t middle) {
  Load load;
  std::size_t wanted = kHeaderSize;
  load.end = from;
  while (load.bytes.size() < wanted) {
    unsigned byte = 0;
    for (int bit = 0; bit < 8; ++bit, ++load.end) {
      if (load.end >= lengths.size() || lengths[load.end] > 2 * middle) {
        return std::nullopt; // the sound stops
      }
      byte = byte << 1 | (lengths[load.end] > middle ? 1u : 0u);
    }
    load.bytes.push_back(static_cast<std::uint8_t>(byte));
    if (load.bytes.size() == kHeaderSize) {
      const std::size_t pages = load.bytes[kHeaderPages];
      if (sum(load.bytes) != kSum || pages == 0 || pages > kMostPages) {
        return std::nullopt;
      }
      wanted += pages * kBlock;
    }
  }
  for (std::size_t at = kHeaderSize; at < wanted; at += kBlock) {
    if (sum(std::span(load.bytes).subspan(at, kBlock)) != kSum) {
      return std::nullopt;
    }
  }
  return load;
}

// A load comes after many bytes of 55h, whose cycles are short and long by turns, and one of 54h.
std::vector<std::vector<std::uint8_t>> loads(std::span<const std::int64_t> lengths) {
  constexpr std::size_t kEnough = 64; // turns in a row
  constexpr std::size_t kLook = 32;   // of them, to find the middle by
  std::vector<std::vector<std::uint8_t>> found;
  std::size_t turns = 0;
  bool longer = false;
  for (std::size_t at = 0; at + 1 < lengths.size(); ++at) {
    const auto [less, more] = std::minmax({lengths[at], lengths[at + 1]});
    const bool one_is_long = less * 6 < more * 5 && more * 4 < less * 7;
    if (one_is_long && (turns == 0 || (lengths[at] > lengths[at + 1]) != longer)) {
      ++turns;
    } else {
      if (turns >= kEnough) {
        const auto recent = lengths.subspan(at - kLook, kLook);
        const std::int64_t middle =
            std::accumulate(recent.begin(), recent.end(), std::int64_t{0}) / static_cast<std::int64_t>(kLook);
        if (lengths[at] < middle && lengths[at + 1] < middle) {
          if (auto load = read_load(lengths, at + 2, middle)) {
            found.push_back(std::move(load->bytes));
            at = load->end - 1;
          }
        }
      }
      turns = 0;
    }
    if (at + 1 < lengths.size()) {
      longer = lengths[at] > lengths[at + 1];
    }
  }
  return found;
}

} // namespace

bool is_recording(std::span<const std::uint8_t> file) {
  constexpr std::string_view kWave = "RIFF";
  constexpr std::string_view kFlac = "fLaC";
  const auto starts = [&](std::string_view with) {
    return file.size() > with.size() && std::equal(with.begin(), with.end(), file.begin());
  };
  return starts(kWave) || starts(kFlac);
}

std::vector<std::uint8_t> read_supercharger_tape(std::vector<std::uint8_t> recording) {
  devices::TapeRecording tape(std::move(recording));
  int loudest = 0;
  for (std::int64_t time = 0; time < tape.length(); ++time) {
    const auto sample = tape.at(time);
    loudest = std::max(loudest, std::abs((sample.left + sample.right) / 2));
  }
  auto found = loads(cycles(tape, loudest, 1));
  if (auto other = loads(cycles(tape, loudest, -1)); other.size() > found.size()) {
    found = std::move(other);
  }
  if (found.empty()) {
    throw std::runtime_error("There is no Supercharger program on this recording, or none that can be read.");
  }
  if (std::none_of(found.begin(), found.end(), [](const auto& load) { return load[kHeaderNumber] == 0; })) {
    throw std::runtime_error("The first part of the program on this recording is damaged.");
  }

  std::vector<std::uint8_t> image;
  for (std::size_t number = 0; number < found.size(); ++number) {
    const auto& bytes = found[number];
    const auto here = found.begin() + static_cast<std::ptrdiff_t>(number);
    if (std::find(found.begin(), here, bytes) != here) {
      continue; // some tapes have a program twice
    }
    const std::size_t start = image.size();
    image.resize(start + kSuperchargerLoad);
    const auto load = std::span(image).subspan(start);
    std::copy_n(bytes.begin(), kHeaderSize, load.begin() + kHeaderAt);
    for (std::size_t page = 0; page < bytes[kHeaderPages]; ++page) {
      const auto block = std::span(bytes).subspan(kHeaderSize + page * kBlock, kBlock);
      load[kPlacesAt + page] = block[0];
      load[kSumsAt + page] = block[1];
      std::copy_n(block.begin() + 2, kPage, load.begin() + static_cast<std::ptrdiff_t>(page * kPage));
    }
  }
  return image;
}

} // namespace vitrine::cores::atari2600
