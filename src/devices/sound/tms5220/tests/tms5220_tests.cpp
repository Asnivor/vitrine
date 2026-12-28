// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/tms5220/tms5220.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint8_t kTalk = 0x80, kBufferLow = 0x40, kBufferEmpty = 0x20;

// The host side as the BBC drives it: a line falls, /READY rises 16 chip clocks later, the line goes high.
void write_byte(Tms5220& chip, std::uint8_t b) {
  chip.set_lines(0x02);  // /WS low
  chip.data_w(b);
  for (int i = 0; i < 64 && chip.io_pending(); ++i) {
    chip.io_clock();
  }
  chip.set_lines(0x03);
}

std::uint8_t read_status(Tms5220& chip) {
  chip.set_lines(0x01);  // /RS low
  for (int i = 0; i < 64 && chip.io_pending(); ++i) {
    chip.io_clock();
  }
  const auto v = chip.status_r();
  chip.set_lines(0x03);
  return v;
}

// a speech ROM image: 256K of zeros, with `bytes` at `address`
std::vector<std::uint8_t> vsm_with(std::uint32_t address, const std::vector<std::uint8_t>& bytes) {
  std::vector<std::uint8_t> rom(0x40000, 0);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    rom[address + i] = bytes[i];
  }
  return rom;
}

// Load Address: five nibbles, least significant first (each command &4n)
void load_address(Tms5220& chip, std::uint32_t address) {
  for (int i = 0; i < 5; ++i) {
    write_byte(chip, static_cast<std::uint8_t>(0x40 | ((address >> (4 * i)) & 0xF)));
  }
}

// A Speak External bit stream: each field is written most significant bit first, while the chip reads
// each FIFO byte least significant bit first.
class FrameBits {
public:
  void put(std::uint32_t value, int bits) {
    for (int i = bits - 1; i >= 0; --i) {
      if (((value >> i) & 1) != 0) {
        bytes_.back() |= static_cast<std::uint8_t>(1 << (bit_ & 7));
      }
      ++bit_;
      if ((bit_ & 7) == 0) {
        bytes_.push_back(0);
      }
    }
  }
  [[nodiscard]] std::vector<std::uint8_t> bytes() const { return bytes_; }

private:
  std::vector<std::uint8_t> bytes_{0};
  int bit_ = 0;
};

// energy, then the repeat flag clear, pitch and the ten K indices.
void put_voiced_frame(FrameBits& bits, int energy, int pitch, const std::array<int, 10>& k) {
  constexpr std::array<int, 10> kBits = {5, 5, 4, 4, 4, 4, 4, 3, 3, 3};
  bits.put(static_cast<std::uint32_t>(energy), 4);
  bits.put(0, 1);  // repeat: new coefficients follow
  bits.put(static_cast<std::uint32_t>(pitch), 6);
  for (std::size_t i = 0; i < k.size(); ++i) {
    bits.put(static_cast<std::uint32_t>(k[i]), kBits[i]);
  }
}

struct ExpectedFrame {
  std::int16_t energy;
  std::int16_t pitch;
  std::array<std::int16_t, 10> k;
};

// Speak the stream and check each frame against the values the chip's tables give.
void check_frames(Tms5220::Variant variant, const std::vector<std::uint8_t>& stream, const ExpectedFrame& first,
                  const ExpectedFrame& second) {
  Tms5220 chip({}, variant);
  (void)read_status(chip);  // clears the interrupt raised at reset
  write_byte(chip, 0x60);   // Speak External
  for (const auto b : stream) {
    write_byte(chip, b);
  }
  const auto step_until = [&](const auto& predicate) {
    for (int n = 0; n < 8000 * 4; ++n) {
      if (predicate(chip.decoded_frame())) {
        return true;
      }
      (void)chip.sample();
    }
    return predicate(chip.decoded_frame());
  };
  const auto same = [](const Tms5220::DecodedFrame& got, const ExpectedFrame& want) {
    return got.energy == want.energy && got.pitch == want.pitch && got.k == want.k;
  };
  REQUIRE(step_until([&](const auto& frame) { return same(frame, first); }));
  CHECK(chip.decoded_frame().energy == first.energy);
  CHECK(chip.decoded_frame().pitch == first.pitch);
  CHECK(chip.decoded_frame().k == first.k);
  REQUIRE(step_until([&](const auto& frame) { return same(frame, second); }));
  CHECK(chip.decoded_frame().energy == second.energy);
  CHECK(chip.decoded_frame().pitch == second.pitch);
  CHECK(chip.decoded_frame().k == second.k);
  // the stop frame (energy 15) halts speech
  REQUIRE(step_until([](const auto& frame) { return frame.energy == 0; }));
  bool stopped = false;
  for (int n = 0; n < 8000 && !stopped; ++n) {
    stopped = !chip.talking();
    (void)chip.sample();
  }
  CHECK(stopped);
}

} // namespace

TEST_CASE("TMS5220 after reset: buffer low and empty, not talking, /READY high", "[sound][tms5220]") {
  Tms5220 chip({});
  CHECK(read_status(chip) == (kBufferLow | kBufferEmpty));
  CHECK_FALSE(chip.ready_low());
}

TEST_CASE("TMS5220 /READY goes low with /WS and high 16 clocks later, when the byte is taken", "[sound][tms5220]") {
  Tms5220 chip({});
  chip.set_lines(0x02);
  chip.data_w(0x00);  // a no-op command
  CHECK(chip.ready_low());
  for (int i = 0; i < 15; ++i) {
    chip.io_clock();
  }
  CHECK(chip.ready_low());
  chip.io_clock();
  CHECK_FALSE(chip.ready_low());
  chip.set_lines(0x03);
}

TEST_CASE("TMS5220 Load Address and Read Byte read the speech ROM, bits least significant first",
          "[sound][tms5220]") {
  // PHROM-style: chip select 15's 16K at &3C000
  Tms5220 chip(vsm_with(0x3C123, {0x01, 0x12}));
  load_address(chip, 0x3C123);
  write_byte(chip, 0x10);  // Read Byte
  // the chip shifts bits in most significant first from the ROM's least significant: the byte reversed
  CHECK(read_status(chip) == 0x80);
  write_byte(chip, 0x10);
  CHECK(read_status(chip) == 0x48);
  // after the data register is read, a read is the status again
  CHECK((read_status(chip) & kTalk) == 0);
}

TEST_CASE("TMS5220 Speak External talks once the FIFO passes half full, and a stop frame ends it with an interrupt",
          "[sound][tms5220]") {
  Tms5220 chip({});
  (void)read_status(chip);  // clears the interrupt raised at reset
  write_byte(chip, 0x60);   // Speak External
  // frames: energy 9, voiced (repeat 0, pitch 20), ten k indices: 4+1+6+5+5+4+4+4+4+4+3+3+3 = 50 bits each;
  // some, then a stop frame (energy 15)
  std::vector<std::uint8_t> data(12, 0x99);
  data.push_back(0xFF);  // the stop code in the last bits
  data.push_back(0xFF);
  for (std::size_t i = 0; i < 8; ++i) {
    write_byte(chip, data[i]);
  }
  CHECK((read_status(chip) & kTalk) == 0);  // eight bytes: still buffer low
  write_byte(chip, data[8]);                // the ninth: SPEN
  CHECK((read_status(chip) & kTalk) == kTalk);
  for (std::size_t i = 9; i < data.size(); ++i) {
    write_byte(chip, data[i]);
  }
  bool sound = false;
  bool stopped = false;
  for (int n = 0; n < 8000 * 2; ++n) {
    const auto s = chip.sample();
    sound = sound || (s != -1 && s != 0);
    if (!chip.talking()) {
      stopped = true;
      break;
    }
  }
  CHECK(sound);
  CHECK(stopped);
  CHECK(chip.int_low());
  CHECK((read_status(chip) & kTalk) == 0);
  CHECK_FALSE(chip.int_low());  // the status read clears it
}

TEST_CASE("TMS5220 Speak from the speech ROM: a frame, then the stop code", "[sound][tms5220]") {
  // energy 15 (stop) in the first four bits read: bits are taken least significant first, so &0F
  Tms5220 chip(vsm_with(0x3C000, {0x0F}));
  (void)read_status(chip);
  load_address(chip, 0x3C000);
  write_byte(chip, 0x50);  // Speak
  CHECK((read_status(chip) & kTalk) == kTalk);
  bool stopped = false;
  for (int n = 0; n < 8000; ++n) {
    (void)chip.sample();
    if ((read_status(chip) & kTalk) == 0) {
      stopped = true;
      break;
    }
  }
  CHECK(stopped);
}

TEST_CASE("TMS5220 Speak without a speech ROM ends at the first frame", "[sound][tms5220]") {
  Tms5220 chip({});
  (void)read_status(chip);
  write_byte(chip, 0x50);
  CHECK((read_status(chip) & kTalk) == kTalk);
  int samples = 0;
  while (samples < 8000 && (read_status(chip) & kTalk) != 0) {
    (void)chip.sample();
    ++samples;
  }
  constexpr int kFrame = 200;
  CHECK(samples <= 3 * kFrame);
}

TEST_CASE("TMS5220 and TMS5200/CD2501E decode the same frames with their own pitch and K tables",
          "[sound][tms5220]") {
  FrameBits bits;
  put_voiced_frame(bits, 9, 16, {20, 5, 15, 0, 15, 8, 1, 4, 7, 3});
  put_voiced_frame(bits, 12, 40, {3, 29, 0, 15, 0, 15, 15, 0, 0, 0});
  bits.put(0x0F, 4);  // stop frame
  const auto stream = bits.bytes();
  REQUIRE(stream.size() <= 16);
  SECTION("TMS5220 keeps its own tables by default") {
    check_frames(Tms5220::Variant::kTms5220, stream, {23, 30, {-227, -175, 368, -328, 368, 98, -260, 124, 307, 14}},
                 {63, 68, {-495, 470, -441, 506, -328, 409, 409, -256, -256, -205}});
  }
  SECTION("TMS5200/CD2501E uses the TI-99/4A Speech Synthesizer's tables") {
    check_frames(Tms5220::Variant::kTms5200, stream, {23, 29, {13, -258, 341, -290, 344, 158, -218, 187, 261, -10}},
                 {63, 81, {-490, 438, -407, 371, -318, 377, 332, -205, -249, -190}});
  }
}

TEST_CASE("TMS5220 state round-trips", "[sound][tms5220]") {
  Tms5220 a({});
  write_byte(a, 0x60);
  for (int i = 0; i < 10; ++i) {
    write_byte(a, 0x99);
  }
  for (int n = 0; n < 500; ++n) {
    (void)a.sample();
  }
  std::vector<std::byte> state;
  auto w = vitrine::emu::StateArchive::writer(state);
  a.sync_state(w);
  Tms5220 b({});
  auto r = vitrine::emu::StateArchive::reader(state);
  b.sync_state(r);
  for (int n = 0; n < 2000; ++n) {
    REQUIRE(a.sample() == b.sample());
  }
}

TEST_CASE("TMS5220 a full external FIFO rejects a seventeenth byte", "[sound][tms5220]") {
  Tms5220 chip({});
  (void)read_status(chip);
  write_byte(chip, 0x60); // Speak External
  for (int i = 0; i < 16; ++i) {
    write_byte(chip, 0x99);
  }

  // Nine bytes or more clear BL and start SPEN. A sixteen-byte FIFO is full, so neither BE nor BL is set.
  CHECK((read_status(chip) & (kTalk | kBufferLow | kBufferEmpty)) == kTalk);

  chip.set_lines(0x02); // /WS low
  chip.data_w(0x55);
  for (int i = 0; i < 16; ++i) {
    chip.io_clock();
  }
  CHECK(chip.ready_low()); // the busy chip retries /READY every 16 clocks instead of taking the byte
  chip.set_lines(0x03);
  CHECK((read_status(chip) & (kTalk | kBufferLow | kBufferEmpty)) == kTalk);
}

TEST_CASE("TMS5220 an empty external FIFO raises and holds the interrupt until a status read", "[sound][tms5220]") {
  Tms5220 chip({});
  (void)read_status(chip);
  write_byte(chip, 0x60);
  for (int i = 0; i < 9; ++i) {
    write_byte(chip, 0x00);
  }

  bool stopped = false;
  for (int n = 0; n < 8000 && !stopped; ++n) {
    (void)chip.sample();
    stopped = !chip.talking();
  }
  REQUIRE(stopped);
  CHECK(chip.int_low());

  // With /RS held low, the status is latched after the 16-clock ready delay and clears /INT.
  chip.set_lines(0x01);
  for (int i = 0; i < 16; ++i) {
    chip.io_clock();
  }
  CHECK(chip.status_r() == (kBufferLow | kBufferEmpty));
  CHECK_FALSE(chip.int_low());
  chip.set_lines(0x03);
}

TEST_CASE("TMS5220 status stays latched while /RS is held low", "[sound][tms5220]") {
  Tms5220 chip({});
  (void)read_status(chip);
  write_byte(chip, 0x60);
  write_byte(chip, 0xFF);

  chip.set_lines(0x01);
  for (int i = 0; i < 16; ++i) {
    chip.io_clock();
  }
  // The status byte is latched at the READY rise: one byte in the FIFO leaves BL set and BE clear.
  CHECK(chip.status_r() == kBufferLow);
  chip.set_lines(0x03);
  CHECK((read_status(chip) & kTalk) == 0);
}

TEST_CASE("TMS5220 state saved between frame parses resumes with the same FIFO and synthesis", "[sound][tms5220]") {
  Tms5220 a({});
  (void)read_status(a);
  write_byte(a, 0x60);
  for (int i = 0; i < 10; ++i) {
    write_byte(a, 0x99);
  }
  for (int n = 0; n < 600; ++n) {
    (void)a.sample();
  }

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.sync_state(writer);
  Tms5220 b({});
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.sync_state(reader);
  reader.finish();

  // Both copies start from the same synthesis point, so every later output sample must agree.
  for (int n = 0; n < 1600; ++n) {
    REQUIRE(a.sample() == b.sample());
  }
  CHECK(a.talking() == b.talking());
}
