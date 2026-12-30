// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Bit Corporation's Gamate: the tests that need no local file (our own test ROM and its card) and the ones with
// the real BIOS and cards (local, skipped when the files are absent). Its test ROM is in tests/roms/gamate.

#include "cores/shared/tests/test_machine.h"
#include "devices/video/gamate_video/gamate_video.h"
#include "host/input/binding.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kTestRoms = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/gamate";

constexpr int kFrameCycles = 36'450;
constexpr int kClockHz = 2'216'500;
constexpr int kTimerPeriod = 16'384;

const std::array<const char*, 8> kControls = {"P1 Up", "P1 Down", "P1 Left",   "P1 Right",
                                              "P1 A",  "P1 B",    "P1 Select", "P1 Start"};

const std::vector<std::uint8_t>& test_bios() {
  static const std::vector<std::uint8_t> bytes = cores::testing::read_file(kTestRoms / "gamate.bin");
  return bytes;
}

// A Gamate session whose BIOS is our own test ROM, with its card if asked for.
class TestRig {
public:
  explicit TestRig(bool card) {
    const auto* factory = cores::find_core("gamate");
    REQUIRE(factory != nullptr);
    host::SessionOptions options;
    options.firmware = [](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
      if (id == "gamate.bios") {
        return test_bios();
      }
      return std::nullopt;
    };
    session_ = std::make_unique<host::Session>(*factory, emu::SettingsValues(factory->sync_schema()),
                                               emu::SettingsValues(factory->settings_schema()), options);
    if (card) {
      session_->insert_media(0, cores::testing::read_file(kTestRoms / "cart.bin"), "cart.bin");
    }
  }

  [[nodiscard]] host::Session& session() { return *session_; }

private:
  std::unique_ptr<host::Session> session_;
};

std::string ram_text(host::Session& session) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  auto* ram = domains->find("RAM");
  REQUIRE(ram != nullptr);
  std::string text(static_cast<std::size_t>(ram->size()), '\0');
  for (std::uint64_t at = 0; at < ram->size(); ++at) {
    text[static_cast<std::size_t>(at)] = static_cast<char>(ram->peek(at));
  }
  return text;
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(idle);
  }
}

// The four hex digits the test ROM keeps in its "IRQ xxxx" word.
std::uint64_t irq_count(const std::string& text) {
  const std::size_t at = text.find("IRQ ");
  REQUIRE(at != std::string::npos);
  std::uint64_t count = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    const char digit = text.at(at + 4 + i);
    REQUIRE(((digit >= '0' && digit <= '9') || (digit >= 'A' && digit <= 'F')));
    count = count * 16 + static_cast<std::uint64_t>(digit <= '9' ? digit - '0' : digit - 'A' + 10);
  }
  return count;
}

} // namespace

TEST_CASE("Gamate: our test ROM checks RAM, the card, sound, the timer and the controls", "[gamate]") {
  TestRig rig(true);
  auto& session = rig.session();
  const auto video = session.core().video();
  CHECK(video.width == 160);
  CHECK(video.height == 150);

  // The controls have the machine's names and every one is bound by default.
  const auto bindings = session.factory().default_bindings();
  for (const char* name : kControls) {
    INFO(name);
    REQUIRE(session.controller().find_button(name).has_value());
    REQUIRE(bindings.contains(name));
    CHECK_FALSE(host::Binding::parse(bindings.at(name)).empty());
  }
  // A card of another size is refused.
  CHECK_THROWS(session.insert_media(0, std::vector<std::uint8_t>(0x3000, 0), "bad.bin"));
  CHECK_THROWS(session.insert_media(0, std::vector<std::uint8_t>(0x80001, 0), "big.bin"));

  // Each control is held in turn while the ROM scrolls, sounds its channels and counts interrupts.
  bool left_only = false;
  bool right_only = false;
  bool both = false;
  bool audible = false;
  for (int frame = 0; frame < 700; ++frame) {
    auto input = session.make_input();
    for (std::size_t button = 0; button < kControls.size(); ++button) {
      const int first = 60 + static_cast<int>(button) * 20;
      if (frame >= first && frame < first + 10) {
        input.set_pressed(*session.controller().find_button(kControls[button]), true);
      }
    }
    session.run_frame(input);
    const auto audio = session.core().audio().samples;
    int peak_left = 0;
    int peak_right = 0;
    for (std::size_t at = 0; at + 1 < audio.size(); at += 2) {
      peak_left = std::max(peak_left, std::abs(static_cast<int>(audio[at])));
      peak_right = std::max(peak_right, std::abs(static_cast<int>(audio[at + 1])));
    }
    audible = audible || peak_left > 500 || peak_right > 500;
    left_only = left_only || (peak_left > 500 && peak_right * 8 < peak_left);
    right_only = right_only || (peak_right > 500 && peak_left * 8 < peak_right);
    both = both || (peak_left > 200 && peak_right > 200 && std::abs(peak_left - peak_right) < peak_left);
  }
  CHECK(audible);
  CHECK(left_only);  // channel A, hard left
  CHECK(right_only); // channel B, hard right
  CHECK(both);       // channel C, half in both

  const auto text = ram_text(session);
  std::string printable = text;
  std::replace_if(printable.begin(), printable.end(), [](char c) { return c < ' ' || c > '~'; }, '.');
  INFO(printable);
  CHECK(text.find("RAM OK") != std::string::npos);
  CHECK(text.find("CARD OK") != std::string::npos);
  CHECK(text.find("RAM BAD") == std::string::npos);
  CHECK(text.find("CARD NO") == std::string::npos);
  CHECK(text.find("SEEN FF") != std::string::npos);
  CHECK(text.find("ALL KEYS") != std::string::npos);
  CHECK(text.find("KEYS 00") != std::string::npos);
  CHECK(text.find("SOUND ") != std::string::npos);
  // The timer's interrupt comes every 16,384 cycles. The ROM turns interrupts on once its pattern is drawn, so its
  // count after 700 frames is a little below the whole run's; then it grows at the timer's rate, less at most one that
  // the ROM has not shown yet.
  const std::uint64_t most = 700ULL * kFrameCycles / kTimerPeriod;
  const std::uint64_t tested = irq_count(text);
  CHECK(tested <= most);
  CHECK(tested + 64 > most); // no more than about ten frames of start-up, during which the ROM is deaf to it
  constexpr int kMoreFrames = 160;
  run(session, kMoreFrames);
  const std::uint64_t later = irq_count(ram_text(session));
  const std::uint64_t expected_gain = static_cast<std::uint64_t>(kMoreFrames) * kFrameCycles / kTimerPeriod;
  CHECK(later >= tested + expected_gain - 1);
  CHECK(later <= tested + expected_gain + 1);

  // The picture holds all four of the glass's tones, and no more where the glass isn't slow.
  auto settings = session.settings();
  settings.set("slow_lcd", false);
  session.put_settings(settings);
  run(session, 1);
  const auto now = session.core().video();
  std::set<std::uint32_t> colours;
  for (int y = 0; y < now.height; ++y) {
    const auto row = now.row(y);
    colours.insert(row.begin(), row.end());
  }
  CHECK(colours.size() == 4);
  for (const std::uint32_t colour : devices::GamateVideo::kTones) {
    CHECK(colours.contains(colour));
  }
}

TEST_CASE("Gamate: without a card our test ROM finds none and still runs", "[gamate]") {
  TestRig rig(false);
  run(rig.session(), 80);
  const auto text = ram_text(rig.session());
  CHECK(text.find("RAM OK") != std::string::npos);
  CHECK(text.find("CARD NO") != std::string::npos);
  CHECK(text.find("CARD OK") == std::string::npos);
}

TEST_CASE("Gamate: 600 frames of sound last as long as the frames do", "[gamate]") {
  TestRig rig(true);
  std::uint64_t samples = 0;
  for (int frame = 0; frame < 600; ++frame) {
    auto input = rig.session().make_input();
    rig.session().run_frame(input);
    samples += rig.session().core().audio().frames();
  }
  const std::uint64_t expected = 600ULL * emu::kAudioSampleRate * kFrameCycles / kClockHz;
  CHECK(std::llabs(static_cast<long long>(samples) - static_cast<long long>(expected)) <= 2);
}

TEST_CASE("Gamate: a state saved in play replays to the same picture and sound", "[gamate]") {
  TestRig rig(true);
  auto& session = rig.session();
  const auto play = [&](int first, int last) {
    for (int frame = first; frame < last; ++frame) {
      auto input = session.make_input();
      if (frame % 60 < 8) {
        input.set_pressed(*session.controller().find_button("P1 Right"), true);
      }
      if (frame % 90 < 4) {
        input.set_pressed(*session.controller().find_button("P1 A"), true);
      }
      session.run_frame(input);
    }
  };
  play(0, 350);
  const auto middle = session.save_state();
  play(350, 700);
  const auto digest = session.digest();
  const auto end = session.save_state();
  session.load_state(middle);
  CHECK((session.save_state() == middle));
  play(350, 700);
  CHECK(session.digest() == digest);
  CHECK((session.save_state() == end));
}

TEST_CASE("Gamate: three real cards start and play (local)", "[gamate][local]") {
  const std::filesystem::path cards = cores::testing::kLocalData / "consoles/gamate";
  for (const char* card : {"cubeup/c1001_cubeup.bin", "goldpyra/c1-068.bin", "4in1/c1-401.bin"}) {
    DYNAMIC_SECTION(card) {
      TestMachine machine("gamate", "");
      machine.insert_file("cartridge", cards / card);
      machine.run(600);
      const auto before = machine.picture();
      std::set<std::uint32_t> colours(before.begin(), before.end());
      CHECK(colours.size() >= 2);
      machine.press({"P1 Start"}, 8, 40);
      machine.run(120);
      CHECK(machine.rows_changed(before) > 4);
    }
  }
}

TEST_CASE("Gamate: a real card replays the same in play (local)", "[gamate][local]") {
  TestMachine machine("gamate", "");
  machine.insert_file("cartridge", cores::testing::kLocalData / "consoles/gamate/cubeup/c1001_cubeup.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 120 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Right"};
  });
}
