// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, nall/nall/decode/mmi.hpp, Copyright (c) 2004-2025 ares team,
// Near et al; thirdparty/qon/qon.h, Copyright (c) 2025 Roger Sanders

#include "devices/storage/optical/laserdisc/laser_disc.h"

#include "devices/storage/optical/laserdisc/qoi2.h"

#include <miniz.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::devices::optical {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint64_t number_at(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t size) {
  std::uint64_t value = 0;
  for (std::size_t index = 0; index < size && at + index < bytes.size(); ++index) {
    value |= std::uint64_t{bytes[at + index]} << (8 * index);
  }
  return value;
}

Bytes read_all(const DiscFile& file, std::uint64_t offset, std::uint64_t size) {
  if (offset > file.size() || size > file.size() - offset) {
    throw std::runtime_error("The LaserDisc's image is cut short.");
  }
  Bytes out(static_cast<std::size_t>(size));
  if (!out.empty() && !file.read(offset, out)) {
    throw std::runtime_error("The LaserDisc's image can't be read.");
  }
  return out;
}

// ---- the zip around it ----
// Read by its directory at the end, with the sizes past 4G that such an image has.
class Archive {
public:
  explicit Archive(DiscFile::Ptr file) : file_(std::move(file)) {
    constexpr std::size_t kEndRecord = 22;
    constexpr std::size_t kLongestRemark = 0xFFFF;
    const std::uint64_t tail = std::min<std::uint64_t>(file_->size(), kEndRecord + kLongestRemark);
    const std::uint64_t tail_at = file_->size() - tail;
    const Bytes end = read_all(*file_, tail_at, tail);
    std::size_t at = end.size() < kEndRecord ? 0 : end.size() - kEndRecord;
    while (at != 0 && number_at(end, at, 4) != 0x06054B50) {
      --at;
    }
    if (number_at(end, at, 4) != 0x06054B50) {
      throw std::runtime_error("The LaserDisc's image has no end: is it whole?");
    }
    std::uint64_t size = number_at(end, at + 12, 4);
    std::uint64_t start = number_at(end, at + 16, 4);
    constexpr std::size_t kLocator = 20;
    if (at >= kLocator && number_at(end, at - kLocator, 4) == 0x07064B50) {
      const Bytes large = read_all(*file_, number_at(end, at - kLocator + 8, 8), 56);
      if (number_at(large, 0, 4) == 0x06064B50) {
        size = number_at(large, 40, 8);
        start = number_at(large, 48, 8);
      }
    }
    constexpr std::uint64_t kMost = 16 << 20;
    if (size > kMost) {
      throw std::runtime_error("The LaserDisc's image has a bad directory.");
    }
    read_directory(read_all(*file_, start, size));
  }

  [[nodiscard]] bool has(const std::string& name) const { return entries_.contains(name); }
  // `whole`: one that was packed is unpacked in memory. Else it has to lie there as it is.
  [[nodiscard]] DiscFile::Ptr open(const std::string& name, bool whole) const {
    const auto found = entries_.find(name);
    if (found == entries_.end()) {
      throw std::runtime_error("The LaserDisc's image lacks " + name + ".");
    }
    constexpr std::size_t kLocalHeader = 30;
    const Entry& entry = found->second;
    const Bytes header = read_all(*file_, entry.place, kLocalHeader);
    const std::uint64_t data = entry.place + kLocalHeader + number_at(header, 26, 2) + number_at(header, 28, 2);
    if (entry.method == 0) {
      return DiscFile::part(file_, data, entry.size);
    }
    constexpr unsigned kDeflated = 8;
    if (entry.method != kDeflated || !whole) {
      throw std::runtime_error("The LaserDisc's image has " + name + " packed, which can't be played.");
    }
    const Bytes packed = read_all(*file_, data, entry.packed);
    Bytes out(static_cast<std::size_t>(entry.size));
    if (tinfl_decompress_mem_to_mem(out.data(), out.size(), packed.data(), packed.size(), 0) != out.size()) {
      throw std::runtime_error("The LaserDisc's image can't be unpacked.");
    }
    return DiscFile::of(std::move(out));
  }

private:
  struct Entry {
    unsigned method = 0;
    std::uint64_t packed = 0;
    std::uint64_t size = 0;
    std::uint64_t place = 0; // of its own header
  };

  void read_directory(const Bytes& list) {
    constexpr std::size_t kHeader = 46;
    constexpr std::uint64_t kElsewhere = 0xFFFFFFFF;
    for (std::size_t at = 0; at + kHeader <= list.size() && number_at(list, at, 4) == 0x02014B50;) {
      const std::size_t name_size = number_at(list, at + 28, 2);
      const std::size_t extra_size = number_at(list, at + 30, 2);
      const std::size_t extra = at + kHeader + name_size;
      const std::size_t next = extra + extra_size + number_at(list, at + 32, 2);
      if (next > list.size()) {
        break;
      }
      Entry entry;
      entry.method = static_cast<unsigned>(number_at(list, at + 10, 2));
      entry.packed = number_at(list, at + 20, 4);
      entry.size = number_at(list, at + 24, 4);
      entry.place = number_at(list, at + 42, 4);
      for (std::size_t field = extra; field + 4 <= extra + extra_size;) {
        constexpr unsigned kLargeSizes = 1;
        std::size_t value = field + 4;
        if (number_at(list, field, 2) == kLargeSizes) {
          for (std::uint64_t* const part : {&entry.size, &entry.packed, &entry.place}) {
            if (*part == kElsewhere) {
              *part = number_at(list, value, 8);
              value += 8;
            }
          }
        }
        field += 4 + number_at(list, field + 2, 2);
      }
      entries_[std::string(reinterpret_cast<const char*>(list.data()) + at + kHeader, name_size)] = entry;
      at = next;
    }
  }

  DiscFile::Ptr file_;
  std::map<std::string, Entry> entries_;
};

std::string text_of(const DiscFile& file) {
  const Bytes bytes = read_all(file, 0, file.size());
  return {bytes.begin(), bytes.end()};
}

std::string folder_of(const std::string& name) {
  const std::size_t slash = name.rfind('/');
  return slash == std::string::npos ? std::string{} : name.substr(0, slash + 1);
}

constexpr std::int32_t floor_part(std::int64_t value, std::int64_t of) {
  return static_cast<std::int32_t>(value >= 0 ? value / of : -((of - 1 - value) / of));
}

constexpr std::size_t kChannels = 3;

} // namespace

// ---- a side ----
std::int32_t LaserSide::frame_at(std::int32_t sector) {
  return floor_part(std::int64_t{sector} * 800 + 1001, 2002); // 30/1.001 to 75, to the nearest
}
std::int32_t LaserSide::sector_of(std::int32_t frame) { return floor_part(std::int64_t{frame} * 2002 + 400, 800); }

std::int32_t LaserSide::stored_frame(std::int32_t sector) const {
  const auto last = static_cast<std::int32_t>(places_.size()) - 1;
  return std::clamp(lead_in_ + frame_at(sector), 0, std::max(last, 0));
}

// "QON": a header, the place of each picture after the list of them, and then the pictures, each with its size.
void LaserSide::take_picture(DiscFile::Ptr file) {
  constexpr std::size_t kHeader = 24;
  constexpr std::size_t kPlace = 8;
  constexpr std::uint64_t kPlaceBits = 0xFFFF'FFFF'FFFF;
  constexpr std::uint64_t kFromTheLast = 1; // pictures that hold only what has changed
  const Bytes header = read_all(*file, 0, kHeader);
  const std::uint64_t lines = number_at(header, 8, 4);
  const std::uint64_t dots = number_at(header, 4, 4);
  const std::uint64_t count = number_at(header, 16, 4);
  constexpr std::uint64_t kNarrowest = 400;
  constexpr std::uint64_t kWidest = 4000;
  if (number_at(header, 0, 4) != 0x316E6F71 || lines != kLines || dots < kNarrowest || dots > kWidest || count == 0 ||
      header[12] != kChannels || (number_at(header, 14, 2) & kFromTheLast) != 0) {
    throw std::runtime_error("The LaserDisc's picture is of a kind that can't be played.");
  }
  width_ = static_cast<int>(dots);
  const Bytes list = read_all(*file, kHeader, count * kPlace);
  places_.resize(static_cast<std::size_t>(count));
  for (std::size_t index = 0; index < places_.size(); ++index) {
    places_[index] = kHeader + list.size() + (number_at(list, index * kPlace, kPlace) & kPlaceBits);
  }
  picture_ = std::move(file);
}

void LaserSide::read_frame(std::int32_t stored, std::vector<std::uint8_t>& dots) const {
  constexpr std::size_t kSize = 4;
  dots.clear();
  if (!picture_ || stored < 0 || static_cast<std::size_t>(stored) >= places_.size()) {
    return;
  }
  const std::uint64_t place = places_[static_cast<std::size_t>(stored)];
  std::array<std::uint8_t, kSize> size{};
  if (!picture_->read(place, size)) {
    return;
  }
  const std::uint64_t whole = std::uint64_t{kChannels} * static_cast<std::uint64_t>(width_) * kLines;
  const std::uint64_t packed_size = number_at(size, 0, kSize);
  if (packed_size > whole * 2) {
    return;
  }
  Bytes packed(static_cast<std::size_t>(packed_size));
  static_cast<void>(picture_->read(place + kSize, packed));
  dots.resize(static_cast<std::size_t>(whole));
  static_cast<void>(unpack_qoi2(packed, dots));
}

// IEC 60857: 24 bits of 2 us each, that change in their middle: up for a 1. The first is a 1, by which the others are
// found; where in the line it comes differs from disc to disc.
std::uint32_t LaserSide::line_code(std::span<const std::uint8_t> dots, int line) const {
  constexpr int kBits = 24;
  const auto level = [&](int dot) {
    const std::size_t at = static_cast<std::size_t>((line - 1) * width_ + dot) * kChannels;
    return at + 2 < dots.size() ? std::min({dots[at], dots[at + 1], dots[at + 2]}) : std::uint8_t{0};
  };
  // A bit is 9/286 of the line.
  const auto bits = [this](int quarters) { return width_ * 9 * quarters / (286 * 4); };
  constexpr std::uint8_t kRisen = 0x80;
  constexpr std::uint8_t kHigh = 0xC0;
  int start = width_ * 15 / 100;
  const int last = width_ * 25 / 100;
  const auto rises = [&](int from) {
    for (int dot = 0; dot < bits(1); ++dot) {
      if (level(from + dot) < kRisen) {
        return false;
      }
    }
    return true;
  };
  while (start < last && !rises(start)) {
    ++start;
  }
  if (start == last) {
    return 0;
  }
  start -= bits(2);
  std::uint32_t code = 0;
  for (int bit = 0; bit < kBits; ++bit) {
    const bool before = level(start + bits(bit * 4 + 1)) >= kHigh;
    const bool after = level(start + bits(bit * 4 + 3)) >= kHigh;
    if (before == after) {
      return 0;
    }
    code = code << 1 | (after ? 1U : 0U);
  }
  return code;
}

bool LaserSide::stops_player(std::span<const std::uint8_t> dots) const {
  constexpr std::uint32_t kStop = 0x82CFFF;
  if (constant_linear_ || dots.empty()) {
    return false;
  }
  for (const int line : {16, 279}) { // of either field, and once more in the line after
    const std::uint32_t code = line_code(dots, line);
    if ((code != 0 ? code : line_code(dots, line + 1)) == kStop) {
      return true;
    }
  }
  return false;
}

void LaserSide::read_sound(std::int32_t sector, std::span<std::uint8_t, kRawSectorBytes> out) const {
  constexpr std::int64_t kSampleBytes = 4;
  std::ranges::fill(out, std::uint8_t{0});
  // A picture has 1471.47 samples.
  const std::int64_t before = std::int64_t{lead_in_} * 147'147 / 100;
  const std::int64_t at = (std::int64_t{sector} * kSamples + before) * kSampleBytes;
  if (sound_ && at >= 0) {
    static_cast<void>(sound_->read(static_cast<std::uint64_t>(at), out));
  }
}

// ---- the image ----
bool LaserDisc::is_image(std::span<const std::uint8_t> head) {
  constexpr std::size_t kLooked = 4096;
  const std::string_view text(reinterpret_cast<const char*>(head.data()), std::min(head.size(), kLooked));
  return text.starts_with("PK\3\4") &&
         (text.find("AnalogAudio.") != std::string_view::npos || text.find("AnalogVideo.") != std::string_view::npos ||
          text.find("MediaInfo.json") != std::string_view::npos);
}

LaserDisc::LaserDisc(const DiscFile::Ptr& file) {
  const Archive archive(file);
  const nlohmann::json info = nlohmann::json::parse(text_of(*archive.open("MediaInfo.json", true)), nullptr, false);
  if (!info.is_object() || !info.contains("media") || !info["media"].is_array()) {
    throw std::runtime_error("The LaserDisc's image doesn't say what is in it.");
  }
  const auto text = [](const nlohmann::json& node, const char* key) {
    const auto found = node.find(key);
    return found != node.end() && found->is_string() ? found->get<std::string>() : std::string{};
  };
  const auto count = [](const nlohmann::json& node, const char* key) {
    constexpr std::int64_t kMost = 1'000'000;
    const auto found = node.find(key);
    return found != node.end() && found->is_number_integer()
               ? static_cast<int>(std::clamp<std::int64_t>(found->get<std::int64_t>(), 0, kMost))
               : 0;
  };
  system_ = text(info, "system");
  for (const nlohmann::json& medium : info["media"]) {
    if (!medium.is_object() || text(medium, "type") != "LD" || !medium.contains("streams")) {
      continue;
    }
    LaserSide side;
    side.name_ = text(medium, "name");
    side.number_ = std::max(count(medium, "sideNo"), 1);
    side.order_ = count(medium, "sequenceNo");
    side.constant_linear_ = text(medium, "format").ends_with("CLV");
    for (const nlohmann::json& stream : medium["streams"]) {
      const std::string type = text(stream, "type");
      const std::string name = text(stream, "file");
      if (type == "Redbook") {
        const std::string folder = folder_of(name);
        side.sectors_ = CdImage::from_cue_streams(text_of(*archive.open(name, true)), [&](std::string_view part) {
          const std::string whole = folder + std::string(part);
          return archive.has(whole) ? archive.open(whole, true) : nullptr;
        });
        side.has_digital_ = true;
      } else if (type == "RawAudio") {
        side.sound_ = archive.open(name, true);
      } else if (type == "RawVideo") {
        side.take_picture(archive.open(name, false));
        side.lead_in_ = count(stream, "framesInLeadInRegion");
        side.frames_ = count(stream, "framesInActiveRegion");
      }
    }
    if (!side.picture_) {
      throw std::runtime_error("The LaserDisc's image has a side without a picture.");
    }
    if (!side.has_digital_) {
      constexpr std::int32_t kShortest = 1;
      const std::int32_t length = std::max(LaserSide::sector_of(side.frames_) - kLeadInFrames, kShortest);
      side.sectors_ = CdImage::from_cue_streams(
          "FILE \"silence\" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n",
          [length](std::string_view) { return DiscFile::zeros(static_cast<std::uint64_t>(length) * kRawSectorBytes); });
    }
    sides_.push_back(std::move(side));
  }
  if (sides_.empty()) {
    throw std::runtime_error("There is no LaserDisc in this image.");
  }
  std::ranges::stable_sort(sides_, {}, &LaserSide::order_);
}

} // namespace vitrine::devices::optical
