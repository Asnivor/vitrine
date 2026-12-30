// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/recording_file.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/tape/recording/tape_recording.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {
using vitrine::devices::TapeFormatError;
using vitrine::devices::TapeRecording;

constexpr int kBlock = 16;
constexpr int kLeftSide = 8;

class BitWriter {
public:
  void put(std::int64_t value, int bits) {
    for (int bit = bits - 1; bit >= 0; --bit) {
      if (used_ % 8 == 0) {
        bytes.push_back(0);
      }
      bytes.back() = static_cast<std::uint8_t>(bytes.back() | (((value >> bit) & 1) << (7 - used_ % 8)));
      ++used_;
    }
  }
  void align() { used_ = (used_ + 7) / 8 * 8; }

  std::vector<std::uint8_t> bytes;

private:
  int used_ = 0;
};

int crc8(const std::vector<std::uint8_t>& bytes, std::size_t from) {
  int crc = 0;
  for (std::size_t at = from; at < bytes.size(); ++at) {
    crc ^= bytes[at];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 0x80) != 0 ? ((crc << 1) ^ 7) & 0xFF : crc << 1;
    }
  }
  return crc;
}

void begin_block(BitWriter& out, int number, int assignment) {
  out.align();
  const std::size_t start = out.bytes.size();
  out.put(0xFFF8, 16);
  out.put(6, 4); // the length follows, in 8 bits
  out.put(0, 4); // the rate and the bits are the file's
  out.put(assignment, 4);
  out.put(0, 4);
  out.put(number, 8);
  out.put(kBlock - 1, 8);
  out.put(crc8(out.bytes, start), 8);
}

void subframe(BitWriter& out, int type) {
  out.put(0, 1);
  out.put(type, 6);
  out.put(0, 1);
}

// One partition of errors, each written with a parameter of 2.
void residual(BitWriter& out, const std::vector<int>& errors) {
  out.put(0, 2);
  out.put(0, 4);
  out.put(2, 4);
  for (const int error : errors) {
    const int folded = error >= 0 ? error * 2 : -error * 2 - 1;
    out.put(1, (folded >> 2) + 1);
    out.put(folded & 3, 2);
  }
}

// Three blocks of 16 samples at 8 kHz, one of each kind of subframe that matters.
std::vector<std::uint8_t> small_flac() {
  BitWriter out;
  for (const char letter : std::string_view("fLaC")) {
    out.put(letter, 8);
  }
  out.put(0x80, 8); // the only block of facts
  out.put(34, 24);
  out.put(kBlock, 16);
  out.put(kBlock, 16);
  out.put(0, 24);
  out.put(0, 24);
  out.put(8000, 20);
  out.put(1, 3);
  out.put(15, 5);
  out.put(0, 36);
  for (int byte = 0; byte < 16; ++byte) {
    out.put(0, 8);
  }

  begin_block(out, 0, 1);
  subframe(out, 0); // constant
  out.put(-5, 16);
  subframe(out, 1); // as they are
  for (int index = 0; index < kBlock; ++index) {
    out.put(index * 100 - 800, 16);
  }

  begin_block(out, 1, 1);
  subframe(out, 8 + 1); // the last sample, and an error of -3
  out.put(1000, 16);
  residual(out, std::vector<int>(kBlock - 1, -3));
  subframe(out, 32 + 1); // two coefficients: twice the last less the one before
  out.put(10, 16);
  out.put(20, 16);
  out.put(5 - 1, 4);
  out.put(1, 5); // halved, so they are written doubled
  out.put(4, 5);
  out.put(-2, 5);
  residual(out, std::vector<int>(kBlock - 2, 0));

  begin_block(out, 2, kLeftSide);
  subframe(out, 0);
  out.put(300, 16);
  subframe(out, 0);
  out.put(-40, 17);
  out.align();
  out.put(0, 16);
  return out.bytes;
}

TEST_CASE("A FLAC tape is read from any place in it", "[tape][segaai]") {
  TapeRecording tape(small_flac());
  CHECK(tape.rate() == 8000);
  REQUIRE(tape.length() == 3 * kBlock);
  // The last block first: the left track, and the right as its difference.
  CHECK(tape.at(2 * kBlock + 3).left == 300);
  CHECK(tape.at(2 * kBlock + 3).right == 340);
  CHECK(tape.at(0).left == -5);
  CHECK(tape.at(0).right == -800);
  CHECK(tape.at(kBlock - 1).right == 700);
  CHECK(tape.at(kBlock).left == 1000);
  CHECK(tape.at(2 * kBlock - 1).left == 1000 - 45);
  CHECK(tape.at(kBlock + 2).right == 30);
  CHECK(tape.at(2 * kBlock - 1).right == 160);
  CHECK(tape.at(-1).left == 0);
  CHECK(tape.at(3 * kBlock).left == 0);
}

TEST_CASE("A FLAC as a WAV has the same sound", "[tape][recording]") {
  const auto flac = small_flac();
  const auto wav = vitrine::recording_to_wav(std::as_bytes(std::span(flac)));
  CHECK(wav.size() == vitrine::recording_wav_size(std::as_bytes(std::span(flac))));
  const auto* first = reinterpret_cast<const std::uint8_t*>(wav.data());
  TapeRecording same({first, first + wav.size()});
  TapeRecording tape(flac);
  REQUIRE(same.length() == tape.length());
  CHECK(same.rate() == tape.rate());
  for (std::int64_t at = 0; at < tape.length(); ++at) {
    CHECK(same.at(at).left == tape.at(at).left);
    CHECK(same.at(at).right == tape.at(at).right);
  }
}

TEST_CASE("A WAV tape has its two tracks, or one on both", "[tape][segaai]") {
  const auto wav = [](int channels) {
    BitWriter out;
    const auto text = [&](std::string_view letters) {
      for (const char letter : letters) {
        out.put(letter, 8);
      }
    };
    const auto little = [&](int value, int bytes) {
      for (int byte = 0; byte < bytes; ++byte) {
        out.put(value >> (8 * byte) & 0xFF, 8);
      }
    };
    text("RIFF");
    little(0, 4);
    text("WAVEfmt ");
    little(16, 4);
    little(1, 2);
    little(channels, 2);
    little(44100, 4);
    little(0, 4);
    little(0, 2);
    little(16, 2);
    text("data");
    little(8, 4);
    for (const int sample : {100, -200, 300, -400}) {
      little(sample, 2);
    }
    return out.bytes;
  };
  TapeRecording two(wav(2));
  REQUIRE(two.length() == 2);
  CHECK(two.at(1).left == 300);
  CHECK(two.at(1).right == -400);
  TapeRecording one(wav(1));
  REQUIRE(one.length() == 4);
  CHECK(one.at(1).left == -200);
  CHECK(one.at(1).right == -200);
  CHECK_THROWS_AS(TapeRecording(std::vector<std::uint8_t>(100, 0)), TapeFormatError);
}

TEST_CASE("A WAV tape scales 24-bit samples to 16 bits", "[tape][segaai]") {
  BitWriter out;
  const auto text = [&](std::string_view letters) {
    for (const char letter : letters) {
      out.put(letter, 8);
    }
  };
  const auto little = [&](int value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      out.put(value >> (8 * byte) & 0xFF, 8);
    }
  };
  text("RIFF");
  little(0, 4);
  text("WAVEfmt ");
  little(16, 4);
  little(1, 2);
  little(1, 2);
  little(8000, 4);
  little(24000, 4);
  little(3, 2);
  little(24, 2);
  text("data");
  little(6, 4);
  // +0x010203 and -0x000100 have signed 24-bit values +66051 and -256.
  little(0x010203, 3);
  little(0xFFFF00, 3);
  TapeRecording tape(out.bytes);

  REQUIRE(tape.length() == 2);
  // The top 16 bits are 0x0102 and 0xFFFF, producing 258 and -1.
  CHECK(tape.at(0).left == 258);
  CHECK(tape.at(1).left == -1);
}

TEST_CASE("A WAV tape rejects a 32-bit sample format", "[tape][segaai]") {
  BitWriter out;
  const auto text = [&](std::string_view letters) {
    for (const char letter : letters) {
      out.put(letter, 8);
    }
  };
  const auto little = [&](int value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      out.put(value >> (8 * byte) & 0xFF, 8);
    }
  };
  text("RIFF");
  little(36, 4);
  text("WAVEfmt ");
  little(16, 4);
  little(1, 2);
  little(1, 2);
  little(8000, 4);
  little(32000, 4);
  little(4, 2);
  little(32, 2);
  text("data");
  little(4, 4);
  little(0, 4);

  CHECK_THROWS_AS(TapeRecording(out.bytes), TapeFormatError);
}

TEST_CASE("A WAV tape loads a block once and keeps it for a nearby sample", "[tape][segaai]") {
  constexpr int kWavBlock = 4096;
  BitWriter out;
  const auto text = [&](std::string_view letters) {
    for (const char letter : letters) {
      out.put(letter, 8);
    }
  };
  const auto little = [&](int value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      out.put(value >> (8 * byte) & 0xFF, 8);
    }
  };
  text("RIFF");
  little(0, 4);
  text("WAVEfmt ");
  little(16, 4);
  little(1, 2);
  little(1, 2);
  little(8000, 4);
  little(16000, 4);
  little(2, 2);
  little(16, 2);
  text("data");
  little(kWavBlock * 2, 4);
  for (int index = 0; index < kWavBlock; ++index) {
    little(index < 16 ? index * 100 : -1000, 2);
  }
  TapeRecording tape(out.bytes);

  // The first access loads samples 0 through 4095; the next 4095 remains in that block.
  REQUIRE(tape.length() == kWavBlock);
  CHECK(tape.at(kWavBlock - 2).left == -1000);
  CHECK(tape.at(kWavBlock - 1).left == -1000);
  CHECK(tape.at(kWavBlock).left == 0);
}

TEST_CASE("A 16-bit WAV tape preserves both ends of the signed sample range", "[tape][segaai]") {
  BitWriter out;
  const auto text = [&](std::string_view letters) {
    for (const char letter : letters) {
      out.put(letter, 8);
    }
  };
  const auto little = [&](int value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      out.put(value >> (8 * byte) & 0xFF, 8);
    }
  };
  text("RIFF");
  little(0, 4);
  text("WAVEfmt ");
  little(16, 4);
  little(1, 2);
  little(2, 2);
  little(44100, 4);
  little(176400, 4);
  little(4, 2);
  little(16, 2);
  text("data");
  little(8, 4);
  little(-32768, 2);
  little(32767, 2);
  little(32767, 2);
  little(-32768, 2);
  TapeRecording tape(out.bytes);

  REQUIRE(tape.length() == 2);
  CHECK(tape.at(0).left == -32768);
  CHECK(tape.at(0).right == 32767);
  CHECK(tape.at(1).left == 32767);
  CHECK(tape.at(1).right == -32768);
}

} // namespace
