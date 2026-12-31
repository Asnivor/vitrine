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

// Where a capture of more than a revolution comes round to its start: near where the sync signal says, the place whose
// cells are most like the first ones.
std::uint32_t revolution_cells(const FluxCells& cells, std::uint32_t near) {
  constexpr std::uint32_t kReach = 800;
  constexpr std::uint32_t kFrom = 64;      // the signal's first cells may be spoiled
  constexpr std::uint32_t kCompared = 3000; // longer than any gap, which looks like itself a few cells on
  if (near <= kReach || near + kReach + kFrom + kCompared > cells.count) {
    return std::min(near, cells.count);
  }
  std::uint32_t best = near;
  std::uint32_t fewest = kCompared;
  for (std::uint32_t length = near - kReach; length < near + kReach; ++length) {
    std::uint32_t differences = 0;
    for (std::uint32_t i = kFrom; i < kFrom + kCompared && differences < fewest; ++i) {
      differences += cells.cell(i) != cells.cell(i + length) ? 1 : 0;
    }
    if (differences < fewest) {
      fewest = differences;
      best = length;
    }
  }
  return best;
}

// The flux up to a time, in ticks.
std::span<const std::uint8_t> flux_until(std::span<const std::uint8_t> flux, std::uint32_t ticks) {
  std::uint64_t time = 0;
  for (std::size_t i = 0; i < flux.size(); ++i) {
    time += flux[i];
    if (time > ticks) {
      return flux.first(i);
    }
  }
  return flux;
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

FluxCells cells_from_flux(std::span<const std::uint8_t> flux, int ticks_per_cell) {
  FluxCells out;
  out.bits.reserve(flux.size() / 4);
  const auto write = [&](bool on) {
    if ((out.count & 7) == 0) {
      out.bits.push_back(0);
    }
    out.bits.back() |= static_cast<std::uint8_t>(on ? 0x80 >> (out.count & 7) : 0);
    ++out.count;
  };
  int time = 0;
  for (const std::uint8_t ticks : flux) {
    time += ticks;
    if (ticks == 0xff) {
      continue;
    }
    const int cells = std::max(1, (time + ticks_per_cell / 2) / ticks_per_cell);
    for (int i = 1; i < cells; ++i) {
      write(false);
    }
    write(true);
    time = (time - cells * ticks_per_cell) / 2;
  }
  return out;
}

FluxCells a2r_revolution(const A2rCapture& capture, std::uint32_t cell_picoseconds) {
  constexpr int kFewestTicks = 4;
  const auto ticks = capture.tick_picoseconds == 0 ? 0 : static_cast<int>(cell_picoseconds / capture.tick_picoseconds);
  if (ticks < kFewestTicks) {
    throw A2rError("The A2R image's ticks are too long to tell a cell");
  }
  FluxCells track = cells_from_flux(capture.flux, ticks);
  if (capture.kind != A2rCapture::Kind::kSolved && capture.loop_ticks != 0) {
    const auto once = cells_from_flux(flux_until(capture.flux, capture.loop_ticks), ticks);
    track.count = revolution_cells(track, once.count);
    track.bits.resize((track.count + 7) / 8);
  }
  return track;
}

} // namespace vitrine::devices
