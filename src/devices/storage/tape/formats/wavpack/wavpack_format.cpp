// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/wavpack/wavpack_format.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <wavpack/wavpack.h>

namespace vitrine::devices {

namespace {

// libwavpack reads through callbacks: these read from memory.
struct Source {
  std::span<const std::uint8_t> data;
  std::int64_t pos = 0;
  int pushed = -1; // a byte put back (push_back_byte)
};

int32_t read_bytes(void* id, void* out, int32_t n) {
  auto& s = *static_cast<Source*>(id);
  auto* dst = static_cast<std::uint8_t*>(out);
  int32_t done = 0;
  if (s.pushed >= 0 && n > 0) {
    dst[done++] = static_cast<std::uint8_t>(s.pushed);
    s.pushed = -1;
  }
  const auto left = static_cast<std::int64_t>(s.data.size()) - s.pos;
  const auto take = static_cast<int32_t>(std::min<std::int64_t>(n - done, std::max<std::int64_t>(left, 0)));
  if (take > 0) {
    std::memcpy(dst + done, s.data.data() + s.pos, static_cast<std::size_t>(take));
    s.pos += take;
    done += take;
  }
  return done;
}
int32_t write_bytes(void*, void*, int32_t) { return 0; }
int64_t get_pos(void* id) {
  const auto& s = *static_cast<Source*>(id);
  return s.pos - (s.pushed >= 0 ? 1 : 0);
}
int set_pos_abs(void* id, int64_t pos) {
  auto& s = *static_cast<Source*>(id);
  if (pos < 0 || pos > static_cast<int64_t>(s.data.size())) {
    return -1;
  }
  s.pos = pos;
  s.pushed = -1;
  return 0;
}
int set_pos_rel(void* id, int64_t delta, int mode) {
  auto& s = *static_cast<Source*>(id);
  const int64_t base = mode == SEEK_SET ? 0 : mode == SEEK_CUR ? get_pos(id) : static_cast<int64_t>(s.data.size());
  return set_pos_abs(id, base + delta);
}
int push_back_byte(void* id, int c) {
  auto& s = *static_cast<Source*>(id);
  s.pushed = c;
  return c;
}
int64_t get_length(void* id) { return static_cast<int64_t>(static_cast<Source*>(id)->data.size()); }
int can_seek(void*) { return 1; }
int truncate_here(void*) { return 0; }
int close_stream(void*) { return 0; }

void put16(std::vector<std::uint8_t>& out, std::uint32_t v) {
  out.push_back(static_cast<std::uint8_t>(v));
  out.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  put16(out, v & 0xFFFF);
  put16(out, v >> 16);
}

} // namespace

bool is_wavpack(std::span<const std::uint8_t> data) {
  return data.size() >= 32 && std::memcmp(data.data(), "wvpk", 4) == 0;
}

std::vector<std::uint8_t> wavpack_to_wav(std::span<const std::uint8_t> data) {
  WavpackStreamReader64 reader{read_bytes,     write_bytes, get_pos,  set_pos_abs,   set_pos_rel,
                               push_back_byte, get_length,  can_seek, truncate_here, close_stream};
  Source source{data};
  char error[80] = {};
  WavpackContext* wpc = WavpackOpenFileInputEx64(&reader, &source, nullptr, error, OPEN_NORMALIZE, 0);
  if (wpc == nullptr) {
    throw TapeFormatError(std::string("not a WavPack recording this can read: ") + error);
  }
  const int channels = WavpackGetNumChannels(wpc);
  const int bits = WavpackGetBitsPerSample(wpc);
  const auto rate = WavpackGetSampleRate(wpc);
  const bool floats = (WavpackGetMode(wpc) & MODE_FLOAT) != 0;
  // every channel's samples, as 16-bit PCM (the WAV reader needs no more for a tape's edges)
  std::vector<std::int16_t> pcm;
  std::vector<int32_t> block(static_cast<std::size_t>(4096 * channels));
  for (;;) {
    const auto got = WavpackUnpackSamples(wpc, block.data(), 4096);
    if (got == 0) {
      break;
    }
    for (std::uint32_t i = 0; i < got * static_cast<std::uint32_t>(channels); ++i) {
      std::int32_t v = block[i];
      if (floats) {
        float f = 0;
        std::memcpy(&f, &v, sizeof f);
        v = static_cast<std::int32_t>(std::clamp(f, -1.0f, 1.0f) * 32767.0f);
      } else if (bits > 16) {
        v >>= bits - 16;
      } else if (bits < 16) {
        v <<= 16 - bits;
      }
      pcm.push_back(static_cast<std::int16_t>(std::clamp(v, -32768, 32767)));
    }
  }
  WavpackCloseFile(wpc);
  if (pcm.empty()) {
    throw TapeFormatError("the WavPack recording holds no samples");
  }
  // a canonical 16-bit PCM WAV
  std::vector<std::uint8_t> wav;
  const auto bytes = static_cast<std::uint32_t>(pcm.size() * 2);
  wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
  put32(wav, 36 + bytes);
  wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  put32(wav, 16);
  put16(wav, 1);
  put16(wav, static_cast<std::uint32_t>(channels));
  put32(wav, rate);
  put32(wav, rate * static_cast<std::uint32_t>(channels) * 2);
  put16(wav, static_cast<std::uint32_t>(channels) * 2);
  put16(wav, 16);
  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  put32(wav, bytes);
  for (const auto s : pcm) {
    put16(wav, static_cast<std::uint16_t>(s));
  }
  return wav;
}

} // namespace vitrine::devices
