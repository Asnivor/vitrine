// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/x68000.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace vitrine::cores {
namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(x68000_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return firmware("x68000.ipl").has_value() && firmware("x68000.characters").has_value();
}

std::unique_ptr<host::Session> make(std::string_view model) {
  const auto& factory = x68000_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string(model));
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

std::vector<std::uint8_t> load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// An image under the local X68000 folder, each of which is in a folder of its own.
std::filesystem::path find_image(const char* folder, std::string_view part) {
  std::error_code error;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kLocal / "x68000" / folder, error)) {
    if (entry.is_regular_file() && entry.path().filename().string().find(part) != std::string::npos) {
      return entry.path();
    }
  }
  return {};
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

int lit_pixels(host::Session& session) {
  const auto view = session.core().video();
  int count = 0;
  for (int y = 0; y < view.height; ++y) {
    count += static_cast<int>(std::ranges::count_if(view.row(y), [](std::uint32_t p) { return (p & 0xFFFFFF) != 0; }));
  }
  return count;
}

std::vector<std::string> models() {
  std::vector<std::string> result;
  for (const auto& option : x68000_factory().sync_schema().find("model")->options) {
    result.push_back(option.value);
  }
  return result;
}

} // namespace

TEST_CASE("Each X68000 starts and asks for a disk (local)", "[x68000]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    // The XVI's SCSI ROM holds the bus in reset for seconds before it looks for a disk.
    run(*session, model == "xvi" ? 900 : 400);
    CHECK(lit_pixels(*session) > 2000);
    CHECK(session->core().refresh_rate().to_double() > 50.0);
    CHECK(session->core().refresh_rate().to_double() < 63.0);
  }
}

TEST_CASE("The X68000 replays exactly from a state (local)", "[x68000]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  const auto disk = find_image("games", "Gradius");
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    if (!disk.empty()) {
      session->insert_media(0, load(disk), disk.filename().string());
    }
    run(*session, 500);
    const auto state = session->save_state();
    const auto play = [&] {
      auto input = session->make_input();
      for (int i = 0; i < 400; ++i) {
        input.set_pressed(i % input.button_count(), i % 7 < 3);
        session->run_frame(input, {});
      }
      return session->digest();
    };
    const auto first = play();
    session->load_state(state);
    CHECK(play() == first);
  }
}

} // namespace vitrine::cores
