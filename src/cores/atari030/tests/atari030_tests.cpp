// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/atari030.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {
host::SessionOptions options() {
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware",
                                       std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions result;
  result.firmware = manager.provider(atari030_factory().firmware());
  return result;
}

using Settings = std::vector<std::pair<std::string, std::string>>;

std::unique_ptr<host::Session> make(const Settings& settings) {
  const auto& factory = atari030_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("keyboard", std::string("protocol"));
  for (const auto& [key, value] : settings) {
    sync.set(key, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

// To Atari's desktop: a key ends the memory test, and another the long wait for a hard disk to turn.
void run_past_waits(host::Session& session, int frames) {
  auto input = session.make_input();
  const auto space = session.controller().find_button("Key Space").value();
  for (int i = 0; i < frames; ++i) {
    input.set_pressed(space, i >= 250 && i < 1000 && i % 150 < 5);
    session.run_frame(input);
  }
}

std::uint32_t peek_long(host::Session& session, std::uint64_t address) {
  const auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
  std::uint32_t value = 0;
  for (std::uint64_t i = 0; i < 4; ++i) {
    value = value << 8 | memory->peek(address + i);
  }
  return value;
}

constexpr std::uint64_t kPhysTop = 0x42e;
constexpr std::uint64_t kRamTop = 0x5a4;   // the TT RAM's end
constexpr std::uint64_t kRamValid = 0x5a8; // 1357BD13 once that has been looked for
constexpr std::uint32_t kRamMagic = 0x1357bd13;

// The colours in use across the picture: a desktop has several, a blank screen one or two.
int colours(host::Session& session) {
  const auto video = session.core().video();
  std::vector<std::uint32_t> seen;
  for (int y = 0; y < video.height; y += 3) {
    for (const auto pixel : video.row(y)) {
      if (std::ranges::find(seen, pixel) == seen.end()) {
        seen.push_back(pixel);
      }
    }
  }
  return static_cast<int>(seen.size());
}

void check_memory(const std::string& rom) {
  for (const auto& [st, tt] : {std::pair{"2", "0"}, std::pair{"4", "4"}, std::pair{"10", "16"}}) {
    CAPTURE(st, tt);
    auto session = make({{"rom", rom}, {"ram", st}, {"tt_ram", tt}});
    for (int i = 0; i < 1500 && peek_long(*session, kRamValid) != kRamMagic; i += 50) {
      run(*session, 50);
    }
    CHECK(peek_long(*session, kPhysTop) == static_cast<std::uint32_t>(std::stoi(st)) << 20);
    const auto top = std::stoi(tt) == 0 ? 0 : 0x01000000u + (static_cast<std::uint32_t>(std::stoi(tt)) << 20);
    CHECK(peek_long(*session, kRamTop) == top);
  }
}

void check_replay(const Settings& settings, int before) {
  auto session = make(settings);
  run(*session, before);
  const auto state = session->save_state();
  const auto exercise = [&] {
    auto input = session->make_input();
    const auto& controls = session->controller();
    for (int frame = 0; frame < 120; ++frame) {
      input.set_axis(controls.find_axis("Mouse X").value(), frame % 40 < 20 ? 6 : -4);
      input.set_axis(controls.find_axis("Mouse Y").value(), frame % 30 < 15 ? 5 : -5);
      session->run_frame(input);
    }
    return session->digest();
  };
  const auto expected = exercise();
  session->load_state(state);
  CHECK(exercise() == expected);
}
} // namespace

TEST_CASE("TT030: EmuTOS finds the memory fitted", "[atari030]") { check_memory("emutos"); }

TEST_CASE("TT030: TOS 3.06 finds the memory fitted (local)", "[atari030]") {
  if (!options().firmware("atari030.tos306.bin")) {
    SKIP("Local Atari TOS 3.06 unavailable");
  }
  check_memory("306");
}

TEST_CASE("TT030: EmuTOS reaches its desktop in colour and on the TTM195", "[atari030]") {
  {
    auto session = make({{"rom", "emutos"}});
    run(*session, 1600);
    CHECK(session->core().video().width == 704);
    CHECK(colours(*session) >= 3);
  }
  auto session = make({{"rom", "emutos"}, {"monitor", "mono"}});
  run(*session, 1600);
  CHECK(session->core().video().width == 1344);
  const auto row = session->core().video().row(500);
  CHECK(std::ranges::count(row, 0xffffffffu) > 300);
  CHECK(std::ranges::count(row, 0xff000000u) > 300);
}

TEST_CASE("TT030: TOS 3.06 reaches its desktop (local)", "[atari030]") {
  if (!options().firmware("atari030.tos306.bin")) {
    SKIP("Local Atari TOS 3.06 unavailable");
  }
  auto session = make({{"rom", "306"}});
  run_past_waits(*session, 2000);
  CHECK(colours(*session) >= 3);
}

TEST_CASE("TT030: a saved state plays on as it did", "[atari030]") {
  check_replay({{"rom", "emutos"}}, 200);
  check_replay({{"rom", "emutos"}}, 700);
}

TEST_CASE("TT030: ten seconds of sound are ten seconds long", "[atari030]") {
  auto session = make({{"rom", "emutos"}});
  std::size_t samples = 0;
  const auto idle = session->make_input();
  for (int i = 0; i < 600; ++i) {
    session->run_frame(idle);
    samples += session->core().audio().frames();
  }
  const auto rate = session->core().refresh_rate();
  const double expected = 600.0 * emu::kAudioSampleRate * static_cast<double>(rate.den) / static_cast<double>(rate.num);
  CHECK(std::abs(static_cast<double>(samples) - expected) < 4.0);
}

} // namespace vitrine::cores
