// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/dave/dave.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Dave;
using vitrine::devices::StereoSynth;

namespace {
void run(Dave& d, int cycles) {
  std::uint32_t now = 0;
  while (cycles > 0) {
    const int step = cycles < 1000 ? cycles : 1000;
    now += static_cast<std::uint32_t>(step);
    d.tick(step, now);
    cycles -= step;
  }
}

// One 250 kHz sound tick.
void step(Dave& d, std::uint32_t& now) {
  now += 16;
  d.tick(16, now);
}

// A reference maximal-length polynomial counter using the documentation's shift-left convention: the new
// bit 0 is the XOR of the two taps and is the counter's output. Seeded with all ones like Dave.
struct Polynomial {
  std::uint32_t state;
  int bits, tap_a, tap_b;
  Polynomial(int bits, int tap_a, int tap_b, std::uint32_t seed = 0)
      : state(seed != 0 ? seed : (1u << bits) - 1), bits(bits), tap_a(tap_a), tap_b(tap_b) {}
  void clock() {
    const std::uint32_t mask = (1u << bits) - 1;
    const std::uint32_t feedback = ((state >> tap_a) ^ (state >> tap_b)) & 1u;
    state = ((state << 1) & mask) | feedback;
    if (state == 0) {
      state = mask;
    }
  }
  [[nodiscard]] int out() const { return static_cast<int>(state & 1u); }
};

std::uint32_t advance(std::uint32_t seed, int bits, int tap_a, int tap_b, int clocks) {
  Polynomial p(bits, tap_a, tap_b, seed);
  for (int i = 0; i < clocks; ++i) {
    p.clock();
  }
  return p.state;
}
} // namespace

TEST_CASE("Dave: the four segments map 16 KB pages of the 4 MB space, and read back", "[dave]") {
  Dave d;
  d.configure(128 * 1024);  // pages F8-FF
  d.write_port(0xB3, 0xFC);
  d.write(0xC000, 0x5A);
  CHECK(d.read_physical(0xFC * 0x4000u) == 0x5A);
  CHECK(d.read_port(0xB3) == 0xFC);
  d.write_port(0xB1, 0x10);  // no RAM there
  d.write(0x4000, 0x11);
  CHECK(d.read(0x4000) == 0xFF);
  CHECK(d.wait_states(0xC000) > 0);  // a video page
}

TEST_CASE("Dave: the keyboard row is B5's low four bits", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.set_key(3, 5, true);
  d.write_port(0xB5, 0x43);  // row 3, and a tape remote bit that must not change the row
  CHECK(d.read_port(0xB5) == static_cast<std::uint8_t>(~0x20));
  d.write_port(0xB5, 0x02);
  CHECK(d.read_port(0xB5) == 0xFF);
  d.write_port(0xB5, 0x0C);  // no row 12
  CHECK(d.read_port(0xB5) == 0xFF);
}

TEST_CASE("Dave: a joystick's switches are bit 0 of B6, one for each row", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.set_joystick(1, true);  // the first joystick's up
  d.set_joystick(5, true);  // the second's fire
  for (int row = 0; row < 16; ++row) {
    d.write_port(0xB5, static_cast<std::uint8_t>(row));
    INFO(row);
    CHECK(d.read_port(0xB6) == (row == 1 || row == 5 ? 0x06 : 0x07));
  }
}

TEST_CASE("Dave: interrupts latch on rising edges, raise /INT only when enabled, and clear when acknowledged",
          "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA7, 0x20);  // the selectable source: 50 Hz
  run(d, 80'000);            // a rising edge each 20 ms
  CHECK((d.interrupt_status() & Dave::kSelLatch) != 0);
  CHECK_FALSE(d.irq());  // not enabled
  d.write_port(0xB4, 0x01);  // enable it
  CHECK(d.irq());
  d.write_port(0xB4, 0x03);  // acknowledge (and keep it enabled)
  CHECK((d.interrupt_status() & Dave::kSelLatch) == 0);
  CHECK_FALSE(d.irq());
  // 1 Hz: its level flips each half second, latching as it rises
  d.write_port(0xB4, 0x04 | 0x02);
  run(d, 2'000'000);
  CHECK((d.interrupt_status() & Dave::k1HzLatch) != 0);
  CHECK(d.irq());
  // INT1 (Nick's VINT) latches on its rising edge only
  d.write_port(0xB4, 0x10 | 0x0A);
  d.set_int1(true);
  CHECK((d.interrupt_status() & Dave::kInt1Latch) != 0);
  d.write_port(0xB4, 0x10 | 0x20);  // acknowledge while VINT is still high
  d.set_int1(true);
  CHECK((d.interrupt_status() & Dave::kInt1Latch) == 0);  // no new edge
  CHECK((d.interrupt_status() & Dave::kInt1Level) != 0);
}

TEST_CASE("Dave: the 1 kHz source and a tone channel's edges clock the selectable interrupt", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA7, 0x00);  // 1 kHz
  int latches = 0;
  d.write_port(0xB4, 0x01);
  for (int ms = 0; ms < 10; ++ms) {
    run(d, 4000);
    if (d.irq()) {
      ++latches;
      d.write_port(0xB4, 0x03);
    }
  }
  CHECK(latches == 10);
  // tone 0 at 250 kHz / 125: an overflow every 500 us toggles B4 bit 0 and sets bit 1 on every overflow
  d.write_port(0xA0, 124);
  d.write_port(0xA1, 0);
  d.write_port(0xA7, 0x40);  // tone 0
  latches = 0;
  for (int ms = 0; ms < 10; ++ms) {
    run(d, 4000);
    if (d.irq()) {
      ++latches;
      d.write_port(0xB4, 0x03);
    }
  }
  CHECK(latches >= 9);
  CHECK(latches <= 11);
  // the latch also sets on the falling edge of bit 0 (the next overflow), not only a rising one
  d.write_port(0xB4, 0x03);
  run(d, 2100);
  CHECK(d.irq());  // the first overflow after clearing: bit 0 rises
  d.write_port(0xB4, 0x03);
  run(d, 2000);
  CHECK(d.irq());  // the next overflow: bit 0 falls and still latches
}

TEST_CASE("Dave: a tone reaches the stereo synth", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  StereoSynth synth;
  synth.set_rates(Dave::kCpuHz, 48000);
  d.attach(&synth);
  d.write_port(0xA0, 100);
  d.write_port(0xA8, 40);  // tone 0, left
  run(d, 79'872);
  const auto heard = synth.end_frame(79'872);
  bool any = false;
  for (std::size_t i = 0; i < heard.size(); i += 2) {
    any = any || heard[i] != 0;
  }
  CHECK(any);
}

TEST_CASE("Dave: the tone distortion samples the selected polynomial counter", "[dave]") {
  // Each distortion setting makes the tone's output the polynomial counter's current bit at every
  // counter overflow. The counter itself runs at 250 kHz whatever the tone's period, so the sampled
  // pattern is the counter sequence at the tone period's stride.
  const auto check = [](int distortion, int bits, int tap_a, int tap_b, int period, int ticks) {
    Dave d;
    d.configure(64 * 1024);
    const auto value = static_cast<std::uint16_t>(period - 1);
    d.write_port(0xA0, static_cast<std::uint8_t>(value & 0xFF));
    d.write_port(0xA1, static_cast<std::uint8_t>((distortion << 4) | (value >> 8)));
    Polynomial counter(bits, tap_a, tap_b);
    std::uint32_t now = 0;
    int count = 0, expected = 0;
    for (int t = 0; t < ticks; ++t) {
      counter.clock();
      if (++count >= period) {
        count = 0;
        expected = counter.out();
      }
      step(d, now);
      REQUIRE(d.tone_output(0) == expected);
    }
  };
  check(1, 4, 3, 2, 14, 200);  // 4-bit
  check(2, 5, 4, 2, 17, 200);  // 5-bit
  check(3, 7, 6, 5, 19, 400);  // 7-bit
}

TEST_CASE("Dave: a tone period that is a multiple of a polynomial counter's length samples one value", "[dave]") {
  // The counter's length is 2^n - 1; a tone period of exactly that many ticks always samples the same
  // state, so the channel is silent (the community notes make this the test for a running counter).
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA0, 14);  // period 15
  d.write_port(0xA1, 0x10);
  std::uint32_t now = 0;
  int previous = d.tone_output(0), transitions = 0;
  for (int t = 0; t < 200; ++t) {
    step(d, now);
    if (d.tone_output(0) != previous) {
      ++transitions;
      previous = d.tone_output(0);
    }
  }
  CHECK(transitions <= 1);
}

TEST_CASE("Dave: the swap exchanges the 7-bit and variable polynomial counters", "[dave]") {
  // With no swap the tones' 7-bit distortion uses the fixed 7-bit counter and the noise uses the
  // variable one. With the swap the tones use the variable (here 9-bit) counter, whose period is 511:
  // sampling it every 511 ticks gives one value, while the 7-bit counter's 127-tick period does not.
  const auto transitions = [](bool swapped) {
    Dave d;
    d.configure(64 * 1024);
    d.write_port(0xA6, static_cast<std::uint8_t>(swapped ? (0x10 | 0x0C) : 0x0C));  // 9-bit length
    d.write_port(0xA0, 0xFE);  // period 511
    d.write_port(0xA1, static_cast<std::uint8_t>(0x30 | 0x01));  // 7-bit selection, high period bits
    std::uint32_t now = 0;
    int previous = d.tone_output(0), count = 0;
    for (int t = 0; t < 25'000; ++t) {
      step(d, now);
      if (d.tone_output(0) != previous) {
        ++count;
        previous = d.tone_output(0);
      }
    }
    return count;
  };
  CHECK(transitions(true) <= 1);
  CHECK(transitions(false) > 5);
}

TEST_CASE("Dave: the tone high-pass filter clears on the controlling channel's falling edge", "[dave]") {
  // Tone 0 uses tone 1 as its high-pass clock. A slow tone 0 toggles rarely; a fast tone 1 then clears
  // it on every falling edge, so it is low most of the time. Without the filter it holds its state.
  const auto high_ticks = [](bool hpf) {
    Dave d;
    d.configure(64 * 1024);
    d.write_port(0xA0, 50);  // tone 0: period 51
    d.write_port(0xA1, static_cast<std::uint8_t>(hpf ? 0x40 : 0x00));
    d.write_port(0xA2, 1);  // tone 1: period 2, the filter's clock
    std::uint32_t now = 0;
    int high = 0;
    for (int t = 0; t < 600; ++t) {
      step(d, now);
      high += d.tone_output(0);
    }
    return high;
  };
  const int without = high_ticks(false);
  const int with = high_ticks(true);
  CHECK(without > 200);
  CHECK(with * 3 < without);
}

TEST_CASE("Dave: the tone ring modulator XNORs with the channel it names", "[dave]") {
  // Tone 0 (4-bit distortion, a period 15 that samples one value, 1) rings with tone 2. Its output then
  // follows tone 2's previous level: XNOR(1, x) = x, so a low tone 2 inverts the constant high.
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA0, 14);  // tone 0: period 15, samples 1
  d.write_port(0xA1, 0x90);  // 4-bit distortion and ring modulation with tone 2
  d.write_port(0xA4, 10);  // tone 2: period 11, pure
  std::uint32_t now = 0;
  int previous_tone2 = d.tone_output(2), previous_seen = previous_tone2, toggles = 0;
  bool saw_low = false;
  for (int t = 1; t <= 200; ++t) {
    step(d, now);
    const int tone2 = d.tone_output(2);
    if (tone2 != previous_seen) {
      ++toggles;
      previous_seen = tone2;
    }
    if (t >= 16) {
      CHECK(d.tone_output(0) == previous_tone2);
      if (tone2 == 0) {
        saw_low = true;
      }
    }
    previous_tone2 = tone2;
  }
  CHECK(toggles > 0);
  CHECK(saw_low);
}

TEST_CASE("Dave: the noise polynomial lengths repeat at 2^n - 1", "[dave]") {
  // The noise counter is clocked at 31.25 kHz (every eighth sound tick). Its state must return to its
  // starting value after exactly 2^n - 1 clocks and not before.
  const auto check = [](int length_code, int bits) {
    Dave d;
    d.configure(64 * 1024);
    d.write_port(0xA6, static_cast<std::uint8_t>(length_code << 2));
    std::uint32_t now = 0;
    now += 128;
    d.tick(128, now);  // settle the selected length
    const std::uint32_t start = d.noise_polynomial();
    const std::uint32_t period = (1u << bits) - 1;
    bool early = false, saw_zero = false, saw_one = false;
    for (std::uint32_t k = 1; k <= period; ++k) {
      now += 128;
      d.tick(128, now);
      const std::uint32_t state = d.noise_polynomial();
      if (state == start && k != period) {
        early = true;
      }
      (state & 1u) != 0 ? saw_one = true : saw_zero = true;
    }
    CHECK_FALSE(early);
    CHECK(d.noise_polynomial() == start);
    CHECK(saw_zero);
    CHECK(saw_one);
  };
  check(3, 9);
  check(2, 11);
  check(1, 15);
  check(0, 17);
}

TEST_CASE("Dave: the noise clock can be a tone channel", "[dave]") {
  // The 31.25 kHz source clocks the counter every eighth tick; tone 0 at period 2 clocks it on each of
  // its falling edges instead (three times in sixteen ticks in this model's registered timing).
  const auto state_after = [](int source) {
    Dave d;
    d.configure(64 * 1024);
    d.write_port(0xA0, 1);  // tone 0: period 2
    d.write_port(0xA1, 0);
    d.write_port(0xA6, static_cast<std::uint8_t>(0x0C | source));  // 9-bit
    std::uint32_t now = 0;
    for (int t = 0; t < 16; ++t) {
      step(d, now);
    }
    return d.noise_polynomial();
  };
  const std::uint32_t start = 0x1FFFF;  // the 17-bit reset seed, masked to 9 bits on the first clock
  CHECK(state_after(0) == advance(start, 9, 8, 4, 2));
  CHECK(state_after(1) == advance(start, 9, 8, 4, 3));
}

TEST_CASE("Dave: the noise low-pass filter samples on tone 2's falling edge", "[dave]") {
  // With the low-pass filter on, the counter still runs but its output is only re-sampled on tone 2's
  // falling edges. Holding tone 2 low freezes the output while the counter advances.
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA6, 0x0C | 0x20);  // 9-bit, 31.25 kHz, low-pass on
  d.write_port(0xA7, 0x04);         // tone 2 held in sync
  std::uint32_t now = 0;
  const std::uint32_t start = d.noise_polynomial();
  for (int i = 0; i < 8; ++i) {
    now += 128;
    d.tick(128, now);
  }
  CHECK(d.noise_polynomial() != start);  // the counter ran
  CHECK(d.noise_output() == 0);          // but the output was never sampled
  // Without the filter the same counter reaches the output.
  d.write_port(0xA6, 0x0C);
  bool saw_one = false;
  for (int i = 0; i < 40; ++i) {
    now += 128;
    d.tick(128, now);
    saw_one = saw_one || d.noise_output() == 1;
  }
  CHECK(saw_one);
}

TEST_CASE("Dave: the noise high-pass filter clears on tone 0's falling edge", "[dave]") {
  // Sample the held counter's 1 through the low-pass filter on tone 2, then freeze it. Tone 0's falling
  // edge clears the noise output until the next sample.
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA6, 0x0C | 0x02 | 0x20);  // 9-bit, clocked by tone 1 (held), low-pass on
  d.write_port(0xA7, 0x02);                 // tone 1 in sync: the counter and its output stay put
  d.write_port(0xA4, 1);                    // tone 2: period 2, resamples the held 1
  std::uint32_t now = 0;
  bool sampled = false;
  for (int t = 0; t < 32; ++t) {
    step(d, now);
    sampled = sampled || d.noise_output() == 1;
  }
  REQUIRE(sampled);
  // Stop the sampling (sync tone 2) and switch to the high-pass filter; tone 0 starts held low.
  d.write_port(0xA0, 1);  // tone 0: period 2
  d.write_port(0xA7, 0x07);                     // sync tones 0, 1 and 2
  d.write_port(0xA6, 0x0C | 0x02 | 0x40);       // high-pass on, low-pass off
  CHECK(d.noise_output() == 1);
  d.write_port(0xA7, 0x06);  // release tone 0
  bool cleared = false;
  for (int t = 0; t < 16; ++t) {
    step(d, now);
    cleared = cleared || d.noise_output() == 0;
  }
  CHECK(cleared);
}

TEST_CASE("Dave: the noise ring modulator XNORs with tone 1", "[dave]") {
  // A held noise bit of 1 XNOR tone 1's level is just tone 1's previous level: a low tone 1 inverts it.
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA6, 0x0C | 0x02 | 0x20);  // 9-bit, clocked by tone 1, low-pass on
  d.write_port(0xA7, 0x02);                 // tone 1 in sync
  d.write_port(0xA4, 1);                    // tone 2: period 2, samples the held 1
  std::uint32_t now = 0;
  bool sampled = false;
  for (int t = 0; t < 16; ++t) {
    step(d, now);
    sampled = sampled || d.noise_output() == 1;
  }
  REQUIRE(sampled);
  // Keep the low-pass (so the value is held, tone 2 stays in sync) and add the ring modulator.
  d.write_port(0xA7, 0x02 | 0x04);              // sync tones 1 and 2
  d.write_port(0xA2, 10);                       // tone 1: period 11
  d.write_port(0xA6, 0x0C | 0x02 | 0x20 | 0x80);  // ring modulation with tone 1
  d.write_port(0xA7, 0x04);                     // release tone 1 (tone 2 still in sync)
  int previous_tone1 = d.tone_output(1), seen = previous_tone1, toggles = 0;
  bool saw_low = false;
  for (int t = 1; t <= 100; ++t) {
    step(d, now);
    const int tone1 = d.tone_output(1);
    if (tone1 != seen) {
      ++toggles;
      seen = tone1;
    }
    CHECK(d.noise_output() == previous_tone1);
    if (tone1 == 0) {
      saw_low = true;
    }
    previous_tone1 = tone1;
  }
  CHECK(toggles > 0);
  CHECK(saw_low);
}
