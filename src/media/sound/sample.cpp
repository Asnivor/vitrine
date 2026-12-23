// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/sound/sample.h"

#include "media/volume/source.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <string_view>

namespace vitrine::media {
namespace {

using Data = std::span<const std::uint8_t>;

bool starts(Data d, std::string_view text, std::size_t at = 0) {
  return d.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; });
}
bool possible(std::uint32_t rate) { return rate >= 1000 && rate <= 400'000; }
std::int16_t from_8(int value) { return static_cast<std::int16_t>(value * 256); } // -128 to 127

double wav_sample(Data d, std::size_t i, int bits, bool real) {
  if (real) {
    const float value = std::bit_cast<float>(le32(d, i));
    return std::isfinite(value) ? std::clamp<double>(value, -1, 1) : 0;
  }
  switch (bits) {
  case 8:
    return (d[i] - 128) / 128.0;
  case 16:
    return static_cast<std::int16_t>(le16(d, i)) / 32768.0;
  case 24:
    return static_cast<std::int32_t>(le16(d, i) << 8 | std::uint32_t{d[i + 2]} << 24) / 2147483648.0;
  default:
    return static_cast<std::int32_t>(le32(d, i)) / 2147483648.0;
  }
}

std::optional<Sample> wav(Data d) {
  std::size_t data = 0, size = 0;
  std::uint32_t kind = 0, channels = 0, rate = 0, bits = 0;
  for (std::size_t at = 12; at + 8 <= d.size() && data == 0;) {
    const std::size_t length = le32(d, at + 4), body = at + 8;
    if (starts(d, "fmt ", at) && length >= 16) {
      kind = le16(d, body);
      channels = le16(d, body + 2);
      rate = le32(d, body + 4);
      bits = le16(d, body + 14);
      if (kind == 0xFFFE && length >= 26) {
        kind = le16(d, body + 24);
      }
    } else if (starts(d, "data", at)) {
      data = body;
      size = std::min(length, d.size() - body);
    }
    at = body + length + length % 2;
  }
  const bool real = kind == 3;
  const bool known = real ? bits == 32 : kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
  if (data == 0 || !known || channels == 0 || !possible(rate)) {
    return std::nullopt;
  }
  Sample out{"WAV sound", {}, static_cast<int>(rate)};
  const std::size_t each = bits / 8, frame = each * channels, frames = size / frame;
  out.samples.reserve(frames);
  for (std::size_t f = 0; f < frames; ++f) {
    double sum = 0;
    for (std::size_t c = 0; c < channels; ++c) {
      sum += wav_sample(d, data + f * frame + c * each, static_cast<int>(bits), real);
    }
    out.samples.push_back(static_cast<std::int16_t>(std::lround(std::clamp(sum / channels, -1.0, 1.0) * 32767)));
  }
  return out;
}

std::optional<Sample> amiga(Data d) {
  std::size_t header = 0;
  for (std::size_t at = 12; at + 8 <= d.size();) {
    const std::size_t size = be32(d, at + 4), body = at + 8;
    if (starts(d, "VHDR", at) && body + 20 <= d.size()) {
      header = body;
    } else if (starts(d, "BODY", at) && header != 0) {
      const std::uint32_t rate = be32(d, header + 12) >> 16;
      const int packing = d[header + 15];
      if (!possible(rate) || packing > 1) {
        return std::nullopt;
      }
      Sample out{"8SVX sound", {}, static_cast<int>(rate)};
      const auto data = d.subspan(body, std::min(size, d.size() - body));
      if (packing == 0) {
        for (const auto b : data) {
          out.samples.push_back(from_8(static_cast<std::int8_t>(b)));
        }
      } else if (data.size() > 2) { // each half byte is a step
        static constexpr std::array<int, 16> kSteps = {-34, -21, -13, -8, -5, -3, -2, -1, 0, 1, 2, 3, 5, 8, 13, 21};
        int value = static_cast<std::int8_t>(data[1]);
        for (const auto b : data.subspan(2)) {
          for (const int step : {b >> 4, b & 15}) {
            value = static_cast<std::int8_t>(value + kSteps[static_cast<std::size_t>(step)]);
            out.samples.push_back(from_8(value));
          }
        }
      }
      return out;
    }
    at = body + size + size % 2;
  }
  return std::nullopt;
}

std::optional<Sample> sun(Data d) {
  const std::size_t start = be32(d, 4);
  const auto kind = be32(d, 12), rate = be32(d, 16), channels = be32(d, 20);
  if (start < 24 || start > d.size() || kind < 1 || kind > 3 || !possible(rate) || channels < 1 || channels > 8) {
    return std::nullopt;
  }
  Sample out{"AU sound", {}, static_cast<int>(rate)};
  const std::size_t each = kind == 3 ? 2 : 1, frame = each * channels;
  for (std::size_t at = start; at + frame <= d.size(); at += frame) {
    int sum = 0;
    for (std::size_t c = 0; c < channels; ++c) {
      const auto i = at + c * each;
      if (kind == 1) { // mu-law
        const int b = ~d[i] & 0xFF, value = ((((b & 15) << 3) + 132) << (b >> 4 & 7)) - 132;
        sum += (b & 0x80) != 0 ? -value : value;
      } else {
        sum += kind == 2 ? from_8(static_cast<std::int8_t>(d[i])) : static_cast<std::int16_t>(d[i] << 8 | d[i + 1]);
      }
    }
    out.samples.push_back(static_cast<std::int16_t>(sum / static_cast<int>(channels)));
  }
  return out;
}

std::optional<Sample> creative(Data d) {
  Sample out{"VOC sound", {}, 0};
  for (std::size_t at = le16(d, 20); at + 4 <= d.size() && at >= 26 && d[at] != 0;) {
    const std::size_t size = le32(d, at) >> 8, body = at + 4;
    if (d[at] == 1 && size > 2 && body + 2 <= d.size()) {
      const int rate = 1'000'000 / (256 - d[body]);
      if (d[body + 1] != 0 || (out.rate != 0 && out.rate != rate)) {
        break; // packed, or at another speed
      }
      out.rate = rate;
      for (const auto b : d.subspan(body + 2, std::min(size - 2, d.size() - body - 2))) {
        out.samples.push_back(from_8(b - 128));
      }
    }
    at = body + size;
  }
  return out.samples.empty() ? std::nullopt : std::optional(std::move(out));
}

} // namespace

std::optional<Sample> read_sample(Data d) {
  auto out = starts(d, "RIFF") && starts(d, "WAVE", 8)               ? wav(d)
             : starts(d, "FORM") && starts(d, "8SVX", 8)             ? amiga(d)
             : starts(d, ".snd")                                     ? sun(d)
             : starts(d, "Creative Voice File\x1A") && d.size() > 26 ? creative(d)
                                                                     : std::nullopt;
  return out && !out->samples.empty() ? out : std::nullopt;
}

std::vector<std::uint8_t> wav_file(std::span<const std::int16_t> samples, int rate) {
  std::vector<std::uint8_t> out;
  const auto text = [&](std::string_view s) { out.insert(out.end(), s.begin(), s.end()); };
  const auto put = [&](std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
      out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
  };
  const auto size = static_cast<std::uint32_t>(samples.size() * 2);
  const auto hertz = static_cast<std::uint32_t>(rate);
  out.reserve(44 + size);
  text("RIFF");
  put(36 + size, 4);
  text("WAVEfmt ");
  put(16, 4);
  put(1, 2);
  put(1, 2);
  put(hertz, 4);
  put(hertz * 2, 4);
  put(2, 2);
  put(16, 2);
  text("data");
  put(size, 4);
  for (const auto s : samples) {
    put(static_cast<std::uint16_t>(s), 2);
  }
  return out;
}

} // namespace vitrine::media
