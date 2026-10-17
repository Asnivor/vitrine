// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcPsgTests and CpcResetTests: the PSG reached through the PPI (its function
// lines, register 14 reading the keyboard, register numbers above 15), the frame's sample count, power-on
// RAM, and what a hard and a soft reset leave.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <algorithm>

using namespace cpc_test;
using cores::cpc::Model;

namespace {

// The PSG through the PPI: port A to the PSG's bus, port C's top bits its function (BDIR, BC1).
void ppi_mode(cores::cpc::Machine& m, bool port_a_input) { m.write_port(0xF700, port_a_input ? 0x92 : 0x82); }
void psg_function(cores::cpc::Machine& m, int f, int keyboard_line = 0) {
  m.write_port(0xF600, static_cast<std::uint8_t>((f << 6) | keyboard_line));
}
void psg_select(cores::cpc::Machine& m, int reg) {
  ppi_mode(m, false);
  m.write_port(0xF400, static_cast<std::uint8_t>(reg));
  psg_function(m, 3);
  psg_function(m, 0);
}
void psg_write(cores::cpc::Machine& m, int reg, int value) {
  psg_select(m, reg);
  m.write_port(0xF400, static_cast<std::uint8_t>(value));
  psg_function(m, 2);
  psg_function(m, 0);
}
int psg_read(cores::cpc::Machine& m, int reg, int keyboard_line = 0) {
  psg_select(m, reg);
  ppi_mode(m, true);
  psg_function(m, 1, keyboard_line);
  const int v = m.read_port(0xF400);
  psg_function(m, 0, keyboard_line);
  return v;
}

constexpr int kShiftRow = 2, kShiftBit = 5;

} // namespace

TEST_CASE("CPC PSG: register 14 reads the selected keyboard row", "[amstradcpc][psg]") {
  auto m = make_machine(Model::Cpc6128);
  CHECK(psg_read(*m, 14, kShiftRow) == 0xFF);  // the matrix is active low
  m->key_status[kShiftRow * 8 + kShiftBit] = true;
  CHECK(psg_read(*m, 14, kShiftRow) == (0xFF & ~(1 << kShiftBit)));
  CHECK(psg_read(*m, 14, kShiftRow + 1) == 0xFF);  // another row is unaffected
  m->key_status[kShiftRow * 8 + kShiftBit] = false;
  CHECK(psg_read(*m, 14, kShiftRow) == 0xFF);
}

TEST_CASE("CPC PSG: the function lines gate access, and registers above 15 select nothing", "[amstradcpc][psg]") {
  auto m = make_machine(Model::Cpc6128);
  psg_select(*m, 7);
  CHECK(m->ay.selected_register() == 7);
  m->write_port(0xF400, 2);  // inactive: no change
  CHECK(m->ay.selected_register() == 7);
  ppi_mode(*m, true);
  psg_function(*m, 0);
  CHECK(m->read_port(0xF400) == 0xFF);  // nobody drives the bus

  psg_write(*m, 8, 0x0A);
  psg_write(*m, 0x18, 0x03);  // would be register 8 if the select were four bits
  CHECK(psg_read(*m, 0x18) == 0xFF);
  CHECK(psg_read(*m, 8) == 0x0A);
}

TEST_CASE("CPC PSG: a frame's sound is a field's worth of samples", "[amstradcpc][psg]") {
  auto s = boot();
  run(*s, 250);
  type(*s, "sound 1,200,10000,15");
  for (int f = 0; f < 12; ++f) {
    run(*s, 1);
    const auto n = s->core().audio().frames();
    INFO("frame " << f << ": " << n);
    CHECK((n == 958 || n == 959));  // 79,872 T-states at 4 MHz is 958.46 samples at 48 kHz
  }
  // and the tone is heard
  const auto a = s->core().audio().samples;
  CHECK(std::any_of(a.begin(), a.end(), [](std::int16_t v) { return v > 1000 || v < -1000; }));
}

TEST_CASE("CPC reset: power-on RAM holds the DRAM pattern, the same every boot", "[amstradcpc][reset]") {
  auto a = make_machine(Model::Cpc6128);
  auto b = make_machine(Model::Cpc6128);
  frames(*a, 50, false);
  frames(*b, 50, false);
  const auto* ram = a->ram_.data() + 4 * 0x4000;  // RAM4, which the firmware doesn't touch
  const auto one_bit = [](unsigned v) { return v == 0 || (v & (v - 1)) == 0; };
  bool ok_zero = true, ok_ff = true, flipped = false;
  for (int i = 0; i < 0x80; ++i) {
    ok_zero &= one_bit(ram[i]);
    ok_ff &= one_bit(static_cast<std::uint8_t>(~ram[0x80 + i]));
  }
  for (int i = 0; i < 0x4000; ++i) {
    flipped |= ram[i] != 0 && ram[i] != 0xFF;
  }
  CHECK(ok_zero);
  CHECK(ok_ff);
  CHECK(flipped);
  CHECK(std::equal(ram, ram + 0x4000, b->ram_.data() + 4 * 0x4000));
}

TEST_CASE("CPC reset: zeroed power-on RAM is zero", "[amstradcpc][reset]") {
  auto c = config_for(Model::Cpc6128);
  c.power_on_zeroed = true;
  cores::cpc::Machine m(std::move(c));
  frames(m, 50, false);
  CHECK(std::all_of(m.ram_.begin() + 4 * 0x4000, m.ram_.begin() + 5 * 0x4000, [](std::uint8_t v) { return v == 0; }));
}

TEST_CASE("CPC reset: a hard reset restores the power-on pattern and is a cold boot", "[amstradcpc][reset]") {
  auto m = make_machine(Model::Cpc6128);
  const std::vector<std::uint8_t> fresh(m->ram_.begin() + 4 * 0x4000, m->ram_.begin() + 5 * 0x4000);
  std::fill(m->ram_.begin() + 4 * 0x4000, m->ram_.begin() + 5 * 0x4000, 0x55);
  m->hard_reset();
  CHECK(std::equal(fresh.begin(), fresh.end(), m->ram_.begin() + 4 * 0x4000));

  // after a hard reset, the machine runs as a fresh one does
  auto reused = boot();
  run(*reused, 120);
  press(*reused, {"Power"}, 1, 0);
  auto fresh_session = boot();
  run(*fresh_session, 1);
  run(*reused, 120);
  run(*fresh_session, 120);
  CHECK(reused->core().video().width == fresh_session->core().video().width);
  const auto va = reused->core().video(), vb = fresh_session->core().video();
  CHECK(std::equal(va.pixels, va.pixels + va.width * va.height, vb.pixels));
}

TEST_CASE("CPC reset: a soft reset leaves a working machine with both ROMs paged in", "[amstradcpc][reset]") {
  auto m = make_machine(Model::Cpc6128);
  frames(*m, 120, false);
  const auto os = read_file(firmware_dir() / "os6128.rom");
  m->ram_[0x1000] = static_cast<std::uint8_t>(~os[0x1000]);
  m->ram_[0xC000] = static_cast<std::uint8_t>(~read_file(firmware_dir() / "basic11.rom")[0]);
  m->write_port(0x7F00, 0x8C);  // both ROMs out: RAM shows
  CHECK(m->peek(0x1000) == m->ram_[0x1000]);
  CHECK(m->peek(0xC000) == m->ram_[0xC000]);
  m->soft_reset();
  CHECK(m->peek(0x1000) == os[0x1000]);  // both ROMs back in
  CHECK(m->peek(0xC000) == read_file(firmware_dir() / "basic11.rom")[0]);
  frames(*m, 120);
  for (int i = 0; i < 4; ++i) {
    frames(*m, 1);
    CHECK(m->ga.interrupts_last_frame == 6);
  }
  const auto& pic = m->monitor.picture();
  CHECK(std::any_of(pic.begin(), pic.end(), [&](std::uint32_t p) { return p != pic.front(); }));
}
