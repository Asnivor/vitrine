// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/svision_lcd/svision_lcd.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

using vitrine::devices::SvisionLcd;

namespace {

constexpr int kLineClocks = 246;

struct Screen {
  SvisionLcd lcd;
  std::array<std::uint8_t, SvisionLcd::kVideoRamSize> ram{};
  std::vector<std::uint32_t> picture = std::vector<std::uint32_t>(SvisionLcd::kWidth * SvisionLcd::kHeight);

  Screen() {
    lcd.reset();
    set(160, 160, 0, 0);
    lcd.set_display_on(true);
    lcd.restart();
  }
  void set(int x_size, int y_size, int x, int y) {
    lcd.write_register(SvisionLcd::XSize, static_cast<std::uint8_t>(x_size));
    lcd.write_register(SvisionLcd::YSize, static_cast<std::uint8_t>(y_size));
    lcd.write_register(SvisionLcd::XScroll, static_cast<std::uint8_t>(x));
    lcd.write_register(SvisionLcd::YScroll, static_cast<std::uint8_t>(y));
  }
  void run(int clocks) {
    for (int i = 0; i < clocks; ++i) {
      lcd.tick(ram);
    }
    lcd.render(picture);
  }
  // The shade of a dot, 0 to 3.
  [[nodiscard]] int at(int x, int y) const {
    const auto colour = picture[static_cast<std::size_t>(y) * SvisionLcd::kWidth + static_cast<std::size_t>(x)];
    for (int shade = 0; shade < 4; ++shade) {
      if (SvisionLcd::kGreys[static_cast<std::size_t>(shade)] == colour) {
        return shade;
      }
    }
    return -1;
  }
};

} // namespace

TEST_CASE("Supervision LCD: two bits a dot, the first in the low bits, scrolled across the bytes", "[svision_lcd]") {
  const auto screen = std::make_unique<Screen>();
  screen->ram[0] = 0xE4; // 0, 1, 2, 3
  screen->ram[1] = 0x1B; // 3, 2, 1, 0
  screen->run(kLineClocks * 160);
  CHECK(screen->at(0, 0) == 0);
  CHECK(screen->at(1, 0) == 1);
  CHECK(screen->at(2, 0) == 2);
  CHECK(screen->at(3, 0) == 3);
  CHECK(screen->at(4, 0) == 3);
  screen->set(160, 160, 3, 0);
  screen->run(kLineClocks * 160);
  CHECK(screen->at(0, 0) == 3);
  CHECK(screen->at(1, 0) == 3);
  CHECK(screen->at(2, 0) == 2);
}

TEST_CASE("Supervision LCD: a line is 246 clocks, and a field starts with the Y scroll", "[svision_lcd]") {
  const auto screen = std::make_unique<Screen>();
  screen->ram.fill(0xFF);
  screen->run(kLineClocks - 1);
  CHECK(screen->at(0, 0) == 0);
  screen->run(1);
  CHECK(screen->at(0, 0) == 3);
  CHECK(screen->at(0, 1) == 0);
  screen->run(kLineClocks * 159);
  CHECK(screen->at(159, 159) == 3);

  // A scroll written in the middle of a field: across at once, down at the next field.
  screen->ram.fill(0);
  screen->ram[SvisionLcd::kLineBytes * 5] = 0x55;
  screen->run(kLineClocks);
  screen->set(160, 160, 0, 5);
  screen->run(kLineClocks * 159);
  CHECK(screen->at(0, 5) == 1);
  screen->run(kLineClocks);
  CHECK(screen->at(0, 0) == 1);
}

TEST_CASE("Supervision LCD: the control register's write starts the scan again", "[svision_lcd]") {
  const auto screen = std::make_unique<Screen>();
  screen->run(kLineClocks * 80 + 100);
  screen->ram.fill(0xFF);
  screen->lcd.restart();
  screen->run(kLineClocks);
  CHECK(screen->at(0, 0) == 3);
  CHECK(screen->at(0, 80) == 0);
}

TEST_CASE("Supervision LCD: the 170th line wraps to the start, and only that one", "[svision_lcd]") {
  const auto screen = std::make_unique<Screen>();
  screen->ram[0] = 0x55;
  screen->ram[0x10] = 0xAA;
  screen->set(160, 160, 0, 169);
  screen->lcd.restart();
  screen->run(kLineClocks * 160);
  CHECK(screen->at(0, 1) == 1);
  screen->set(160, 160, 0, 170);
  screen->lcd.restart();
  screen->run(kLineClocks * 160);
  CHECK(screen->at(0, 0) == 1);
  // From line 171 on the address only wraps with the 8K, sixteen bytes into it.
  screen->set(160, 160, 0, 171);
  screen->lcd.restart();
  screen->run(kLineClocks * 160);
  CHECK(screen->at(0, 0) == 2);
}

TEST_CASE("Supervision LCD: sizes other than 160", "[svision_lcd]") {
  const auto screen = std::make_unique<Screen>();
  screen->ram.fill(0xFF);
  screen->run(kLineClocks * 160);
  // Narrower: the glass keeps the columns on the right. The size counts in fours.
  screen->ram.fill(0);
  screen->set(83, 160, 0, 0);
  screen->lcd.restart();
  screen->run((80 + 4) / 4 * 6 * 160);
  CHECK(screen->at(79, 10) == 0);
  CHECK(screen->at(80, 10) == 3);
  // Shorter: the rows below repeat the ones above.
  screen->ram[SvisionLcd::kLineBytes * 3] = 0x02;
  screen->set(160, 100, 0, 0);
  screen->lcd.restart();
  screen->run(kLineClocks * 100);
  CHECK(screen->at(0, 3) == 2);
  CHECK(screen->at(0, 103) == 2);
  // Wider than 195: every other line of the memory.
  screen->set(196, 160, 0, 0);
  screen->ram[SvisionLcd::kLineBytes * 6] = 0x01;
  screen->lcd.restart();
  screen->run((196 + 4) / 4 * 6 * 160);
  CHECK(screen->at(0, 3) == 1);
}

TEST_CASE("Supervision LCD: switched off it is blank", "[svision_lcd]") {
  const auto screen = std::make_unique<Screen>();
  screen->ram.fill(0xFF);
  screen->run(kLineClocks * 160);
  screen->lcd.set_display_on(false);
  screen->run(kLineClocks * 160);
  CHECK(screen->at(0, 0) == 0);
  CHECK(screen->at(159, 159) == 0);
}

TEST_CASE("Supervision LCD: a state saved in the middle of a field goes on the same", "[svision_lcd]") {
  const auto first = std::make_unique<Screen>();
  for (std::size_t i = 0; i < first->ram.size(); ++i) {
    first->ram[i] = static_cast<std::uint8_t>(i * 7);
  }
  first->set(160, 160, 37, 51);
  first->run(kLineClocks * 90 + 17);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first->lcd.sync_state(writer);
  const auto second = std::make_unique<Screen>();
  second->ram = first->ram;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second->lcd.sync_state(reader);
  first->run(1000);
  second->run(1000);
  CHECK(first->picture == second->picture);
}
