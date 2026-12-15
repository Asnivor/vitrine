// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz80b/mz80b.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool accelerate = true) {
  const auto& factory = cores::mz80b_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  const std::string id = model == "MZ-80B" ? "80b" : model == "MZ-2200" ? "2200" : "2000";
  if (!options.firmware("mz80b." + id) || !options.firmware(id == "80b" ? "mz80b.80bcg" : "mz80b.2000cg")) {
    SKIP("Missing local firmware for " << model);
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("accelerate", accelerate);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

TEST_CASE("Sharp B series loads Ascend through the IPL and replays it (local)", "[mz80b]") {
  for (const std::string model : {"MZ-80B", "MZ-2000", "MZ-2200"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      const auto folder = kLocal / "mz/tosec/Sharp" / (model == "MZ-80B" ? model : "MZ-2000 & MZ-2200");
      const std::string game = "Ascend (2022-03-24)(Inufuto)(JP)";
      const auto path = folder / "Games/[MZT]" / game / (game + ".mzt");
      if (!std::filesystem::exists(path)) {
        SKIP("Missing local Ascend tape");
      }
      auto* bay = session->core().service<emu::MediaBay>();
      for (auto& file : host::read_media_files(path, *bay, 0)) {
        session->insert_media(0, std::move(file.data), file.name, file.path);
      }
      run(*session, model == "MZ-80B" ? 260 : 180);
      const auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
      CAPTURE(session->core().service<emu::Debuggable>()->registers()[9].value);
      REQUIRE(bus->peek(0) == 0x21);
      const auto state = session->save_state();
      run(*session, 12);
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 12);
      CHECK(session->digest() == expected);
    }
  }
}
std::string screen(host::Session& session) {
  auto* video = session.core().service<emu::MemoryDomains>()->find("VRAM");
  std::string text;
  for (int i = 0; i < 1000; ++i) {
    text += static_cast<char>(video->peek(i));
  }
  return text;
}

void press(host::Session& session, std::string button, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
    for (int i = 0; i < 3; ++i) {
      session.run_frame(input);
    }
  }
  input.set_pressed(session.controller().find_button(button).value(), true);
  for (int i = 0; i < 6; ++i) {
    session.run_frame(input);
  }
  run(session, 6);
}

void command(host::Session& session, std::string_view line) {
  for (const char key : line) {
    if (key == '*' || key == '"') {
      press(session, key == '*' ? "Key :" : "Key 2", true);
    } else {
      press(session, key == ' ' ? "Key SPACE" : std::string("Key ") + key);
    }
  }
  press(session, "Key CR");
  run(session, 15);
}

void basic(host::Session& session, bool original) {
  const std::string name = "BASIC Interpreter MZ-1Z002 v1.0A (1982)(Sharp)";
  const auto path = kLocal / "mz/tosec/Sharp/MZ-2000 & MZ-2200/Operating Systems" / name / (name + ".mzt");
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local MZ-1Z002");
  }
  auto* bay = session.core().service<emu::MediaBay>();
  for (auto& file : host::read_media_files(path, *bay, 0)) {
    if (original) {
      // Only the 2000 interpreter is in TOSEC. Adapt its initialisation table in
      // this test copy so PA6 selects D000 on the 80B. The IPL is unmodified.
      constexpr int kTextPage = 128 + 0x81;
      REQUIRE(file.data.at(kTextPage) == 0x40);
      file.data[kTextPage] = 0;
    }
    session.insert_media(0, std::move(file.data), file.name, file.path);
  }
  run(session, 310);
  INFO(screen(session));
  REQUIRE(screen(session).find("Ready") != std::string::npos);
}

TEST_CASE("MZ-1Z002 accepts PRINT on the 2000, 2200 and a text-adapted 80B copy (local)", "[mz80b][mzprint]") {
  for (const std::string model : {"MZ-80B", "MZ-2000", "MZ-2200"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      basic(*session, model == "MZ-80B");
      command(*session, "PRINT 6*7");
      INFO(screen(*session));
      CHECK(screen(*session).find("42") != std::string::npos);
    }
  }
}

TEST_CASE("B series IPL acceleration matches the pulse reader (local)", "[mz80b][mzipl]") {
  std::vector<std::uint8_t> image(128);
  image[0] = 1;
  image[1] = 'T';
  image[2] = 13;
  image[18] = 8;
  image.insert(image.end(), {0xc3, 0, 0, 1, 2, 3, 4, 5}); // JP 0000
  for (const std::string model : {"MZ-80B", "MZ-2000", "MZ-2200"}) {
    DYNAMIC_SECTION(model) {
      for (const bool fast : {true, false}) {
        CAPTURE(fast);
        auto session = boot(model, fast);
        session->insert_media(0, image, "Short.mzt");
        run(*session, fast ? 260 : 900);
        auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
        for (int i = 0; i < 8; ++i) {
          REQUIRE(bus->peek(i) == image[128 + i]);
        }
      }
    }
  }
}

TEST_CASE("MZ-1Z002 SAVE to CSW survives NEW and LOAD (local)", "[mz80b][mzsave]") {
  for (const std::string model : {"MZ-2000", "MZ-2200", "MZ-80B"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      basic(*session, model == "MZ-80B");
      auto* bay = session->core().service<emu::MediaBay>();
      command(*session, "10 PRINT 42");
      session->insert_media(0, session->core().service<emu::TapeDeckStatus>()->blank_tape()->image, "Blank.csw");
      command(*session, "SAVE \"T\"");
      press(*session, "Record Tape");
      run(*session, 1450);
      press(*session, "Stop Tape");
      const auto saved = bay->written(0, bay->current(0).value());
      INFO(screen(*session));
      REQUIRE(saved);
      CAPTURE(saved->image.size());
      REQUIRE(saved->image.size() > 20000);
      command(*session, "NEW");
      session->insert_media(0, saved->image, "Saved.csw");
      command(*session, "LOAD");
      press(*session, "Play Tape");
      run(*session, 1400);
      command(*session, "RUN");
      const auto text = screen(*session);
      INFO(text);
      REQUIRE(text.find("RUN") != std::string::npos);
      CHECK(text.find("42", text.rfind("RUN")) != std::string::npos);
    }
  }
}
} // namespace
