// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// POKEY (devices/sound/pokey): the timer periods at each clock and linked, RANDOM's sequence, the keyboard scan,
// the pot scan and the serial port, against the Altirra Hardware Reference Manual's figures.

#include "devices/sound/pokey/pokey.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using namespace vitrine::devices;

namespace {

struct Rig {
  Pokey pokey;
  StereoSynth synth{8192};
  std::uint32_t t = 0;
  Rig() { synth.set_rates(1789773.0, 48000.0); }
  void write(int reg, std::uint8_t v) { pokey.write(reg, v, synth, t % 20000); }
  void tick(int n = 1) {
    for (int i = 0; i < n; ++i) {
      pokey.tick(synth, t % 20000);
      ++t;
      if (t % 20000 == 0) {
        (void)synth.end_frame(20000);
      }
    }
  }
  // cycles until the IRQ line asserts (or -1)
  int until_irq(int limit) {
    for (int i = 1; i <= limit; ++i) {
      tick();
      if (pokey.irq()) {
        return i;
      }
    }
    return -1;
  }
  void ack(std::uint8_t bits) {
    write(0x0E, 0);
    write(0x0E, bits);
  }
};

}  // namespace

TEST_CASE("POKEY: timer periods at 1.79 MHz, 64 kHz and linked", "[pokey]") {
  SECTION("timer 1 at 1.79 MHz: AUDF+4 cycles") {
    Rig r;
    r.write(0x0F, 0x03);
    r.write(0x08, 0x40);
    r.write(0x00, 10);
    r.write(0x0E, 0x01);
    r.tick(50);
    r.ack(0x01);
    r.write(0x09, 0);
    // (STIMER's reset three cycles on, and its first period a cycle longer: IRQST read 18 cycles after the write,
    // Acid800's timer timing)
    CHECK(r.until_irq(100) == 18);
    r.ack(0x01);
    CHECK(r.until_irq(100) == 14);
  }
  SECTION("timer 1 at 64 kHz: (AUDF+1)*28 cycles") {
    Rig r;
    r.write(0x0F, 0x03);
    r.write(0x08, 0x00);
    r.write(0x00, 3);
    r.write(0x0E, 0x01);
    (void)r.until_irq(1000);
    r.ack(0x01);
    CHECK(r.until_irq(1000) == 4 * 28);
  }
  SECTION("timers 1+2 linked at 1.79 MHz: N+7 cycles") {
    Rig r;
    r.write(0x0F, 0x03);
    r.write(0x08, 0x50);
    r.write(0x00, 0x10);
    r.write(0x02, 0x01);
    r.write(0x0E, 0x02);
    r.write(0x09, 0);
    (void)r.until_irq(1000);
    r.ack(0x02);
    CHECK(r.until_irq(1000) == 0x110 + 7);
  }
}

TEST_CASE("POKEY: RANDOM after initialization mode, and its 9-bit sequence", "[pokey]") {
  Rig r;
  r.write(0x08, 0x80);  // 9-bit
  r.write(0x0F, 0x00);
  r.tick(20);
  CHECK(r.pokey.peek(0x0A) == 0xFF);  // (locked in initialization mode)
  r.write(0x0F, 0x03);
  r.tick(4);  // STA SKCTL then LDA RANDOM: the read four cycles on
  CHECK(r.pokey.peek(0x0A) == 0x1F);
  // sampled every line (WSYNC; LDA RANDOM), the sequence includes 00 DF EE 16 B9
  std::vector<std::uint8_t> v;
  for (int i = 0; i < 1100; ++i) {
    r.tick(114);
    v.push_back(r.pokey.peek(0x0A));
  }
  bool found = false;
  for (std::size_t i = 0; i + 5 <= v.size(); ++i) {
    if (v[i] == 0x00 && v[i + 1] == 0xDF && v[i + 2] == 0xEE && v[i + 3] == 0x16 && v[i + 4] == 0xB9) {
      found = true;
    }
  }
  CHECK(found);
}

TEST_CASE("POKEY: the keyboard scan debounces a key and latches Shift", "[pokey]") {
  Rig r;
  r.write(0x0F, 0x03);
  r.write(0x0E, 0x40);
  r.pokey.set_keys(1ull << 0x3F);  // A
  r.pokey.set_shift(true);
  CHECK(r.until_irq(64 * 114 * 3) > 0);
  CHECK(r.pokey.peek(0x09) == (0x3F | 0x40));
  CHECK((r.pokey.peek(0x0F) & 0x04) == 0);  // held
  CHECK((r.pokey.peek(0x0F) & 0x08) == 0);  // shift
  r.pokey.set_keys(0);
  r.pokey.set_shift(false);
  r.tick(64 * 114 * 3);
  CHECK((r.pokey.peek(0x0F) & 0x04) != 0);  // released
  // two keys at once never register (the debounce's second pass finds the other)
  r.ack(0x40);
  r.pokey.set_keys((1ull << 0x3F) | (1ull << 0x15));
  CHECK(r.until_irq(64 * 114 * 3) == -1);
}

TEST_CASE("POKEY: the pot scan counts to each pot's position", "[pokey]") {
  Rig r;
  r.write(0x0F, 0x03);
  r.pokey.set_pot(0, 100);
  r.pokey.set_pot(1, 5);
  r.write(0x0B, 0);
  CHECK(r.pokey.peek(0x08) == 0xFF);
  r.tick(230 * 114);
  CHECK(r.pokey.peek(0x00) == 100);
  CHECK(r.pokey.peek(0x01) == 5);
  CHECK(r.pokey.peek(0x02) == 228);
  CHECK(r.pokey.peek(0x08) == 0x00);
}

TEST_CASE("POKEY: the serial port sends and receives a byte at 19200 baud", "[pokey]") {
  Rig r;
  r.write(0x0F, 0x23);   // timer 4 clocks the output
  r.write(0x08, 0x28);   // timers 3+4 linked at 1.79 MHz
  r.write(0x04, 0x28);
  r.write(0x06, 0x00);
  r.write(0x0E, 0x18);
  r.write(0x0D, 0x55);
  std::uint8_t sent = 0;
  int cycles = 0;
  while (!r.pokey.take_sent_byte(sent) && cycles < 5000) {
    r.tick();
    ++cycles;
  }
  CHECK(sent == 0x55);
  CHECK(cycles < 1200);  // ten bits of 94 cycles, after up to a bit's wait to load
  // receive: asynchronous mode, a byte on the input line at the same rate
  r.write(0x0F, 0x13);
  r.write(0x0E, 0x20);
  const std::uint8_t byte = 0xA6;
  const auto level = [&](int bit) { return bit == 0 ? false : bit == 9 ? true : ((byte >> (bit - 1)) & 1) != 0; };
  for (int bit = 0; bit < 10; ++bit) {
    r.pokey.set_serial_in(level(bit));
    r.tick(94);
  }
  r.pokey.set_serial_in(true);
  r.tick(200);
  CHECK(r.pokey.peek(0x0D) == byte);
  CHECK((r.pokey.peek(0x0E) & 0x20) == 0);  // serial input ready (active low)
  CHECK((r.pokey.peek(0x0F) & 0x80) != 0);  // no framing error
}

TEST_CASE("POKEY: reset exposes the cold register state and no IRQ", "[pokey]") {
  Rig r;
  CHECK(r.pokey.peek(0x08) == 0x00);
  CHECK(r.pokey.peek(0x09) == 0xFF);
  CHECK(r.pokey.peek(0x0A) == 0xFF);
  CHECK(r.pokey.peek(0x0D) == 0xFF);
  CHECK(r.pokey.peek(0x0E) == 0xF7);
  CHECK(r.pokey.peek(0x0F) == 0xFF);
  CHECK_FALSE(r.pokey.irq());
}

TEST_CASE("POKEY: a timer IRQ is active until that IRQ bit is acknowledged", "[pokey]") {
  Rig r;
  r.write(0x0F, 0x03);
  r.write(0x08, 0x00);
  r.write(0x00, 3);
  r.write(0x0E, 0x01);
  (void)r.until_irq(1000);
  // In IRQST, the timer 1 bit is active-low in IRQEN/IRQST's status read.
  CHECK((r.pokey.peek(0x0E) & 0x01) == 0);
  r.write(0x0E, 0);
  r.write(0x0E, 0x01);
  CHECK((r.pokey.peek(0x0E) & 0x01) != 0);
  CHECK_FALSE(r.pokey.irq());
}

TEST_CASE("POKEY: fast pot mode counts one position on each cycle", "[pokey]") {
  Rig r;
  r.write(0x0F, 0x07);
  r.pokey.set_pot(0, 5);
  r.pokey.set_pot(1, 228);
  r.write(0x0B, 0);
  r.tick(5);
  CHECK(r.pokey.peek(0x00) == 5);
  r.tick(223);
  CHECK(r.pokey.peek(0x01) == 228);
  CHECK(r.pokey.peek(0x08) == 0);
}

TEST_CASE("POKEY: serial transmission continues alike after a savestate", "[pokey]") {
  auto make = [] {
    Rig r;
    r.write(0x0F, 0x23);
    r.write(0x08, 0x28);
    r.write(0x04, 0x28);
    r.write(0x06, 0);
    r.write(0x0E, 0x18);
    r.write(0x0D, 0x55);
    r.tick(300);
    return r;
  };
  Rig original = make();

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  original.pokey.sync_state(writer);
  writer.finish();

  Rig restored = make();
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  restored.pokey.sync_state(reader);
  reader.finish();

  std::uint8_t original_sent = 0;
  std::uint8_t restored_sent = 0;
  for (int i = 0; i < 1500; ++i) {
    original.tick();
    restored.tick();
  }
  (void)original.pokey.take_sent_byte(original_sent);
  (void)restored.pokey.take_sent_byte(restored_sent);
  CHECK(original_sent == 0x55);
  CHECK(restored_sent == original_sent);
}
