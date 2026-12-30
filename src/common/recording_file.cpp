// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// AIFF from Apple's "Audio Interchange File Format: AIFF", version 1.3 (1989), and the AIFF-C draft (1991).

#include "common/recording_file.h"

#include "common/flac.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine {
namespace {

using Data = std::span<const std::uint8_t>;

constexpr std::size_t kWavHeader = 44;
constexpr std::uint64_t kLargestWav = 0xFFFFFFFFu;
constexpr int kWavBits = 16;

Data octets(std::span<const std::byte> data) {
  return {reinterpret_cast<const std::uint8_t*>(data.data()), data.size()};
}
bool has(Data data, std::size_t at, std::string_view mark) {
  return at + mark.size() <= data.size() &&
         std::equal(mark.begin(), mark.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}
std::uint32_t big(Data data, std::size_t at, int count) {
  std::uint32_t value = 0;
  for (int i = 0; i < count; ++i) {
    value = value << 8 | data[at + static_cast<std::size_t>(i)];
  }
  return value;
}

std::int16_t to_16_bits(std::int32_t sample, int bits) {
  return static_cast<std::int16_t>(bits >= kWavBits ? sample >> (bits - kWavBits) : sample * (1 << (kWavBits - bits)));
}

struct Shape {
  int channels = 0;
  int rate = 0;
  std::uint64_t frames = 0;
};

class Wav {
public:
  explicit Wav(const Shape& shape) {
    const std::uint64_t size = size_of(shape);
    out_.reserve(static_cast<std::size_t>(size));
    const int frame = shape.channels * kWavBits / 8;
    text("RIFF");
    little(static_cast<std::uint32_t>(size - 8), 4);
    text("WAVEfmt ");
    little(16, 4);
    little(1, 2); // plain samples
    little(static_cast<std::uint32_t>(shape.channels), 2);
    little(static_cast<std::uint32_t>(shape.rate), 4);
    little(static_cast<std::uint32_t>(shape.rate) * static_cast<std::uint32_t>(frame), 4);
    little(static_cast<std::uint32_t>(frame), 2);
    little(kWavBits, 2);
    text("data");
    little(static_cast<std::uint32_t>(size - kWavHeader), 4);
  }
  static std::uint64_t size_of(const Shape& shape) {
    const auto frame = static_cast<std::uint64_t>(shape.channels) * (kWavBits / 8);
    if (frame == 0 || shape.rate <= 0 || shape.frames > (kLargestWav - kWavHeader) / frame) {
      throw std::runtime_error("this recording is too long, or says nothing sensible of its sound");
    }
    return kWavHeader + shape.frames * frame;
  }
  void add(std::int16_t sample) { little(static_cast<std::uint16_t>(sample), 2); }
  [[nodiscard]] std::vector<std::byte> take() { return std::move(out_); }

private:
  void text(std::string_view letters) {
    for (const char letter : letters) {
      out_.push_back(static_cast<std::byte>(letter));
    }
  }
  void little(std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) {
      out_.push_back(static_cast<std::byte>(value >> (8 * i) & 0xFF));
    }
  }
  std::vector<std::byte> out_;
};

struct Aiff {
  Shape shape;
  int bits = 0;
  bool little_ended = false;
  Data sound;
};

bool is_aiff(Data data) { return has(data, 0, "FORM") && (has(data, 8, "AIFF") || has(data, 8, "AIFC")); }

// The rate is a number of 80 bits: a sign and an exponent of 15 bits from 16383, and 64 bits with their point after the first.
int rate_of(Data data, std::size_t at) {
  constexpr int kMiddle = 16'383;
  const int exponent = static_cast<int>(big(data, at, 2) & 0x7FFF) - kMiddle;
  constexpr int kLargest = 20; // some 2 MHz
  if (exponent < 0 || exponent > kLargest) {
    return 0;
  }
  return static_cast<int>(big(data, at + 2, 4) >> (31 - exponent));
}

Aiff read_aiff(Data data) {
  constexpr std::size_t kChunkHeader = 8;
  constexpr std::size_t kCommon = 18;
  Aiff out;
  for (std::size_t at = 12; at + kChunkHeader <= data.size();) {
    const std::size_t body = at + kChunkHeader;
    const std::size_t length = std::min<std::size_t>(big(data, at + 4, 4), data.size() - body);
    if (has(data, at, "COMM") && length >= kCommon) {
      out.shape.channels = static_cast<int>(big(data, body, 2));
      out.shape.frames = big(data, body + 2, 4);
      out.bits = static_cast<int>(big(data, body + 6, 2));
      out.shape.rate = rate_of(data, body + 8);
      if (has(data, 8, "AIFC") && !has(data, body + kCommon, "NONE")) {
        out.little_ended = has(data, body + kCommon, "sowt");
        if (!out.little_ended) {
          throw std::runtime_error("only an AIFF of plain samples can be read");
        }
      }
    } else if (has(data, at, "SSND") && length >= 8) {
      const std::size_t skipped = std::min<std::size_t>(big(data, body, 4), length - 8);
      out.sound = data.subspan(body + 8 + skipped, length - 8 - skipped);
    }
    at = body + length + (length & 1);
  }
  if (out.shape.channels <= 0 || out.bits <= 0 || out.bits > 32) {
    throw std::runtime_error("the AIFF file doesn't say what it holds");
  }
  // what is there, where a file is cut short
  const auto frame = static_cast<std::uint64_t>(out.shape.channels) * static_cast<std::uint64_t>((out.bits + 7) / 8);
  out.shape.frames = std::min<std::uint64_t>(out.shape.frames, out.sound.size() / frame);
  if (out.shape.frames == 0) {
    throw std::runtime_error("the AIFF file has no sound");
  }
  return out;
}

std::vector<std::byte> aiff_to_wav(Data data) {
  const Aiff aiff = read_aiff(data);
  Wav wav(aiff.shape);
  // A sample fills whole bytes from the highest bit on, so the first two have all that is kept.
  const auto bytes = static_cast<std::size_t>((aiff.bits + 7) / 8);
  const auto samples = static_cast<std::size_t>(aiff.shape.frames) * static_cast<std::size_t>(aiff.shape.channels);
  for (std::size_t i = 0; i < samples; ++i) {
    const std::size_t at = i * bytes;
    const std::uint8_t high = aiff.sound[aiff.little_ended ? at + bytes - 1 : at];
    const std::uint8_t low = bytes == 1 ? std::uint8_t{0} : aiff.sound[aiff.little_ended ? at + bytes - 2 : at + 1];
    wav.add(static_cast<std::int16_t>(high << 8 | low));
  }
  return wav.take();
}

Shape shape_of(const FlacFile& flac) {
  return {flac.channels(), flac.rate(), static_cast<std::uint64_t>(std::max<std::int64_t>(flac.frames(), 0))};
}

std::vector<std::byte> flac_to_wav(Data data) {
  FlacFile flac(data);
  Wav wav(shape_of(flac));
  for (std::int64_t at = 0; at < flac.frames();) {
    const auto block = flac.read(at);
    const auto from = static_cast<int>(at - block.first);
    if (from < 0 || from >= block.length) {
      break;
    }
    for (int i = from; i < block.length && at < flac.frames(); ++i, ++at) {
      for (int channel = 0; channel < flac.channels(); ++channel) {
        wav.add(to_16_bits(flac.sample(channel, i), flac.bits()));
      }
    }
  }
  return wav.take();
}

} // namespace

bool is_packed_recording(std::span<const std::byte> data) { return is_aiff(octets(data)) || is_flac(octets(data)); }

std::uint64_t recording_wav_size(std::span<const std::byte> data) {
  return Wav::size_of(is_flac(octets(data)) ? shape_of(FlacFile(octets(data))) : read_aiff(octets(data)).shape);
}

std::vector<std::byte> recording_to_wav(std::span<const std::byte> data) {
  return is_flac(octets(data)) ? flac_to_wav(octets(data)) : aiff_to_wav(octets(data));
}

} // namespace vitrine
