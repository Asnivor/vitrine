// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/m24_video.h"
#include "cores/ibmpc/tests/machine_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::cores::ibmpc {
namespace {

using namespace ibmpc_tests;

// Registers and what the PROM makes of them for this display: a CGA's 640 by 200 graphics.
struct Register {
  std::uint8_t index;
  std::uint8_t value;
  std::uint8_t passed;
};
constexpr std::array<Register, 9> kGraphics{{{0, 0x38, 0x39},
                                             {1, 0x28, 0x28},
                                             {2, 0x2D, 0x2F},
                                             {3, 0x0A, 0x0E},
                                             {4, 0x7F, 0x6B},
                                             {5, 0x06, 0x00},
                                             {6, 0x64, 0x64},
                                             {7, 0x70, 0x64},
                                             {9, 0x01, 0x03}}};

constexpr int kLeft = 8; // where the graphics begin on the screen
constexpr int kTop = 8;
constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

struct Screen {
  Screen() {
    std::vector<std::uint8_t> roms(M24Video::kFontBytes + M24Video::kPromBytes);
    for (const Register& each : kGraphics) {
      roms[M24Video::kFontBytes + static_cast<std::size_t>(each.index << 8 | each.value)] = each.passed;
    }
    video.emplace(roms);
    video->reset();
    for (const Register& each : kGraphics) {
      video->write_port(4, each.index);
      video->write_port(5, each.value);
    }
  }
  void draw() {
    time += 3 * 432 * M24Video::line_ticks();
    video->run_to(time);
  }
  [[nodiscard]] std::uint32_t dot(int x, int y) const {
    return video->video().row(kTop + y)[static_cast<std::size_t>(kLeft + x)];
  }

  std::optional<M24Video> video;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("The M24's PROM gives a CGA's 200 lines twice, and its own mode 400", "[ibmpc][m24]") {
  Screen display;
  display.video->write_port(8, 0x1A);
  display.video->write_port(9, 0x0F);
  display.video->write_memory(0xB8000, 0x80);
  display.video->write_memory(0xBA000 + 80 * 99 + 79, 0x01); // the last dot of line 199
  display.draw();
  CHECK(display.dot(0, 0) == kWhite);
  CHECK(display.dot(1, 0) == kBlack);
  CHECK(display.dot(0, 1) == kWhite);
  CHECK(display.dot(0, 2) == kBlack);
  CHECK(display.dot(639, 398) == kWhite);
  CHECK(display.dot(639, 399) == kWhite);

  // The same registers with the second mode register's first bit: four banks, a line each.
  display.video->write_port(0x0E, 0x01);
  CHECK(display.video->read_port(0x0E) == 0x01);
  display.video->write_memory(0xBE000 + 80 * 99 + 79, 0x01);
  display.video->write_memory(0xBA000 + 80 * 99 + 79, 0x00);
  display.draw();
  CHECK(display.dot(0, 0) == kWhite);
  CHECK(display.dot(0, 1) == kBlack);
  CHECK(display.dot(639, 398) == kBlack);
  CHECK(display.dot(639, 399) == kWhite);
}

TEST_CASE("The M24's fields last 432 lines of 928 dots", "[ibmpc][m24]") {
  Screen display;
  display.draw();
  const std::uint32_t before = display.video->fields();
  display.video->run_to(display.time + 10 * 432 * M24Video::line_ticks());
  CHECK(display.video->fields() - before == 10);
}

TEST_CASE("The Olivetti M24 passes its self-test, takes its keyboard's keys and starts DOS (local)", "[ibmpc][m24]") {
  if (!options().firmware("ibmpc.m24-bios-even") || !options().firmware("ibmpc.m24-characters") ||
      !options().firmware("ibmpc.m24-keyboard")) {
    SKIP("Local Olivetti ROMs unavailable");
  }
  auto session = make({{"model", "m24"}, {"ram_m24", "256"}});
  if (!insert(*session, 0, "ibm5150/pcdos33.zip", "startup")) {
    SKIP("Local DOS unavailable");
  }
  const bool tested = run_until(*session, "RT Clock     Pass", 3000);
  INFO(screen(*session, 80));
  REQUIRE(tested);
  const bool started = run_until(*session, "Enter new date", 4000);
  INFO(screen(*session, 80));
  REQUIRE(started);
  type(*session, "\n\n");
  REQUIRE(run_until(*session, "A>", 1000));
  type(*session, "VER\n");
  CHECK(run_until(*session, "Version 3.30", 300));
  // A state in the middle of all this.
  const auto state = session->save_state();
  const std::uint64_t first = replay_hash(*session);
  session->load_state(state);
  CHECK(replay_hash(*session) == first);
}

TEST_CASE("The M24 starts DOS with the BIOS of AT&T's PC 6300 (local)", "[ibmpc][m24]") {
  if (!options().firmware("ibmpc.6300-bios-even") || !options().firmware("ibmpc.m24-characters") ||
      !options().firmware("ibmpc.m24-keyboard")) {
    SKIP("Local AT&T ROMs unavailable");
  }
  auto session = make({{"model", "m24"}, {"ram_m24", "256"}, {"bios_m24", "att-1.1"}});
  // Not DOS 3.2 or 3.3: this ROM's INT 15h ends in a near return where a far one belongs (F85Ch, C2h for CAh, put right
  // in 1.21), so a program that calls it, as DOS does from 3.2, never comes back.
  if (!insert(*session, 0, "ibm5150/pcdos31.zip", "Disk01")) {
    SKIP("Local DOS unavailable");
  }
  const bool started = run_until(*session, "Enter new date", 2500);
  INFO(screen(*session, 80));
  CHECK(started);
}

} // namespace vitrine::cores::ibmpc
