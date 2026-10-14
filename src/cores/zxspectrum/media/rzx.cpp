// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/media/rzx.h"

#include <miniz.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kCreator = 0x10;
constexpr std::uint8_t kSnapshot = 0x30;
constexpr std::uint8_t kInput = 0x80;
constexpr std::uint16_t kRepeat = 0xFFFF;  // a frame's IN count: the last frame's values again

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at] | (d[at + 1] << 8) | (d[at + 2] << 16)) |
         (static_cast<std::uint32_t>(d[at + 3]) << 24);
}

void put16(std::vector<std::uint8_t>& out, std::uint32_t v) {
  out.push_back(static_cast<std::uint8_t>(v));
  out.push_back(static_cast<std::uint8_t>(v >> 8));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  put16(out, v & 0xFFFF);
  put16(out, v >> 16);
}

std::vector<std::uint8_t> inflate(std::span<const std::uint8_t> src) {
  std::size_t size = 0;
  void* p = tinfl_decompress_mem_to_heap(src.data(), src.size(), &size, TINFL_FLAG_PARSE_ZLIB_HEADER);
  if (p == nullptr) {
    throw RzxError("the RZX file's compressed data is damaged");
  }
  const auto* b = static_cast<const std::uint8_t*>(p);
  std::vector<std::uint8_t> out(b, b + size);
  mz_free(p);
  return out;
}

std::vector<std::uint8_t> deflate(std::span<const std::uint8_t> src) {
  mz_ulong size = mz_compressBound(static_cast<mz_ulong>(src.size()));
  std::vector<std::uint8_t> out(size);
  if (mz_compress2(out.data(), &size, src.data(), static_cast<mz_ulong>(src.size()), MZ_BEST_COMPRESSION) != MZ_OK) {
    throw RzxError("could not compress the recording");
  }
  out.resize(size);
  return out;
}

void block(std::vector<std::uint8_t>& out, std::uint8_t id, const std::vector<std::uint8_t>& body) {
  out.push_back(id);
  put32(out, static_cast<std::uint32_t>(body.size() + 5));
  out.insert(out.end(), body.begin(), body.end());
}

} // namespace

std::size_t Rzx::frame_count() const {
  std::size_t n = 0;
  for (const auto& s : segments) {
    n += s.frames.size();
  }
  return n;
}

bool is_rzx(std::span<const std::uint8_t> data) {
  return data.size() >= 10 && std::memcmp(data.data(), "RZX!", 4) == 0;
}

Rzx read_rzx(std::span<const std::uint8_t> data) {
  if (!is_rzx(data)) {
    throw RzxError("not an RZX file");
  }
  if (data[4] != 0) {
    throw RzxError("RZX version " + std::to_string(data[4]) + "." + std::to_string(data[5]) + " is not supported");
  }
  Rzx rzx;
  std::size_t p = 10;
  RzxSegment pending;  // a snapshot waits for its input block
  bool have_pending = false;
  std::uint32_t last_offset = 0;
  std::uint16_t last_count = 0;
  while (p + 5 <= data.size()) {
    const std::uint8_t id = data[p];
    const std::uint32_t length = le32(data, p + 1);
    if (length < 5 || p + length > data.size()) {
      throw RzxError("the RZX file is truncated");
    }
    const auto body = data.subspan(p + 5, length - 5);
    switch (id) {
    case kCreator:
      if (body.size() >= 24) {
        const auto* name = reinterpret_cast<const char*>(body.data());
        rzx.creator.assign(name, strnlen(name, 20));
        while (!rzx.creator.empty() && rzx.creator.back() == ' ') {
          rzx.creator.pop_back();
        }
        rzx.creator_major = le16(body, 20);
        rzx.creator_minor = le16(body, 22);
      }
      break;
    case kSnapshot: {
      if (body.size() < 12) {
        throw RzxError("the RZX file's snapshot block is truncated");
      }
      const std::uint32_t flags = le32(body, 0);
      if ((flags & 1) != 0) {
        throw RzxError("the RZX file's snapshot is kept in another file");
      }
      const auto* ext = reinterpret_cast<const char*>(body.data() + 4);
      pending = {};
      pending.snapshot_ext.assign(ext, strnlen(ext, 4));
      std::transform(pending.snapshot_ext.begin(), pending.snapshot_ext.end(), pending.snapshot_ext.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      const auto payload = body.subspan(12);
      pending.snapshot = (flags & 2) != 0 ? inflate(payload) : std::vector<std::uint8_t>(payload.begin(), payload.end());
      have_pending = true;
      break;
    }
    case kInput: {
      if (body.size() < 13) {
        throw RzxError("the RZX file's input block is truncated");
      }
      const std::uint32_t count = le32(body, 0);
      const std::uint32_t flags = le32(body, 9);
      if ((flags & 1) != 0) {
        throw RzxError("the RZX file's input is protected (encrypted)");
      }
      RzxSegment segment = have_pending ? std::move(pending) : RzxSegment{};
      have_pending = false;
      segment.tstates = le32(body, 5);
      const auto payload = body.subspan(13);
      std::vector<std::uint8_t> inflated;
      std::span<const std::uint8_t> frames = payload;
      if ((flags & 2) != 0) {
        inflated = inflate(payload);
        frames = inflated;
      }
      segment.frames.reserve(count);
      std::size_t q = 0;
      for (std::uint32_t f = 0; f < count; ++f) {
        if (q + 4 > frames.size()) {
          throw RzxError("the RZX file's input block is truncated");
        }
        RzxFrame frame;
        frame.fetches = le16(frames, q);
        const std::uint16_t ins = le16(frames, q + 2);
        q += 4;
        if (ins == kRepeat) {
          frame.in_offset = last_offset;
          frame.in_count = last_count;
        } else {
          if (q + ins > frames.size()) {
            throw RzxError("the RZX file's input block is truncated");
          }
          frame.in_offset = static_cast<std::uint32_t>(rzx.inputs.size());
          frame.in_count = ins;
          rzx.inputs.insert(rzx.inputs.end(), frames.begin() + static_cast<std::ptrdiff_t>(q),
                            frames.begin() + static_cast<std::ptrdiff_t>(q + ins));
          q += ins;
          last_offset = frame.in_offset;
          last_count = frame.in_count;
        }
        segment.frames.push_back(frame);
      }
      rzx.segments.push_back(std::move(segment));
      break;
    }
    default:
      break;  // security blocks and anything newer
    }
    p += length;
  }
  if (rzx.segments.empty() || rzx.segments.front().snapshot.empty()) {
    throw RzxError("the RZX file has no snapshot to start from");
  }
  return rzx;
}

Snapshot read_rzx_snapshot(const RzxSegment& segment) {
  if (segment.snapshot_ext == "szx" || is_szx(segment.snapshot)) {
    return read_szx(segment.snapshot);
  }
  if (segment.snapshot_ext == "sna") {
    return read_sna(segment.snapshot);
  }
  if (segment.snapshot_ext == "z80") {
    return read_z80(segment.snapshot);
  }
  throw SnapshotError("the RZX file's snapshot is a ." + segment.snapshot_ext + ", which can't be read");
}

std::vector<std::uint8_t> write_rzx(const Rzx& rzx) {
  std::vector<std::uint8_t> out{'R', 'Z', 'X', '!', 0, 13};
  put32(out, 0);
  std::vector<std::uint8_t> creator(20, 0);
  std::copy_n(rzx.creator.begin(), std::min<std::size_t>(rzx.creator.size(), 19), creator.begin());
  put16(creator, rzx.creator_major);
  put16(creator, rzx.creator_minor);
  block(out, kCreator, creator);
  for (const auto& segment : rzx.segments) {
    if (!segment.snapshot.empty()) {
      std::vector<std::uint8_t> body;
      put32(body, 2);  // compressed
      for (std::size_t i = 0; i < 4; ++i) {
        body.push_back(i < segment.snapshot_ext.size() ? static_cast<std::uint8_t>(segment.snapshot_ext[i]) : 0);
      }
      put32(body, static_cast<std::uint32_t>(segment.snapshot.size()));
      const auto packed = deflate(segment.snapshot);
      body.insert(body.end(), packed.begin(), packed.end());
      block(out, kSnapshot, body);
    }
    std::vector<std::uint8_t> frames;
    const RzxFrame* last = nullptr;
    for (const auto& frame : segment.frames) {
      put16(frames, frame.fetches);
      const auto values = std::span(rzx.inputs).subspan(frame.in_offset, frame.in_count);
      if (last != nullptr && frame.in_count > 0 && frame.in_count == last->in_count &&
          std::ranges::equal(values, std::span(rzx.inputs).subspan(last->in_offset, last->in_count))) {
        put16(frames, kRepeat);
      } else {
        put16(frames, frame.in_count);
        frames.insert(frames.end(), values.begin(), values.end());
      }
      last = &frame;
    }
    std::vector<std::uint8_t> body;
    put32(body, static_cast<std::uint32_t>(segment.frames.size()));
    body.push_back(0);
    put32(body, segment.tstates);
    put32(body, 2);  // compressed
    const auto packed = deflate(frames);
    body.insert(body.end(), packed.begin(), packed.end());
    block(out, kInput, body);
  }
  return out;
}

} // namespace vitrine::cores::zx
