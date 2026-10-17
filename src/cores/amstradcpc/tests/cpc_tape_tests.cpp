// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcTapeTests: a CDT's pulses scaled from 3.5 MHz to the CPC's 4 MHz, the motor
// line (PPI port C bit 4) gating the signal and, with auto start/stop, driving the transport (which runs
// down for a tenth of a second), Turbo loading skipping a tape's leading silence but no other, and the
// firmware asking for the tape and starting the motor.

#include "cores/amstradcpc/tests/cpc_test_support.h"
#include "devices/storage/tape/formats/tape_formats.h"

using namespace cpc_test;
using cores::cpc::Model;

namespace {

constexpr int kPilot = 2168;

void add_data(std::vector<std::uint8_t>& t) {
  const std::vector<std::uint8_t> payload = {0x00, 0xDE, 0xAD, 0xBE, 0xEF, 0x11};
  t.insert(t.end(), {0x10, 0x00, 0x00, static_cast<std::uint8_t>(payload.size()), 0x00});
  t.insert(t.end(), payload.begin(), payload.end());
}
void add_pause(std::vector<std::uint8_t>& t, int ms) {
  t.insert(t.end(), {0x20, static_cast<std::uint8_t>(ms & 0xFF), static_cast<std::uint8_t>(ms >> 8)});
}
std::vector<std::uint8_t> cdt_header() { return {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1A, 0x01, 0x14}; }

std::vector<std::uint8_t> synthetic_cdt() {
  auto t = cdt_header();
  add_data(t);
  return t;
}
std::vector<std::uint8_t> cdt_with_pauses() {
  auto t = cdt_header();
  add_pause(t, 16674);  // the leading silence
  add_data(t);
  add_pause(t, 8095);   // a mid-tape pause, which is not dead time
  add_data(t);
  return t;
}

std::unique_ptr<cores::cpc::Machine> machine_with(bool auto_tape, bool turbo, const std::vector<std::uint8_t>& tape) {
  auto c = config_for(Model::Cpc464);
  c.auto_tape = auto_tape;
  c.turbo_tape = turbo;
  auto m = std::make_unique<cores::cpc::Machine>(std::move(c));
  m->deck.load(devices::read_tape(tape));
  return m;
}

// The motor through the PPI, as the firmware drives it.
void motor(cores::cpc::Machine& m, bool on) {
  m.write_port(0xF782, 0x82);  // port C output
  m.write_port(0xF600, on ? 0x10 : 0x00);
}

} // namespace

TEST_CASE("CPC tape: the signal is scaled to the CPC's clock", "[amstradcpc][tape]") {
  auto m = machine_with(false, false, synthetic_cdt());
  m->deck.play();
  std::vector<std::int64_t> edges;
  bool last = m->deck.ear_bit(0);
  for (std::int64_t c = 1; c < 60'000 && edges.size() < 12; ++c) {
    const bool now = m->deck.ear_bit(c);
    if (now != last) {
      edges.push_back(c);
    }
    last = now;
  }
  REQUIRE(edges.size() >= 6);
  const int expected = static_cast<int>(kPilot * 4'000'000.0 / 3'500'000.0);  // 2477
  for (std::size_t i = 1; i < edges.size(); ++i) {
    INFO("interval " << edges[i] - edges[i - 1]);
    CHECK(std::abs(static_cast<int>(edges[i] - edges[i - 1]) - expected) <= 2);
  }
}

TEST_CASE("CPC tape: the motor gates the signal", "[amstradcpc][tape]") {
  auto m = machine_with(false, false, synthetic_cdt());
  m->deck.play();
  motor(*m, false);
  bool any = false;
  for (int i = 0; i < 500; ++i) {
    m->cpu.TotalExecutedCycles += 37;
    any |= (m->read_port(0xF500) & 0x80) != 0;
  }
  CHECK_FALSE(any);
  motor(*m, true);
  for (int i = 0; i < 2000 && !any; ++i) {
    m->cpu.TotalExecutedCycles += 37;
    any |= (m->read_port(0xF500) & 0x80) != 0;
  }
  CHECK(any);
}

TEST_CASE("CPC tape: with auto start, the motor drives the transport, which runs down", "[amstradcpc][tape]") {
  auto m = machine_with(true, false, synthetic_cdt());
  CHECK_FALSE(m->deck.playing());
  motor(*m, true);
  CHECK(m->deck.playing());
  motor(*m, false);
  CHECK(m->deck.playing());  // still running down
  motor(*m, true);           // back on before it stopped: it never stopped
  CHECK(m->deck.playing());
  motor(*m, false);
  // the machine runs the deck down
  frames(*m, 10, false);
  CHECK_FALSE(m->deck.playing());

  auto off = machine_with(false, false, synthetic_cdt());
  motor(*off, true);
  CHECK_FALSE(off->deck.playing());  // auto start is off: the motor doesn't press Play
}

TEST_CASE("CPC tape: Turbo skips the leading silence only; Accurate plays it", "[amstradcpc][tape]") {
  using devices::TapeBlockType;
  auto turbo = machine_with(false, true, cdt_with_pauses());
  turbo->tape_play();
  const auto& blocks = turbo->deck.blocks();
  REQUIRE(turbo->deck.current_block() > 0);
  const auto landed = blocks[static_cast<std::size_t>(turbo->deck.current_block())].type;
  CHECK(landed != TapeBlockType::Pause);
  CHECK(landed != TapeBlockType::PauseOrStop);

  auto accurate = machine_with(false, false, cdt_with_pauses());
  accurate->tape_play();
  CHECK(accurate->deck.current_block() == 0);

  // a pause between data blocks is played in Turbo too
  auto mid = machine_with(false, true, cdt_with_pauses());
  int pause = -1;
  for (std::size_t i = 1; i < mid->deck.blocks().size(); ++i) {
    const auto t = mid->deck.blocks()[i].type;
    if (t == TapeBlockType::Pause || t == TapeBlockType::PauseOrStop) {
      pause = static_cast<int>(i);
      break;
    }
  }
  REQUIRE(pause > 0);
  mid->deck.set_current_block(pause);
  mid->tape_play();
  CHECK(mid->deck.current_block() == pause);
}

TEST_CASE("CPC tape: a machine with a tape keeps its frame length", "[amstradcpc][tape]") {
  auto m = machine_with(true, false, synthetic_cdt());
  frames(*m, 100, false);
  frames(*m, 1, false);
  CHECK(m->last_frame_cycles() > 78'000);
  CHECK(m->last_frame_cycles() < 82'000);
}

TEST_CASE("CPC tape: the firmware asks for the tape and starts the motor", "[amstradcpc][tape]") {
  auto s = boot("CPC464");
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t tape = 0;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "tape") {
      tape = i;
    }
  }
  s->insert_media(tape, synthetic_cdt(), "test.cdt");
  run(*s, 250);
  type(*s, "run\"");
  run(*s, 20);
  const auto os = read_file(firmware_dir() / "os464.rom");
  {
    const auto ram = ram_of(*s);
    INFO(screen_dump(ram, os));
    CHECK(screen_contains(ram, os, "Press PLAY then any key"));
  }
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK_FALSE(deck->playing());  // waiting for the key
  press(*s, {"Key SPACE"});
  bool played = false;
  for (int i = 0; i < 300 && !played; ++i) {
    run(*s, 1);
    played = deck->playing();
  }
  CHECK(played);
}
