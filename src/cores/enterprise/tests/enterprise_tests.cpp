// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Enterprise core: EXOS boots on both models from the local firmware; a run is deterministic
// and a savestate carries on to the same frames; the controller has the machine's keyboard and its
// built-in joystick; the media slots take the formats the TOSEC set has.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

std::unique_ptr<host::Session> boot(const std::string& model = "Ep128",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("enterprise");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

bool have_firmware() {
  const auto* f = cores::find_core("enterprise");
  host::FirmwareManager fw(kLocal / "firmware", kShipped);
  for (const auto& r : f->firmware()) {
    if (r.id == "enterprise.exos20" || r.id == "enterprise.exos21") {
      if (!fw.resolve(r).found()) {
        return false;
      }
    }
  }
  return true;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

// True if the 64 KB Nick is fetching from has a run of printable text: EXOS has written its screen
// or its tables there, so the machine is not stuck in reset.
bool exos_has_written(host::Session& s) {
  auto* v = domain(s, "Video RAM");
  REQUIRE(v != nullptr);
  int printable = 0;
  for (std::uint64_t i = 0; i < v->size(); ++i) {
    const auto b = v->peek(i);
    if (b >= 0x20 && b < 0x7F) {
      ++printable;
    }
  }
  return printable > 100;
}

const std::filesystem::path kTosec = kLocal / "enterprise/tosec/Enterprise 64 & 128 [TOSEC]";

} // namespace

TEST_CASE("Enterprise: EXOS boots on the 64 and the 128 (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  for (const char* model : {"Ep64", "Ep128"}) {
    INFO(model);
    auto s = boot(model, {{"exdos", "false"}});
    run(*s, 120);
    CHECK(exos_has_written(*s));
    // EXOS's display list: 312 lines of 64 us (50.08 Hz); the picture is the 800 x 280 a TV shows
    CHECK(s->core().refresh_rate() == Rational{4'000'000, 79'872});
    CHECK(s->core().video().width == 800);
    CHECK(s->core().video().height == 280);
  }
}

TEST_CASE("Enterprise: a run is deterministic and a savestate carries on", "[enterprise]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  auto a = boot("Ep128", {{"exdos", "false"}});
  run(*a, 60);
  const auto state = a->save_state();
  run(*a, 60);
  const auto expected = a->digest();

  auto b = boot("Ep128", {{"exdos", "false"}});
  b->load_state(state);
  run(*b, 60);
  CHECK(b->digest() == expected);

  // a state reloaded mid-run gives the same next frame (each frame draws its whole picture)
  auto c = boot("Ep128", {{"exdos", "false"}});
  run(*c, 60);
  const auto st = c->save_state();
  run(*c, 1);
  const auto next = c->digest();
  run(*c, 20);
  c->load_state(st);
  run(*c, 1);
  CHECK(c->digest() == next);
}

TEST_CASE("Enterprise: the controller has the keyboard, the joystick and the tape", "[enterprise]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  auto s = boot("Ep128", {{"exdos", "false"}});
  const auto& c = s->controller();
  for (const char* name : {"Key A", "Key Z", "Key 0", "Key 9", "Key Return", "Key Space", "Key Tab",
                           "Key Esc", "Key Shift", "Key Stop", "Key Hold", "Key Erase", "Key F1",
                           "Key F8", "P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire", "Play Tape",
                           "Reset", "Power"}) {
    INFO(name);
    CHECK(c.find_button(name).has_value());
  }
  const auto* osk = s->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  // laid out as the machine's: the function strip, four typewriter rows and the bottom row, every key a button
  const auto layout = osk->keyboard_layout();
  CHECK(layout.size() == 6);
  for (const auto& row : layout) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        INFO(key.control);
        CHECK(c.find_button(key.control).has_value());
      }
    }
  }
  CHECK(osk->keyboard_style().shape == "enterprise");
}

TEST_CASE("Enterprise: the media slots take EXDOS disks, tapes and cartridges (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  auto s = boot("Ep128", {{"exdos", "true"}});  // (EXDOS is off by default: docs/enterprise.md, open items)
  const auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bool disk_slot = false, tape_slot = false, cart_slot = false;
  for (const auto& slot : bay->slots()) {
    disk_slot |= slot.id == "disk";
    tape_slot |= slot.id == "tape";
    cart_slot |= slot.id == "cart";
  }
  CHECK(disk_slot);
  CHECK(tape_slot);
  CHECK(cart_slot);

  const auto img = kTosec / "Enterprise 64 & 128 - Games - [IMG] (TOSEC-v2011-10-15_CM)" /
                   "Games Compilation Disk - Basic (19xx)(EP-Forever-Forum).zip";
  if (std::filesystem::exists(img)) {
    // The TOSEC file is a zip; the test uses the raw 720K image only when one is unpacked beside it.
  }
  const auto raw = kLocal / "enterprise" / "test720.img";
  if (std::filesystem::exists(raw)) {
    s->insert_media(0, read_file(raw), "test.img");
    const auto* activity = s->core().service<emu::DriveActivity>();
    REQUIRE(activity != nullptr);
    CHECK(activity->drives().size() == 1);
    CHECK(activity->drives()[0].kind == "3.5inch");
  }
}

TEST_CASE("Enterprise: EXOS's start screen, a key for the word processor, and typing (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  for (const char* model : {"Ep64", "Ep128"}) {
    INFO(model);
    auto s = boot(model, {{"exdos", "false"}});
    run(*s, 450);  // the RAM test (a second a 16 KB page), then the logo
    const auto video_has = [&](std::string_view text) {
      auto* v = domain(*s, "Video RAM");
      std::string all;
      for (std::uint64_t i = 0; i < v->size(); ++i) {
        all += static_cast<char>(v->peek(i));
      }
      return all.find(text) != std::string::npos;
    };
    CHECK(video_has("Intelligent Software"));
    const auto press = [&](const char* key) {
      auto in = s->make_input();
      in.set_pressed(*s->controller().find_button(key), true);
      for (int i = 0; i < 4; ++i) {
        s->run_frame(in);
      }
      run(*s, 4);
    };
    press("Key Space");
    run(*s, 100);
    CHECK(video_has("WORD PROCESSOR"));
    for (const char* k : {"Key H", "Key E", "Key L", "Key L", "Key O"}) {
      press(k);
    }
    run(*s, 20);
    CHECK((video_has("hello") || video_has("HELLO")));
  }
}
