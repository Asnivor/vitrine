// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and the signal are those that the HomeLabs' ROMs write and read: see the README.

#include "devices/storage/tape/formats/homelab_htp/homelab_htp.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kMark = 0xA5;
constexpr std::size_t kLongestName = 255;
constexpr std::size_t kFieldSize = 4; // the address and the length
constexpr std::size_t kAddressSpace = 0x10000;

// An eighth of a bit: 562 cycles of the HomeLab 3's 3 MHz, in the tape formats' 3.5 MHz.
constexpr int kCell = 562 * 7 / 6;
constexpr int kGapCells = 3;
constexpr int kEndCells = 400; // the quiet after the last file

// A file's place in the image.
struct Found {
  HomelabFile file;
  std::size_t first = 0; // its zeros
  std::size_t end = 0;   // after its sum, or the image's end
  std::size_t missing = 0; // bytes of its memory
  std::uint8_t sum = 0;    // that the bytes there are have
  bool has_sum = false;
};

std::string readable(std::span<const std::uint8_t> characters) {
  std::string text;
  for (const std::uint8_t character : characters) {
    switch (character) {
    case '@': text += "Á"; break;
    case '[': text += "É"; break;
    case '\\': text += "Ö"; break;
    case ']': text += "Ü"; break;
    case '_': text += "Ó"; break;
    case 0x7F: text += "á"; break;
    case '{': text += "é"; break;
    case '|': text += "ö"; break;
    case '}': text += "ü"; break;
    case '~': text += "ó"; break;
    default:
      if (character >= 0x20 && character < 0x7F) {
        text += static_cast<char>(character);
      }
    }
  }
  return text;
}

std::optional<Found> file_at(std::span<const std::uint8_t> image, std::size_t first) {
  std::size_t at = first;
  while (at < image.size() && image[at] == 0) {
    ++at;
  }
  if (at == first || at >= image.size() || image[at] != kMark) {
    return std::nullopt;
  }
  ++at;
  const std::size_t name = at;
  while (at < image.size() && image[at] != 0) {
    ++at;
  }
  if (at - name > kLongestName || at + 1 + kFieldSize > image.size()) {
    return std::nullopt;
  }
  Found found;
  found.first = first;
  found.file.name = readable(image.subspan(name, at - name));
  ++at;
  found.file.address = static_cast<std::uint16_t>(image[at] | (image[at + 1] << 8));
  const auto length = static_cast<std::size_t>(image[at + 2] | (image[at + 3] << 8));
  at += kFieldSize;
  if (length == 0 || found.file.address + length > kAddressSpace) {
    return std::nullopt;
  }
  const auto data = image.subspan(at, std::min(length, image.size() - at));
  found.file.data.assign(data.begin(), data.end());
  found.missing = length - data.size();
  for (const std::uint8_t value : data) {
    found.sum = static_cast<std::uint8_t>(found.sum + value);
  }
  at += data.size();
  if (at < image.size()) {
    found.has_sum = true;
    found.file.whole = image[at] == found.sum;
    ++at;
  }
  found.end = at;
  return found;
}

std::vector<Found> find_files(std::span<const std::uint8_t> image) {
  std::vector<Found> files;
  std::size_t at = 0;
  while (auto found = file_at(image, at)) {
    at = found->end;
    files.push_back(std::move(*found));
  }
  return files;
}

// Writes a tape's pulses. A bit is three quiet cells, one that has a pulse for a one, three quiet cells and a pulse.
class Writer {
public:
  explicit Writer(TapeBlock& block) : block_(block) {}

  void cells(int count, bool level) {
    if (level == level_) {
      waiting_ += count * kCell;
      return;
    }
    flush();
    level_ = level;
    waiting_ = count * kCell;
  }
  void byte(std::uint8_t value) {
    for (int bit = 7; bit >= 0; --bit) {
      cells(kGapCells, false);
      cells(1, ((value >> bit) & 1) != 0);
      cells(kGapCells, false);
      cells(1, true);
    }
  }
  void flush() {
    if (waiting_ > 0) {
      block_.add_period(waiting_, level_);
      waiting_ = 0;
    }
  }

private:
  TapeBlock& block_;
  bool level_ = false;
  int waiting_ = 0;
};

} // namespace

bool is_homelab_htp(std::span<const std::uint8_t> image) {
  const auto found = file_at(image, 0);
  return found && found->file.whole;
}

std::vector<HomelabFile> read_homelab_htp(std::span<const std::uint8_t> image) {
  std::vector<HomelabFile> files;
  for (Found& found : find_files(image)) {
    files.push_back(std::move(found.file));
  }
  if (files.empty()) {
    throw TapeFormatError("Not a HomeLab tape: it needs zeros, A5 and a file's name, address and length");
  }
  return files;
}

std::vector<TapeBlock> homelab_tape_blocks(std::span<const std::uint8_t> image) {
  const auto files = find_files(image);
  if (files.empty()) {
    throw TapeFormatError("Not a HomeLab tape: it needs zeros, A5 and a file's name, address and length");
  }
  std::vector<TapeBlock> blocks;
  for (std::size_t index = 0; index < files.size(); ++index) {
    const Found& found = files[index];
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    block.add_info(TapeInfo::Title, found.file.name + ", " + std::to_string(found.file.data.size()) + " bytes");
    const auto bytes = image.subspan(found.first, found.end - found.first);
    block.data.assign(bytes.begin(), bytes.end());
    // what was cut off a file's end, so that the machine finishes with it
    block.data.insert(block.data.end(), found.missing, std::uint8_t{0});
    if (!found.has_sum) {
      block.data.push_back(found.sum);
    }
    const bool last = index + 1 == files.size();
    if (last) {
      block.data.push_back(0); // no other file
    }
    Writer writer(block);
    if (index == 0) {
      writer.cells(kGapCells, false);
      writer.cells(1, true);
    }
    for (const std::uint8_t value : block.data) {
      writer.byte(value);
    }
    if (last) {
      writer.cells(kEndCells, false);
    }
    writer.flush();
    blocks.push_back(std::move(block));
  }
  return blocks;
}

} // namespace vitrine::devices
