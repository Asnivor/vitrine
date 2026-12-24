// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/riscpc.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <memory>
#include <set>
#include <string>

namespace {

using namespace vitrine;

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> machine(const std::string& model, const std::string& rom) {
  const auto& factory = cores::riscpc_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("riscpc." + rom + ".0") || !options.firmware("riscpc." + rom + ".1")) {
    SKIP("Local RISC OS ROMs unavailable");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("rom", rom);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

std::size_t colours(emu::VideoView video) {
  std::set<std::uint32_t> seen;
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      seen.insert(video.pixels[y * video.pitch + x]);
    }
  }
  return seen.size();
}

} // namespace

TEST_CASE("Risc PC: each model starts RISC OS (local)", "[riscpc]") {
  const auto [model, rom] = GENERATE(table<std::string, std::string>(
      {{"rpc600", "350"}, {"rpc700", "360"}, {"a7000", "360"}, {"a7000p", "371"}}));
  CAPTURE(model);
  const auto session = machine(model, rom);
  run(*session, 1500);
  const auto video = session->core().video();
  CHECK(video.width >= 640);
  CHECK(colours(video) >= 6); // the desktop's icon bar
  // The A7000's mouse sends its movements, so that nothing is read while it rests.
  CHECK(session->core().counters().is_lag == model.starts_with("a7000"));
}

TEST_CASE("Risc PC: a saved state replays exactly (local)", "[riscpc]") {
  const auto session = machine("rpc600", "350");
  run(*session, 300);
  const auto state = session->save_state();
  run(*session, 100);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 100);
  CHECK(session->digest() == expected);
}
