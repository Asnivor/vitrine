// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Psion Organisers: the gate array's counter, and the machines themselves with their own ROMs and with Datapaks.

#include "cores/psion2/control_chip.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::psion2::ControlChip;
using cores::testing::TestMachine;

const std::filesystem::path kPacks = cores::testing::kLocalData / "ukhand/psion-packs";

// What the display says, by the dots of the character generator: cells of six by nine from four dots in.
std::string screen(TestMachine& machine, const std::vector<std::uint8_t>& font) {
  constexpr int kMargin = 4;
  constexpr int kWidth = 6;
  constexpr int kHeight = 9;
  constexpr std::size_t kFontRows = 16;
  const auto video = machine.session().core().video();
  const auto pixel = [&](int x, int y) { return video.pixels[static_cast<std::ptrdiff_t>(y) * video.pitch + x]; };
  std::string text;
  for (int top = kMargin; top + 8 <= video.height; top += kHeight) {
    for (int left = kMargin; left + 5 <= video.width; left += kWidth) {
      char found = '?';
      for (int code = 0x20; code < 0x7F && found == '?'; ++code) {
        bool same = true;
        for (int row = 0; row < 7 && same; ++row) { // the eighth has the cursor
          int dots = 0;
          for (int x = 0; x < 5; ++x) {
            dots = dots * 2 + (pixel(left + x, top + row) != video.pixels[0] ? 1 : 0);
          }
          same = dots == (font[static_cast<std::size_t>(code) * kFontRows + static_cast<std::size_t>(row)] & 0x1F);
        }
        found = same ? static_cast<char>(code) : found;
      }
      text += found;
    }
    text += '\n';
  }
  return text;
}

std::vector<std::uint8_t> font_of(const std::string& model) {
  const char* name = model.starts_with("LZ") ? "psion_lz_charset.bin" : "hd44780_a00.bin";
  const auto path = cores::testing::kLocalData / "firmware/psion2" / name;
  if (!std::filesystem::exists(path)) {
    SKIP("Local firmware is missing: " << name);
  }
  return cores::testing::read_file(path);
}

} // namespace

TEST_CASE("Psion Organiser: the counter picks the keys' rows and wakes the machine", "[psion2]") {
  constexpr int kTick = 1000;
  ControlChip chip(kTick);
  chip.power_on();
  chip.reset_counter();
  CHECK(chip.rows() == 0);
  for (int count = 0; count < 0x7E; ++count) {
    chip.clock_counter();
  }
  CHECK(chip.rows() == 0x7E);

  chip.reset_counter();
  chip.set_interrupts(true);
  CHECK_FALSE(chip.advance(kTick - 1));
  CHECK(chip.advance(1)); // to the processor
  CHECK(chip.rows() == 0);
  chip.set_interrupts(false);
  for (int second = 0; second < 0x7FF; ++second) {
    CHECK_FALSE(chip.advance(kTick)); // to the counter
  }
  CHECK_FALSE(chip.overflow());
  static_cast<void>(chip.advance(kTick));
  CHECK(chip.overflow());
}

TEST_CASE("Psion Organiser: every model starts (local)", "[psion2][local]") {
  for (const char* model : {"CM", "XP", "LA", "LZ", "LZ64", "ORG1"}) {
    DYNAMIC_SECTION(model) {
      const auto font = font_of(model);
      TestMachine machine("psion2", model);
      cores::testing::check_controls(machine);
      machine.run(300);
      machine.press({"Key On"}, 10, 150);
      INFO(screen(machine, font));
      CHECK(machine.lit_pixels() > 20);
    }
  }
}

TEST_CASE("Psion Organiser: states replay with new Datapaks fitted (local)", "[psion2][local]") {
  TestMachine machine("psion2", "LZ64", {{"packb", std::string("eprom128")}, {"packc", std::string("ram32")}});
  machine.run(300);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    if (frame % 30 < 6) {
      return {frame % 60 < 30 ? "Key Exe" : "Key Down"};
    }
    return {};
  });
}

TEST_CASE("Psion Organiser: the battery keeps the machine as it was (local)", "[psion2][local]") {
  TestMachine machine("psion2", "XP");
  machine.run(400);
  const auto kept = machine.session().save_ram();
  REQUIRE(kept.has_value());
  const auto picture = machine.picture();
  TestMachine again("psion2", "XP");
  again.session().load_save_ram(*kept);
  CHECK((again.session().save_ram() == kept));
  again.run(1);
  CHECK(again.rows_changed(picture) <= 9);                             // no more than a cursor
  again.session().load_save_ram(std::vector<std::uint8_t>(100, 0x55)); // not one of its own: it starts afresh
  again.run(100);
}

TEST_CASE("Psion Organiser: packs start by what is typed for them (local)", "[psion2][local]") {
  struct Pack {
    const char* model;
    const char* file;
    const char* shown;
  };
  for (const auto& pack : {Pack{"ORG1", "organiser1/mathspac/maths.op1", "PROG:"},
                           Pack{"XP", "organiser2/gamesorg/hvgo02.opk", "MASH MUSIC EYE"},
                           Pack{"LZ", "organiser2/gamesorg/hvgo02.opk", "MASH MUSIC EYE"},
                           Pack{"XP", "organiser2/maths/maths.opk", "OLVE INTEGRATE"},
                           Pack{"LZ64", "organiser2/maths/maths.opk", "OLVE INTEGRATE"}}) {
    DYNAMIC_SECTION(pack.model << " " << pack.file) {
      TestMachine machine("psion2", pack.model);
      const auto font = font_of(pack.model);
      const auto path = kPacks / pack.file;
      if (!std::filesystem::exists(path)) {
        SKIP("Local software is missing: " << path.string());
      }
      machine.insert_file("b", path);
      emu::SettingsValues sync(machine.session().factory().sync_schema());
      sync.set("model", std::string(pack.model));
      const auto script = host::loading_script(machine.session().factory(), sync, path.filename().string(),
                                               cores::testing::read_file(path));
      host::Typist typist(machine.session().core(), "psion2");
      typist.type(script);
      constexpr int kMostFrames = 2000;
      for (int frame = 0; frame < kMostFrames && typist.busy(); ++frame) {
        auto input = machine.session().make_input();
        typist.fill(input);
        machine.session().run_frame(input);
      }
      const bool shown =
          machine.run_until([&] { return screen(machine, font).find(pack.shown) != std::string::npos; }, 300);
      INFO(screen(machine, font));
      CHECK(shown);
    }
  }
}
