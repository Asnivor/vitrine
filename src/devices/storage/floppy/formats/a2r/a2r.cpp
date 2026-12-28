// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/a2r/a2r.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::array<std::uint8_t, 4> kAfterVersion = {0xff, 0x0a, 0x0d, 0x0a};
constexpr std::size_t kFirstChunk = 8;
constexpr std::size_t kChunkHeader = 8;
constexpr std::uint32_t kOldTick = 125000; // version 2's, in picoseconds
constexpr std::size_t kCapturesStart = 16; // in version 3's chunks, after their own headers

// Reads little-endian fields one after another.
class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> data) : data_(data) {}

  [[nodiscard]] bool done() const { return data_.empty(); }
  std::span<const std::uint8_t> bytes(std::size_t count) {
    if (count > data_.size()) {
      throw A2rError("The A2R image is cut short");
    }
    const auto result = data_.first(count);
    data_ = data_.subspan(count);
    return result;
  }
  std::uint32_t number(std::size_t count) {
    std::uint32_t value = 0;
    int shift = 0;
    for (const std::uint8_t byte : bytes(count)) {
      value |= static_cast<std::uint32_t>(byte) << shift;
      shift += 8;
    }
    return value;
  }

private:
  std::span<const std::uint8_t> data_;
};

A2rCapture::Kind capture_kind(std::uint32_t number) {
  if (number < 1 || number > 3) {
    throw A2rError("The A2R image has a capture of an unknown kind");
  }
  return static_cast<A2rCapture::Kind>(number);
}

// Version 2: captures to a byte of FF.
void read_stream(A2rImage& image, Reader reader) {
  constexpr std::uint32_t kEnd = 0xff;
  while (!reader.done()) {
    A2rCapture capture;
    const std::uint32_t location = reader.number(1);
    if (location == kEnd) {
      return;
    }
    capture.location = static_cast<int>(location);
    capture.kind = capture_kind(reader.number(1));
    capture.tick_picoseconds = kOldTick;
    const std::uint32_t size = reader.number(4);
    capture.loop_ticks = reader.number(4);
    capture.flux = reader.bytes(size);
    image.captures.push_back(capture);
  }
}

// Version 3: raw captures ("C") or solved tracks ("T") to an "X".
void read_entries(A2rImage& image, Reader reader, bool solved) {
  const char mark = solved ? 'T' : 'C';
  reader.number(1); // the chunk's own version
  const std::uint32_t tick = reader.number(4);
  if (tick == 0) {
    throw A2rError("The A2R image gives its flux no time");
  }
  reader.bytes(kCapturesStart - 5);
  while (!reader.done()) {
    if (reader.number(1) != static_cast<std::uint8_t>(mark)) {
      return;
    }
    A2rCapture capture;
    capture.tick_picoseconds = tick;
    capture.kind = solved ? A2rCapture::Kind::kSolved : capture_kind(reader.number(1));
    capture.location = static_cast<int>(reader.number(2));
    if (solved) {
      reader.bytes(8); // how far a fat track reaches, and room for more
    }
    const std::uint32_t signals = reader.number(1);
    for (std::uint32_t i = 0; i < signals; ++i) {
      const std::uint32_t time = reader.number(4);
      capture.loop_ticks = i == 0 && !solved ? time : capture.loop_ticks;
    }
    capture.flux = reader.bytes(reader.number(4));
    image.captures.push_back(capture);
  }
}

} // namespace

bool is_a2r(std::span<const std::uint8_t> image) {
  constexpr std::string_view kName = "A2R";
  return image.size() > kFirstChunk && std::equal(kName.begin(), kName.end(), image.begin()) &&
         (image[3] == '2' || image[3] == '3') && std::ranges::equal(image.subspan(4, 4), kAfterVersion);
}

A2rImage parse_a2r(std::span<const std::uint8_t> image) {
  if (!is_a2r(image)) {
    throw A2rError("Not an A2R image");
  }
  constexpr std::size_t kCreatorBytes = 32;
  A2rImage result;
  std::span<const std::uint8_t> rest = image.subspan(kFirstChunk);
  while (rest.size() >= kChunkHeader) {
    Reader header(rest.subspan(4));
    const std::string_view tag(reinterpret_cast<const char*>(rest.data()), 4);
    const std::uint32_t size = header.number(4);
    Reader chunk(header.bytes(size));
    if (tag == "INFO") {
      chunk.bytes(1 + kCreatorBytes);
      result.drive = static_cast<int>(chunk.number(1));
      result.write_protected = chunk.number(1) != 0;
    } else if (tag == "STRM") {
      read_stream(result, chunk);
    } else if (tag == "RWCP" || tag == "SLVD") {
      read_entries(result, chunk, tag == "SLVD");
    }
    if (size > rest.size() - kChunkHeader) {
      throw A2rError("The A2R chunk lies about its size");
    }
    rest = rest.subspan(kChunkHeader + size);
  }
  return result;
}

} // namespace vitrine::devices
