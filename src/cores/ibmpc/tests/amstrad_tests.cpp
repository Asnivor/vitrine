// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/amstrad_system.h"
#include "cores/ibmpc/amstrad_video.h"
#include "cores/ibmpc/iga.h"
#include "cores/ibmpc/tests/machine_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <set>
#include <vector>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::int64_t kLine = 912 * kDotTicks;
constexpr std::int64_t kField = 262 * kLine;
constexpr int kLeft = 32; // where the picture begins on the screen
constexpr int kTop = 20;

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kGreen = 0xFF00AA00;
constexpr std::uint32_t kCyan = 0xFF00AAAA;
constexpr std::uint32_t kRed = 0xFFAA0000;
constexpr std::uint32_t kMagenta = 0xFFAA00AA;
constexpr std::uint32_t kLightCyan = 0xFF55FFFF;

struct Screen {
  void draw() {
    time += 3 * kField;
    video.run_to(time);
  }
  [[nodiscard]] std::uint32_t dot(int x, int y) const {
    return video.video().row(kTop + y)[static_cast<std::size_t>(kLeft + x)];
  }

  AmstradVideo video{std::vector<std::uint8_t>(0x800, 0xF0)};
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("The PC1512's 640 dots of sixteen colours are four planes", "[ibmpc][amstrad]") {
  Screen screen;
  screen.video.write_port(0x08, 0x1A);
  screen.video.write_port(0x09, 0x0F);
  screen.video.write_port(0x0D, 0x0A); // green and intensity
  screen.video.write_memory(0xB8000, 0x80);
  screen.video.write_port(0x0D, 0x01); // and blue in the dot, and the next
  screen.video.write_memory(0xB8000, 0xC0);
  screen.video.write_port(0x0F, 0x04);
  screen.draw();
  CHECK(screen.dot(0, 0) == kLightCyan);
  CHECK(screen.dot(1, 0) == 0xFF0000AA);
  CHECK(screen.dot(2, 0) == kBlack);
  CHECK(screen.dot(-1, 0) == kRed);
  // One plane is read.
  CHECK(screen.video.read_memory(0xB8000) == 0xC0);
  screen.video.write_port(0x0E, 0x03);
  CHECK(screen.video.read_memory(0xB8000) == 0x80);
  // The colour register lets planes through.
  screen.video.write_port(0x09, 0x02);
  screen.draw();
  CHECK(screen.dot(0, 0) == kGreen);
  CHECK(screen.dot(1, 0) == kBlack);
}

TEST_CASE("The PC1512's 320 dots have three palettes", "[ibmpc][amstrad]") {
  Screen screen;
  screen.video.write_port(0x08, 0x0A);
  screen.video.write_memory(0xB8000, 0x60); // 1 and 2
  screen.draw();
  CHECK(screen.dot(0, 0) == kGreen);
  CHECK(screen.dot(2, 0) == kRed);
  screen.video.write_port(0x09, 0x20);
  screen.draw();
  CHECK(screen.dot(0, 0) == kCyan);
  CHECK(screen.dot(2, 0) == kMagenta);
  screen.video.write_port(0x08, 0x0E); // the third only counts with the first
  screen.draw();
  CHECK(screen.dot(2, 0) == kMagenta);
  screen.video.write_port(0x09, 0x00);
  screen.draw();
  CHECK(screen.dot(0, 0) == kCyan);
  CHECK(screen.dot(2, 0) == kRed);
}

TEST_CASE("The PC1512's display keeps its timing whatever the 6845 is told", "[ibmpc][amstrad]") {
  Screen screen;
  screen.video.write_port(0x08, 0x09);
  const auto registers = std::array<int, 9>{20, 80, 5, 1, 3, 0, 25, 3, 0};
  for (std::size_t i = 0; i < registers.size(); ++i) {
    screen.video.write_port(4, static_cast<std::uint8_t>(i));
    screen.video.write_port(5, static_cast<std::uint8_t>(registers[i]));
  }
  screen.draw();
  const std::uint32_t before = screen.video.fields();
  screen.time += 10 * kField;
  screen.video.run_to(screen.time);
  CHECK(screen.video.fields() - before == 10);

  // The flyback flag is on for 46 lines of the 262, and bit 0 changes at each look.
  int lines = 0;
  for (int line = 0; line < 262; ++line) {
    screen.time += kLine;
    screen.video.run_to(screen.time);
    lines += (screen.video.read_port(0x0A) & 0x08) != 0 ? 1 : 0;
  }
  CHECK(lines == 46);
  CHECK((screen.video.read_port(0x0A) & 1) != (screen.video.read_port(0x0A) & 1));

  // Two lines a character: a hundred rows.
  screen.video.write_port(4, 9);
  screen.video.write_port(5, 1);
  screen.video.write_memory(0xB8000 + 160 * 99, 0x00);
  screen.video.write_memory(0xB8000 + 160 * 99 + 1, 0x02);
  screen.draw();
  CHECK(screen.dot(0, 197) == kBlack);
  CHECK(screen.dot(0, 198) == kGreen);
}

TEST_CASE("An access to the PC1512's display memory waits 12 to 46 clocks", "[ibmpc][amstrad]") {
  const Screen screen;
  std::set<int> waits;
  for (std::int64_t time = 0; time < kLine; time += kProcessor8) {
    waits.insert(screen.video.wait(time, kProcessor8));
  }
  CHECK(*waits.begin() == 12);
  CHECK(*waits.rbegin() >= 45);
  CHECK(*waits.rbegin() <= 46);
  // Bytes one after another, as REP MOVSB takes them: each a turn of 64 dots, but at the end of a line.
  constexpr int kBusCycle = 4;
  int bytes = 0;
  for (std::int64_t time = 0; time < 10 * kLine; ++bytes) {
    time += (kBusCycle + screen.video.wait(time, kProcessor8)) * kProcessor8;
  }
  CHECK(bytes >= 10 * (912 / 64));
  CHECK(bytes <= 10 * (912 / 64 + 1));
}

TEST_CASE("The Amstrads' mouse is two counters and its clock keeps 50 bytes", "[ibmpc][amstrad]") {
  emu::ControllerDefinition controller("test");
  AmstradSystem system(controller, 1989);
  emu::InputFrame input(controller);
  input.set_axis(*controller.find_axis("Mouse X"), 5);
  input.set_axis(*controller.find_axis("Mouse Y"), 3);
  system.update(input);
  system.update(input);
  CHECK(system.read_port(0x8) == 10);
  CHECK(system.read_port(0xA) == 0xFA); // down is negative
  system.write_port(0x8, 0x55);
  CHECK(system.read_port(0x8) == 0);
  CHECK(system.read_port(0xA) == 0xFA);

  system.write_port(0x0, 9);
  CHECK(system.read_port(0x1) == 0x89);
  system.write_port(0x0, 63);
  system.write_port(0x1, 0xA5);
  CHECK(system.clock().ram().back() == 0xA5);

  system.set_fitted(0x72);
  CHECK(system.fitted() == 0x72);
  system.set_memory(0x12);
  CHECK(system.memory(true) == 2);
  CHECK(system.memory(false) == 1);
}

TEST_CASE("The PC1640's adapter turns into a CGA or a Hercules card", "[ibmpc][amstrad]") {
  constexpr std::uint8_t kEgaSwitch = 0x80;
  const std::vector<std::uint8_t> rom(0x8000);
  Iga ega(Iga::Monitor::kEnhanced, false, rom);
  ega.reset(0);
  CHECK((ega.read_port(0x3DF) & kEgaSwitch) != 0);

  Iga color(Iga::Monitor::kColor, true, rom);
  color.reset(0);
  CHECK((color.read_port(0x3DF) & kEgaSwitch) == 0);
  // It is an EGA until the register is opened and written to. A read of another port closes it.
  (void)color.read_port(0x3D8);
  (void)color.read_port(0x3D8);
  (void)color.read_port(0x3DF);
  color.write_port(0x3DB, 0x44);
  color.write_memory(0xB8000, 0x41, 1000);
  CHECK(color.peek_memory(0xB8000) != 0x41);
  (void)color.read_port(0x3D8);
  (void)color.read_port(0x3D8);
  color.write_port(0x3DB, 0x44);
  color.write_memory(0xB8000, 0x41, 2000);
  CHECK(color.peek_memory(0xB8000) == 0x41);
  CHECK(color.peek_memory(0xBC000) == 0x41); // 16 KB, twice
  // The 6845's registers are a 6845's.
  color.write_port(0x3D4, 14);
  color.write_port(0x3D5, 0xFF);
  CHECK(color.read_port(0x3D5) == 0x3F);
  (void)color.read_port(0x3D8);
  (void)color.read_port(0x3D8);
  color.write_port(0x3DB, 0);
  CHECK(color.peek_memory(0xB8000) != 0x41);

  Iga monochrome(Iga::Monitor::kMonochrome, true, rom);
  monochrome.reset(0);
  (void)monochrome.read_port(0x3B8);
  (void)monochrome.read_port(0x3B8);
  monochrome.write_port(0x3BB, 0x44);
  monochrome.write_memory(0xB0000, 0x42, 1000);
  CHECK(monochrome.peek_memory(0xB0000) == 0x42);
  monochrome.write_port(0x3BF, 2); // both pages
  monochrome.write_memory(0xB8000, 0x43, 2000);
  CHECK(monochrome.peek_memory(0xB8000) == 0x43);
}

TEST_CASE("The Amstrad PC1640 passes its self-test on every display and starts DOS (local)", "[ibmpc][amstrad]") {
  using namespace ibmpc_tests;
  if (!options().firmware("ibmpc.pc1640-iga-bios") || !options().firmware("ibmpc.pc1640-bios-8809-even")) {
    SKIP("Local Amstrad ROMs unavailable");
  }
  struct Choice {
    const char* bios;
    const char* display;
  };
  for (const auto& [bios, display] :
       {Choice{"8809", "ecd"}, Choice{"8738", "cd"}, Choice{"88xx", "cga"}, Choice{"8809", "hercules"}}) {
    CAPTURE(bios, display);
    auto session = make({{"model", "pc1640"}, {"bios_pc1640", bios}, {"video_pc1640", display}});
    const bool asked = run_until(*session, "Insert a SYSTEM disk", 3000);
    INFO(screen(*session, 80));
    REQUIRE(asked);
    const std::string text = screen(*session, 80); // (the 8809 BIOS writes "640k", the others "640K")
    CHECK((text.find("640k") != std::string::npos || text.find("640K") != std::string::npos));
    if (insert(*session, 0, "ibm5150/pcdos33.zip", "startup")) {
      run(*session, 60);
      type(*session, "\n");
      REQUIRE(run_until(*session, "Enter new date", 3000));
    }
  }
}

} // namespace vitrine::cores::ibmpc
