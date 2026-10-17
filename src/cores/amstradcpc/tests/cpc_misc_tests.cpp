// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcRoudoudouTests, CpcWavTapeTests and Cpc664Tests (local media, not in the
// repository): Roudoudou's split-screen and sprite cartridges against their photographs, a recorded (WAV)
// tape loading through the firmware, and the 664's banner and catalogue.

#include "cores/amstradcpc/media.h"
#include "cores/amstradcpc/tests/cpc_test_support.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <cstring>
#include <random>

using namespace cpc_test;
using cores::cpc::Model;

namespace {

std::optional<std::unique_ptr<cores::cpc::Machine>> roudoudou(const std::string& name, int n) {
  const auto path = local_dir() / "amstradcpc" / "testmedia" / "plus_tests" / "roudoudou" / name;
  if (!std::filesystem::exists(path)) {
    return std::nullopt;
  }
  auto m = std::make_unique<cores::cpc::Machine>(config_for(Model::Cpc6128Plus));
  m->insert_cartridge(cores::cpc::read_cartridge(read_file(path)));
  m->hard_reset();
  frames(*m, n);
  return m;
}

bool is_red(std::uint32_t c) { return ((c >> 16) & 0xFF) > 200 && ((c >> 8) & 0xFF) < 80 && (c & 0xFF) < 80; }

std::vector<int> red_run_lengths(const cores::cpc::Machine& m, int y, int after) {
  const auto& px = m.monitor.picture();
  const int w = m.monitor.width();
  std::vector<int> out;
  for (int x = 0; x < w; ++x) {
    if (!is_red(px[static_cast<std::size_t>(y * w + x)])) {
      continue;
    }
    const int start = x;
    while (x < w && is_red(px[static_cast<std::size_t>(y * w + x)])) {
      ++x;
    }
    if (start > after) {
      out.push_back(x - start);
    }
  }
  return out;
}

// A WAV of pulses (3.5 MHz T-states), with a DC offset and noise, as a real recording has.
std::vector<std::uint8_t> render_wav(const std::vector<std::pair<int, bool>>& pulses, double dc = 0.15, double noise = 0.03) {
  constexpr int kRate = 44100;
  std::mt19937 rng(1234);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  std::vector<std::int16_t> samples;
  double carry = 0;
  for (const auto& [period, level] : pulses) {
    carry += period * static_cast<double>(kRate) / 3'500'000.0;
    const int n = static_cast<int>(carry);
    carry -= n;
    for (int i = 0; i < n; ++i) {
      const double v = (level ? 0.5 : -0.5) + dc + u(rng) * noise;
      samples.push_back(static_cast<std::int16_t>(std::clamp(v * 32767, -32768.0, 32767.0)));
    }
  }
  std::vector<std::uint8_t> b;
  const auto str = [&](const char* s) { b.insert(b.end(), s, s + 4); };
  const auto i32 = [&](std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
      b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
  };
  const auto i16 = [&](std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
  };
  str("RIFF");
  i32(static_cast<std::uint32_t>(36 + samples.size() * 2));
  str("WAVE");
  str("fmt ");
  i32(16);
  i16(1);
  i16(1);
  i32(kRate);
  i32(kRate * 2);
  i16(2);
  i16(16);
  str("data");
  i32(static_cast<std::uint32_t>(samples.size() * 2));
  for (const auto s : samples) {
    i16(static_cast<std::uint16_t>(s));
  }
  return b;
}

} // namespace

TEST_CASE("CPC Plus: Roudoudou's split screen has a bar on each of the first seven rows (local)", "[amstradcpc][asic][local]") {
  auto m = roudoudou("split.cpr", 300);
  if (!m) {
    SKIP("split.cpr not present (local only)");
  }
  const auto& px = (*m)->monitor.picture();
  const int w = (*m)->monitor.width();
  for (int row = 0; row < 7; ++row) {
    bool bar = false;
    for (int y = 78 + row * 16 + 2; y < 78 + (row + 1) * 16 && !bar; ++y) {
      for (int x = 0; x < w && !bar; ++x) {
        const auto c = px[static_cast<std::size_t>(y * w + x)];
        const int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, bl = c & 0xFF;
        const bool white = r > 200 && g > 200 && bl > 200;
        bar = !white && (r > 120 || g > 120 || bl > 120);
      }
    }
    INFO("row " << row);
    CHECK(bar);
  }
}

TEST_CASE("CPC Plus: sprites moved mid-line leave the photograph's pieces (local)", "[amstradcpc][asic][local]") {
  auto m = roudoudou("sprites.cpr", 300);
  if (!m) {
    SKIP("sprites.cpr not present (local only)");
  }
  CHECK(red_run_lengths(**m, 436, 60) == std::vector<int>{10, 10, 10});
  CHECK(red_run_lengths(**m, 476, 60) == std::vector<int>{2, 2});
}

TEST_CASE("CPC tape: a WAV recording is read back as its pulses", "[amstradcpc][tape]") {
  std::vector<std::pair<int, bool>> pulses;
  for (int i = 0; i < 200; ++i) {
    pulses.emplace_back(i % 3 == 0 ? 2333 : 1167, i % 2 == 0);
  }
  const auto blocks = devices::read_tape(render_wav(pulses));
  std::vector<int> got;
  for (const auto& b : blocks) {
    for (const auto p : b.periods) {
      got.push_back(static_cast<int>(p));
    }
  }
  std::vector<int> want;
  for (int i = 40; i < 140; ++i) {
    want.push_back(pulses[static_cast<std::size_t>(i)].first);
  }
  int best = 1 << 30;
  for (int start = 0; start + 100 <= static_cast<int>(got.size()); ++start) {
    int worst = 0;
    for (int i = 0; i < 100; ++i) {
      worst = std::max(worst, std::abs(got[static_cast<std::size_t>(start + i)] - want[static_cast<std::size_t>(i)]));
    }
    best = std::min(best, worst);
  }
  CHECK(best <= 160);  // a sample at 44.1 kHz is 79 T-states
}

TEST_CASE("CPC tape: a recorded tape loads through the firmware (local)", "[amstradcpc][tape][local][.slow]") {
  const auto dir = local_dir() / "amstradcpc" / "protection";
  std::filesystem::path cdt;
  if (std::filesystem::exists(dir)) {
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
      const auto n = e.path().filename().string();
      if (e.path().extension() == ".cdt" && (n.starts_with("plainctl") || n.starts_with("PlainCtl"))) {
        cdt = e.path();
      }
    }
  }
  if (cdt.empty()) {
    SKIP("the plain control tape is not present (local only)");
  }
  bool level = false;
  std::vector<std::pair<int, bool>> pulses;
  for (const auto& b : devices::read_tape(read_file(cdt))) {
    for (const auto p : b.periods) {
      level = !level;
      pulses.emplace_back(static_cast<int>(p), level);
    }
  }
  auto s = boot("CPC464");
  s->insert_media(0, render_wav(pulses), "t.wav");
  run(*s, 250);
  type(*s, "run\"");
  run(*s, 120);
  press(*s, {"Key SPACE"});
  const auto os = read_file(firmware_dir() / "os464.rom");
  bool second = false;
  for (int i = 0; i < 3000 && !second; i += 25) {
    run(*s, 25);
    second = screen_contains(ram_of(*s), os, "block 2");
  }
  CHECK(second);
}

TEST_CASE("CPC 664: its banner says v2, and CAT reads Shaker's disc (local)", "[amstradcpc][local]") {
  auto s = boot("CPC664");
  const auto shaker = local_dir() / "amstradcpc" / "shaker" / "shaker27.dsk";
  const bool have_disc = std::filesystem::exists(shaker);
  if (have_disc) {
    s->insert_media(0, read_file(shaker), "shaker27.dsk");
  }
  run(*s, 250);
  const auto os = read_file(firmware_dir() / "os664.rom");
  CHECK(screen_contains(ram_of(*s), os, "(v2)"));
  if (!have_disc) {
    return;
  }
  type(*s, "cat");
  for (int i = 0; i < 400 && !screen_contains(ram_of(*s), os, "free"); ++i) {
    run(*s, 1);
  }
  const auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "Drive A: user 0"));
  CHECK(screen_contains(ram, os, "SHAKE27A.BIN"));
  CHECK(screen_contains(ram, os, "50K free"));
}
