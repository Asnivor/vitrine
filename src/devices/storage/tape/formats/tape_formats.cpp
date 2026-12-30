// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/MediaConverter.cs,
//               Media/Tape/CSW/CswConverter.cs (ProcessCSWV2), Media/Tape/TAP/TapConverter.cs (descriptions)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/tape/formats/tape_formats.h"

#include "common/compress.h"
#include "devices/storage/tape/formats/ep128_tape/ep128_tape.h"
#include "devices/storage/tape/formats/wavpack/wavpack_format.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>

namespace vitrine::devices {

namespace tape_detail {

namespace {

void need(std::span<const std::uint8_t> d, std::size_t at, std::size_t n) {
  if (at > d.size() || n > d.size() - at) {
    throw TapeFormatError("the tape image is truncated or damaged");
  }
}

} // namespace

std::uint8_t byte(std::span<const std::uint8_t> d, std::size_t at) {
  need(d, at, 1);
  return d[at];
}

std::uint16_t word(std::span<const std::uint8_t> d, std::size_t at) {
  need(d, at, 2);
  return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}

std::int32_t int32(std::span<const std::uint8_t> d, std::size_t at) {
  need(d, at, 4);
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(d[at]) | (static_cast<std::uint32_t>(d[at + 1]) << 8) |
                                   (static_cast<std::uint32_t>(d[at + 2]) << 16) |
                                   (static_cast<std::uint32_t>(d[at + 3]) << 24));
}

std::string ascii(std::span<const std::uint8_t> d, std::size_t at, std::size_t length) {
  need(d, at, length);
  return std::string(reinterpret_cast<const char*>(d.data() + at), length);
}

std::vector<std::uint8_t> bytes(std::span<const std::uint8_t> d, std::size_t at, std::size_t length) {
  // As BizHawk's Skip/Take: a block that claims more than the file holds gets what there is.
  if (at >= d.size()) {
    return {};
  }
  length = std::min(length, d.size() - at);
  return {d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + length)};
}

void describe_tap_block(TapeBlock& block, std::span<const std::uint8_t> payload) {
  if (payload.empty()) {
    return;
  }
  const auto size = payload.size();
  if (payload[0] == 0x00 && size == 19) {
    // A ROM header: BizHawk builds a description here and then never stores it, so nor do we.
  } else if (payload[0] == 0xFF) {
    block.add_info(TapeInfo::DataBytes, std::to_string(static_cast<int>(size) - 2) + " Bytes");
  } else {
    block.add_info(TapeInfo::Undefined, std::format("#{:02X} block, {} bytes", payload[0], size));
  }
}

// The whole RLE stream, not `pulses` bytes of it: a pulse longer than 255 samples takes five bytes (a zero, then
// its length), so a recording with long pulses (silences, slow tapes) has more bytes than pulses. BizHawk's
// converter sized the buffer by the pulse count, which cut such a recording short and failed to inflate a Z-RLE one
// (TOSEC's Acorn Atom CSWs).
void csw_v2_pulses(std::span<const std::uint8_t> src, std::vector<std::uint8_t>& out, int compression, int pulses) {
  (void)pulses;
  if (compression == 1) {
    out.assign(src.begin(), src.end());
  } else if (compression == 2) {
    // Z-RLE: a zlib stream.
    auto inflated = zlib_inflate(src);
    if (!inflated) {
      throw TapeFormatError("the CSW data could not be decompressed");
    }
    out = std::move(*inflated);
  } else {
    throw TapeFormatError("unknown CSW compression type");
  }
}

} // namespace tape_detail

std::vector<TapeBlock> read_tape(std::span<const std::uint8_t> data) {
  if (is_tzx(data)) {
    return read_tzx(data);
  }
  if (is_pzx(data)) {
    return read_pzx(data);
  }
  if (is_csw(data)) {
    return read_csw(data);
  }
  if (is_wav(data)) {
    return read_wav(data);
  }
  if (is_wavpack(data)) {
    const auto wav = wavpack_to_wav(data);
    return read_wav(wav);
  }
  if (is_uef(data)) {
    return read_uef(data);
  }
  if (is_ep128_tape(data)) {
    return read_ep128_tape(data);
  }
  return read_tap(data);
}

std::vector<SignalRun> tape_signal(const std::vector<TapeBlock>& blocks) {
  std::vector<SignalRun> runs;
  bool level = false;
  bool first = true;
  for (const auto& block : blocks) {
    for (std::size_t p = 0; p < block.periods.size(); ++p) {
      // the edge into each period (a block's first too) gives it its level, or toggles; the tape's first
      // period has its block's own
      if (first) {
        level = p < block.levels.size() ? block.levels[p] != 0 : block.initial_level;
        first = false;
      } else {
        level = p < block.levels.size() ? block.levels[p] != 0 : !level;
      }
      const std::int64_t t = block.periods[p];
      if (t <= 0) {
        continue;
      }
      if (!runs.empty() && runs.back().level == level) {
        runs.back().tstates += t;
      } else {
        runs.push_back({t, level});
      }
    }
  }
  return runs;
}

// CSW version 2 at 352,800 Hz (eight times CD audio, 2.8 us a sample): the edges a machine wrote, to within a few
// microseconds (at 44,100 Hz a sample is 22.7 us). read_csw reads it back exactly.
std::vector<std::uint8_t> write_csw(const std::vector<TapeBlock>& blocks) {
  constexpr std::int64_t kRate = 352'800;
  constexpr std::int64_t kTstatesPerSecond = 3'500'000; // tape T-states (read_csw's unit)
  const auto runs = tape_signal(blocks);
  std::vector<std::uint8_t> out(0x34, 0);
  const std::string_view sig = "Compressed Square Wave";
  std::copy(sig.begin(), sig.end(), out.begin());
  out[0x16] = 0x1A;
  out[0x17] = 2; // version 2.00
  out[0x18] = 0;
  const auto put32 = [&](std::size_t at, std::uint32_t v) {
    for (int k = 0; k < 4; ++k) {
      out[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v >> (8 * k));
    }
  };
  put32(0x19, static_cast<std::uint32_t>(kRate));
  put32(0x1D, static_cast<std::uint32_t>(runs.size()));
  out[0x21] = 1;                                           // RLE
  out[0x22] = !runs.empty() && runs.front().level ? 1 : 0; // the first pulse's polarity
  out[0x23] = 0;                                           // no header extension
  const std::string_view app = "Vitrine";
  std::copy(app.begin(), app.end(), out.begin() + 0x24);
  // samples from the running total, so rounding never drifts
  std::int64_t tstates_total = 0;
  std::int64_t samples_emitted = 0;
  for (const auto& r : runs) {
    tstates_total += r.tstates;
    const std::int64_t samples_total = (tstates_total * kRate + kTstatesPerSecond / 2) / kTstatesPerSecond;
    const auto samples = static_cast<std::uint32_t>(std::max<std::int64_t>(1, samples_total - samples_emitted));
    samples_emitted += samples;
    if (samples <= 255) {
      out.push_back(static_cast<std::uint8_t>(samples));
    } else {
      out.push_back(0);
      for (int k = 0; k < 4; ++k) {
        out.push_back(static_cast<std::uint8_t>(samples >> (8 * k)));
      }
    }
  }
  return out;
}

std::vector<std::uint8_t> write_c64_tap(const std::vector<TapeBlock>& blocks, std::uint32_t cpu_hz) {
  const auto runs = tape_signal(blocks);
  std::vector<std::uint8_t> out(20, 0);
  const std::string_view sig = "C64-TAPE-RAW";
  std::copy(sig.begin(), sig.end(), out.begin());
  out[12] = 1;  // version 1
  out[13] = 0;  // C64
  out[14] = cpu_hz < 1'000'000 ? 0 : 1;  // PAL or NTSC
  const double factor = static_cast<double>(cpu_hz) / 3'500'000.0;
  // pulses from falling edge to falling edge: a low run and the high run after it
  std::size_t i = 0;
  while (i < runs.size() && runs[i].level) {
    ++i;  // (to the first low)
  }
  for (; i < runs.size(); i += 2) {
    std::int64_t t = runs[i].tstates + (i + 1 < runs.size() ? runs[i + 1].tstates : 0);
    const auto cycles = static_cast<std::uint32_t>(std::llround(static_cast<double>(t) * factor));
    if (cycles / 8 >= 1 && cycles / 8 <= 255) {
      out.push_back(static_cast<std::uint8_t>(cycles / 8));
    } else {
      out.push_back(0);
      out.push_back(static_cast<std::uint8_t>(cycles & 0xFF));
      out.push_back(static_cast<std::uint8_t>(cycles >> 8));
      out.push_back(static_cast<std::uint8_t>(cycles >> 16));
    }
  }
  const auto length = static_cast<std::uint32_t>(out.size() - 20);
  for (int k = 0; k < 4; ++k) {
    out[16 + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(length >> (8 * k));
  }
  return out;
}

} // namespace vitrine::devices
