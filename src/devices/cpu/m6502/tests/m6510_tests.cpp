// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 6510's I/O port (the C64's wiring: pull-ups, the motor's pull-down, bit 3 keeping its level, bits
// 6 and 7 fading), and the 6502's SO pin (the 1541's byte ready) setting V.

#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6510_port.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace vitrine::devices;

TEST_CASE("M6510Port: inputs pulled up and down, outputs driven, the machine's view", "[m6502][m6510]") {
  M6510Port p;
  p.power_on();
  CHECK(p.read(0, 0) == 0x00);
  // all inputs: bits 0-2 and 4 pulled up, 5 pulled down, 3 and 6-7 never driven
  CHECK(p.read(1, 0) == 0x17);
  CHECK(p.outputs() == 0x17);  // LORAM, HIRAM, CHAREN high: BASIC, KERNAL, I/O
  // the KERNAL's setup: DDR &2F, data &37
  p.write(0, 0x2F, 10);
  p.write(1, 0x37, 11);
  CHECK(p.read(0, 12) == 0x2F);
  CHECK(p.read(1, 12) == 0x37);
  CHECK((p.outputs() & 0x07) == 0x07);
  // the cassette sense (bit 4, an input) goes low while PLAY is down
  p.set_input_low(0x10, true);
  CHECK((p.read(1, 13) & 0x10) == 0);
  p.set_input_low(0x10, false);
  CHECK((p.read(1, 13) & 0x10) != 0);
  // LORAM low: the machine sees it
  p.write(1, 0x36, 14);
  CHECK((p.outputs() & 0x01) == 0);
}

TEST_CASE("M6510Port: bit 3 keeps its level as an input; bits 6 and 7 fade", "[m6502][m6510]") {
  M6510Port p;
  p.power_on();
  p.write(0, 0xC8, 0);  // bits 3, 6, 7 outputs
  p.write(1, 0xC8, 1);  // driven high
  p.write(0, 0x00, 100);  // all inputs again
  CHECK((p.read(1, 200) & 0x08) != 0);      // bit 3: still charged
  CHECK((p.read(1, 200) & 0xC0) == 0xC0);   // 6 and 7: not yet faded
  CHECK((p.read(1, 100 + 349'999) & 0xC0) == 0xC0);
  CHECK((p.read(1, 100 + 350'000) & 0xC0) == 0x00);  // faded
  CHECK((p.read(1, 100 + 350'000) & 0x08) != 0);
  // driven low, they read 0 at once
  p.write(0, 0xC0, 500'000);
  p.write(1, 0x00, 500'001);
  p.write(0, 0x00, 500'002);
  CHECK((p.read(1, 500'003) & 0xC0) == 0);
}

namespace {

struct Ram {
  std::array<std::uint8_t, 0x10000> mem{};
  std::uint8_t read(std::uint16_t a) { return mem[a]; }
  void write(std::uint16_t a, std::uint8_t v) { mem[a] = v; }
};

} // namespace

TEST_CASE("M6502: the SO pin's falling edge sets V (a BVC loop ends)", "[m6502]") {
  Ram ram;
  // &0200: CLV ; loop: BVC loop ; STA &10 ; JMP *
  const std::uint8_t code[] = {0xB8, 0x50, 0xFE, 0x85, 0x10, 0x4C, 0x05, 0x02};
  std::copy(std::begin(code), std::end(code), ram.mem.begin() + 0x200);
  ram.mem[0xFFFC] = 0x00;
  ram.mem[0xFFFD] = 0x02;
  M6502<Ram> cpu(ram, M6502Variant::Nmos6502);
  for (int i = 0; i < 200; ++i) {
    cpu.tick();
  }
  CHECK(cpu.PC >= 0x201);
  CHECK(cpu.PC <= 0x203);  // looping on BVC
  CHECK((cpu.P & 0x40) == 0);
  cpu.set_so(true);
  cpu.set_so(false);  // the falling edge
  CHECK((cpu.P & 0x40) != 0);
  for (int i = 0; i < 20; ++i) {
    cpu.tick();
  }
  CHECK(cpu.PC >= 0x205);  // out of the loop
  // a level held low sets it only once
  cpu.P = static_cast<std::uint8_t>(cpu.P & ~0x40);
  cpu.set_so(false);
  CHECK((cpu.P & 0x40) == 0);
}
