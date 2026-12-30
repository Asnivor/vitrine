// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06, tape_uef.c, GPL-3.0
//
// UEF (Unified Emulator Format, Thomas Harte's), the Acorn tape image, as beebjit reads it (tape_uef.c,
// GPL-3.0: which chunks matter, MakeUEF's parity mix-up before V2.4), turned into the FSK signal the
// tape carries for Vitrine's tape deck. The Serial ULA decodes it back.

#include "devices/storage/tape/formats/tape_formats.h"

#include "common/compress.h"

#include <cmath>
#include <cstring>
#include <string>

namespace vitrine::devices {

namespace {

constexpr double kTstatesPerSecond = 3'500'000.0;

// Writes the signal: half-cycles of the two tones, gaps, at a carried fractional time.
class Signal {
public:
  explicit Signal(std::vector<TapeBlock>& blocks) : blocks_(blocks) {}

  void begin(TapeBlockType type) {
    flush();
    current_ = TapeBlock{};
    current_.type = type;
    current_.initial_level = level_;
    open_ = true;
  }
  TapeBlock& block() { return current_; }

  void half(double seconds) {
    add(seconds, level_);
    level_ = !level_;
  }
  // a cycle of the high tone (a 1 bit is two at 1200 baud) or the low one (a 0 bit is one)
  void high_cycle() {
    half(1.0 / (4.0 * base_));
    half(1.0 / (4.0 * base_));
  }
  void low_cycle() {
    half(1.0 / (2.0 * base_));
    half(1.0 / (2.0 * base_));
  }
  void bit(bool one) {
    for (int i = 0; i < baud_scale_; ++i) {
      if (one) {
        high_cycle();
        high_cycle();
      } else {
        low_cycle();
      }
    }
  }
  // a byte as the ACIA frames it: start, data (LSB first), optional parity, stop bits
  void byte(std::uint8_t v, int data_bits = 8, int parity = -1, int stop_bits = 1) {
    bit(false);
    for (int i = 0; i < data_bits; ++i) {
      bit(((v >> i) & 1) != 0);
    }
    if (parity >= 0) {
      bit(parity != 0);
    }
    for (int i = 0; i < stop_bits; ++i) {
      bit(true);
    }
  }
  void silence(double seconds) {
    if (seconds > 0) {
      add(seconds, level_);
    }
  }

  void set_base(double hz) {
    if (hz > 100.0 && hz < 10000.0) {
      base_ = hz;
    }
  }
  void set_baud_scale(int s) { baud_scale_ = s; }
  [[nodiscard]] double base() const { return base_; }

  void flush() {
    if (open_ && !current_.periods.empty()) {
      blocks_.push_back(std::move(current_));
    }
    open_ = false;
  }

private:
  void add(double seconds, bool level) {
    carry_ += seconds * kTstatesPerSecond;
    const auto whole = static_cast<int>(std::floor(carry_));
    carry_ -= whole;
    if (whole > 0) {
      current_.add_period(whole, level);
    }
  }

  std::vector<TapeBlock>& blocks_;
  TapeBlock current_;
  bool open_ = false;
  bool level_ = false;
  double carry_ = 0.0;
  double base_ = 1200.0;
  int baud_scale_ = 1;
};

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(tape_detail::word(d, at)) | (static_cast<std::uint32_t>(tape_detail::word(d, at + 2)) << 16);
}

float le_float(std::span<const std::uint8_t> d, std::size_t at) {
  const std::uint32_t bits = le32(d, at);
  float f;
  std::memcpy(&f, &bits, sizeof f);
  return f;
}

// A BBC tape block's header (after the &2A sync byte): its file name and block number
void describe(TapeBlock& b, std::span<const std::uint8_t> chunk) {
  std::size_t at = 0;
  while (at < chunk.size() && chunk[at] != 0x2A) {
    ++at;
  }
  if (at >= chunk.size()) {
    b.add_info(TapeInfo::DataBytes, std::to_string(chunk.size()) + " bytes");
    return;
  }
  ++at;
  std::string name;
  while (at < chunk.size() && chunk[at] != 0 && name.size() < 10) {
    name.push_back(static_cast<char>(chunk[at] & 0x7F));
    ++at;
  }
  ++at;  // the name's terminator
  if (at + 12 <= chunk.size()) {
    const int number = chunk[at + 8] | (chunk[at + 9] << 8);
    const int length = chunk[at + 10] | (chunk[at + 11] << 8);
    b.add_info(TapeInfo::Program, name + " (block " + std::to_string(number) + ")");
    b.add_info(TapeInfo::DataLength, std::to_string(length));
  } else {
    b.add_info(TapeInfo::Program, name);
  }
}

} // namespace

bool is_uef(std::span<const std::uint8_t> data) {
  if (is_gzip(data)) {
    if (data.size() >= 4) {
      const std::uint32_t size = le32(data, data.size() - 4);
      if (size > 64 * 1024 * 1024) {
        return false;
      }
    }
    const auto inner = gunzip(data);
    return inner && inner->size() >= 12 && std::memcmp(inner->data(), "UEF File!", 10) == 0;
  }
  return data.size() >= 12 && std::memcmp(data.data(), "UEF File!", 10) == 0;
}

std::vector<TapeBlock> read_uef(std::span<const std::uint8_t> data) {
  std::vector<std::uint8_t> inflated;
  if (is_gzip(data)) {
    const std::uint32_t size = le32(data, data.size() - 4);
    if (size > 64 * 1024 * 1024) {
      throw TapeFormatError("the gzip UEF file asks for too much memory");
    }
    auto inner = gunzip(data);
    if (!inner) {
      throw TapeFormatError("the UEF file's compression is damaged");
    }
    inflated = std::move(*inner);
    data = inflated;
  }
  if (data.size() < 12 || std::memcmp(data.data(), "UEF File!", 10) != 0) {
    throw TapeFormatError("not a UEF file");
  }
  std::vector<TapeBlock> blocks;
  Signal sig(blocks);
  bool correct_parity = false;
  bool disc_chunks = false;
  std::size_t at = 12;
  while (at + 6 <= data.size()) {
    const int type = tape_detail::word(data, at);
    const std::uint32_t length = le32(data, at + 2);
    at += 6;
    if (length > data.size() - at) {
      throw TapeFormatError("a UEF chunk runs past the end of the file");
    }
    const auto chunk = data.subspan(at, length);
    switch (type) {
    case 0x0000:  // origin: MakeUEF from V2.4 has the parity the right way round
      if (length >= 12 && std::memcmp(chunk.data(), "MakeUEF V", 9) == 0) {
        correct_parity = chunk[9] > '2' || (chunk[9] == '2' && chunk[11] >= '4');
      }
      break;
    case 0x0100:  // data, 8N1
      sig.begin(TapeBlockType::UefData);
      describe(sig.block(), chunk);
      for (const auto b : chunk) {
        sig.byte(b);
      }
      break;
    case 0x0102: {  // explicit bits: the first byte says how many of the last byte's bits are unused
      if (length < 1) {
        break;
      }
      sig.begin(TapeBlockType::UefData);
      if (static_cast<std::size_t>(chunk[0]) > (length - 1) * 8) {
        throw TapeFormatError("a UEF explicit-bit chunk is shorter than its unused-bit count");
      }
      const std::size_t bits = (length - 1) * 8 - chunk[0];
      for (std::size_t i = 0; i < bits; ++i) {
        sig.bit(((chunk[1 + i / 8] >> (i % 8)) & 1) != 0);
      }
      break;
    }
    case 0x0104: {  // defined format: data bits, parity (N/E/O), stop bits
      if (length < 3) {
        break;
      }
      sig.begin(TapeBlockType::UefData);
      const int data_bits = chunk[0] == 7 ? 7 : 8;
      const char parity_kind = static_cast<char>(chunk[1]);
      const int stop_bits = chunk[2] == 2 ? 2 : 1;
      describe(sig.block(), chunk.subspan(3));
      for (std::size_t i = 3; i < length; ++i) {
        const std::uint8_t v = chunk[i];
        int parity = -1;
        if (parity_kind == 'E' || parity_kind == 'O') {
          int ones = 0;
          for (int b = 0; b < data_bits; ++b) {
            ones += (v >> b) & 1;
          }
          bool p = (ones & 1) != 0;  // even parity: the bit that makes the ones even
          if (parity_kind == 'O') {
            p = !p;
          }
          if (!correct_parity) {
            p = !p;  // MakeUEF before V2.4 wrote odd for even and even for odd
          }
          parity = p ? 1 : 0;
        }
        sig.byte(v, data_bits, parity, stop_bits);
      }
      break;
    }
    case 0x0110: {  // carrier tone, in cycles of the high tone
      if (length < 2) {
        break;
      }
      sig.begin(TapeBlockType::UefCarrier);
      const int cycles = tape_detail::word(chunk, 0);
      sig.block().add_info(TapeInfo::PulseCount, std::to_string(cycles) + " cycles");
      for (int i = 0; i < cycles; ++i) {
        sig.high_cycle();
      }
      break;
    }
    case 0x0111: {  // carrier, a dummy byte (&AA), carrier
      if (length < 4) {
        break;
      }
      sig.begin(TapeBlockType::UefCarrier);
      for (int i = 0; i < tape_detail::word(chunk, 0); ++i) {
        sig.high_cycle();
      }
      sig.byte(0xAA);
      for (int i = 0; i < tape_detail::word(chunk, 2); ++i) {
        sig.high_cycle();
      }
      break;
    }
    case 0x0112:  // gap, in units of 1/(2 x baud) seconds
      if (length >= 2) {
        sig.begin(TapeBlockType::UefGap);
        sig.silence(tape_detail::word(chunk, 0) / (2.0 * sig.base()));
      }
      break;
    case 0x0116:  // gap, in seconds
      if (length >= 4) {
        const float s = le_float(chunk, 0);
        if (s > 0 && s < 3600) {
          sig.begin(TapeBlockType::UefGap);
          sig.silence(s);
        }
      }
      break;
    case 0x0113:  // the base frequency changes
      if (length >= 4) {
        sig.set_base(le_float(chunk, 0));
      }
      break;
    case 0x0114: {  // security cycles: 24-bit count, the first and last cycle's shape, then the cycles
      if (length < 5) {
        break;
      }
      const std::uint32_t count = chunk[0] | (chunk[1] << 8) | (chunk[2] << 16);
      const bool half_first = chunk[3] == 'P', half_last = chunk[4] == 'W';
      sig.begin(TapeBlockType::UefCarrier);
      for (std::uint32_t i = 0; i < count && 5 + i / 8 < length; ++i) {
        const bool high = ((chunk[5 + i / 8] >> (7 - i % 8)) & 1) != 0;
        const double half = high ? 1.0 / (4.0 * sig.base()) : 1.0 / (2.0 * sig.base());
        if (!(i == 0 && half_first)) {
          sig.half(half);
        }
        if (!(i + 1 == count && half_last)) {
          sig.half(half);
        }
      }
      break;
    }
    case 0x0117:  // the data encoding: 300 or 1200 baud
      if (length >= 2) {
        sig.set_baud_scale(tape_detail::word(chunk, 0) == 300 ? 4 : 1);
      }
      break;
    default:
      if ((type & 0xFF00) == 0x0200) {
        disc_chunks = true;  // (a disc image wrapped in a UEF: not a tape)
      }
      break;  // comments, target machine, position markers, phase changes: nothing to play
    }
    at += length;
  }
  sig.flush();
  if (blocks.empty()) {
    throw TapeFormatError(disc_chunks ? "the UEF file holds a disc image (its chunks &0200/&0201), not a tape"
                                      : "the UEF file has nothing to play");
  }
  return blocks;
}

} // namespace vitrine::devices
