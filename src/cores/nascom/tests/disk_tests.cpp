// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const auto kDisks = kLocalData / "nascom/disks";

// The Nascom's own screen, all 1K of it.
std::string screen(TestMachine& m, std::uint16_t base) {
  std::string text;
  for (const std::uint8_t code : m.memory(base, 0x400)) {
    text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
  }
  return text;
}

std::filesystem::path disk(std::string_view name) {
  auto path = kDisks / name;
  if (!std::filesystem::exists(path)) {
    SKIP("no " << name);
  }
  return path;
}

void enter(TestMachine& m, std::string_view text) {
  for (const char c : text) {
    if (c == ']') {
      m.press({"Key Right Bracket"});
    } else {
      m.press({std::string("Key ") + c});
    }
  }
  m.press({"Key Enter"});
}

} // namespace

TEST_CASE("Nascom 2: CP/M starts from its disk and lists it (local)", "[nascom][local]") {
  const auto system = disk("cpmv22d__cpmv22d.dsk");
  TestMachine m("nascom", "Nascom 2 CP/M");
  m.insert_file("disk1", system);
  const auto has = [&](std::string_view words) { return screen(m, 0xF800).find(words) != std::string::npos; };
  REQUIRE(m.run_until([&] { return has("A>"); }, 1500));
  enter(m, "DIR");
  CHECK(m.run_until([&] { return has("MOVCPM"); }, 600));
}

TEST_CASE("Nascom 2: NAS-DOS lists a disk, and its program draws on the Advanced Video Card (local)",
          "[nascom][local]") {
  const auto demo = disk("avcdemo__avc-demo.dsk");
  TestMachine m("nascom", "Nascom 2", {{"disks", true}, {"video_card", true}, {"rom_d000", std::string("nasdos")}});
  m.insert_file("disk1", demo);
  m.run(150);
  enter(m, "ED000");
  m.run(100);
  const double plain = static_cast<double>(m.session().core().refresh_rate().num) /
                       static_cast<double>(m.session().core().refresh_rate().den);
  CHECK(plain > 49.0);
  enter(m, "]D");
  const auto has = [&](std::string_view words) { return screen(m, 0x0800).find(words) != std::string::npos; };
  CHECK(m.run_until([&] { return has("RUN ME") || has("BAR"); }, 600));
}

TEST_CASE("Nascom 2: a session with disks and the card goes on as before when rewound (local)", "[nascom][local]") {
  const auto demo = disk("avcdemo__avc-demo.dsk");
  TestMachine m("nascom", "Nascom 2", {{"disks", true}, {"video_card", true}, {"rom_d000", std::string("nasdos")}});
  m.insert_file("disk1", demo);
  m.run(150);
  enter(m, "ED000");
  m.run(100);
  // "]E:RUN ME", which reads the disk and then draws
  const std::vector<std::string> keys{"Right Bracket", "E", "Colon", "R", "U", "N", "Space", "M", "E", "Enter"};
  check_replay(m, 1600, [&](int frame) -> std::vector<std::string> {
    const auto key = static_cast<std::size_t>(frame / 8);
    return frame % 8 < 4 && key < keys.size() ? std::vector{"Key " + keys[key]} : std::vector<std::string>{};
  });
}
