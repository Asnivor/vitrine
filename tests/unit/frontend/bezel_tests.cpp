// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/lcdgames/games.h"
#include "frontend/bezel.h"
#include "frontend/handheld_bezels.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace cores = vitrine::cores;
using namespace vitrine::frontend;

TEST_CASE("A bezel fits its case in the window with the picture inside", "[frontend][bezel]") {
  const Rect room{0, 0, 1600, 1000};
  for (const auto& m : kBezelModels) {
    INFO(m.id);
    const auto l = fit_bezel(m, 352, 288, room, false, BezelFit::Case);
    REQUIRE(l.screen.w > 0);
    // the case fits, and the picture keeps its aspect inside it
    CHECK(l.device.x >= room.x);
    CHECK(l.device.y >= room.y);
    CHECK(l.device.x + l.device.w <= room.x + room.w + 1);
    CHECK(l.device.y + l.device.h <= room.y + room.h + 1);
    CHECK(l.screen.x > l.device.x);
    CHECK(l.screen.y > l.device.y);
    CHECK(l.screen.x + l.screen.w < l.device.x + l.device.w);
    CHECK(l.screen.y + l.screen.h < l.device.y + l.device.h);
    CHECK(std::abs(l.screen.w * 288 - l.screen.h * 352) <= 352);
  }
}

TEST_CASE("Each bezel's surround encloses its screen and its details sit on the case", "[frontend][bezel]") {
  std::vector<BezelModel> models(std::begin(kBezelModels), std::end(kBezelModels));
  const auto handhelds = handheld_bezels();
  models.insert(models.end(), handhelds.begin(), handhelds.end());
  for (const auto& m : models) {
    INFO(m.id);
    const float down = 1.0f + m.top + m.bottom;
    const float across = 1.0f + m.left + m.right;
    // the screen's edges in case units
    const float screen_top = m.top / down;
    const float screen_bottom = (m.top + 1.0f) / down;
    const float screen_left = m.left / across;
    const float screen_right = (m.left + 1.0f) / across;
    CHECK(m.recess_top < screen_top);
    CHECK(m.recess_bottom > screen_bottom);
    CHECK(m.recess_x < screen_left);
    CHECK(1.0f - (m.recess_right >= 0 ? m.recess_right : m.recess_x) > screen_right);
    CHECK(m.shapes.size() <= kMaxBezelShapes);
    for (const auto& s : m.shapes) {
      CHECK(s.x0 >= 0.0f);
      CHECK(s.x1 <= 1.0f);
      CHECK(s.y0 >= 0.0f);
      CHECK(s.y1 <= 1.0f);
      CHECK(s.x0 < s.x1);
      CHECK(s.y0 < s.y1);
    }
    for (const auto& l : m.labels) {
      CHECK(l.x >= 0.0f);
      CHECK(l.x <= 1.0f);
      // lettering is on the chin, below the picture, in a column of controls beside it on either side, or on the case above the surround
      CHECK((l.y > screen_bottom || l.x > screen_right || l.x < screen_left || l.y < m.recess_top));
      CHECK(l.y < 1.0f);
    }
  }
  CHECK(find_bezel("ctm644") != nullptr);
  CHECK(find_bezel("off") == nullptr);
}

TEST_CASE("Every LCD game's case is a game's, and a folding one's hinge is between its screens", "[frontend][bezel]") {
  std::vector<cores::lcdgames::Game> games;
  for (const auto list : {cores::lcdgames::nintendo_games(), cores::lcdgames::other_games()}) {
    games.insert(games.end(), list.begin(), list.end());
  }
  for (const auto& m : handheld_bezels()) {
    INFO(m.id);
    const auto game = std::ranges::find(games, std::string_view(m.id), &cores::lcdgames::Game::id);
    REQUIRE(game != games.end());
    CHECK((m.hinge > 0) == (game->panes.size() == 2));
    CHECK(m.side_by_side == game->side_by_side);
    if (m.hinge > 0) {
      // The core gives both screens the same width (or height), 16 pixels round them and 24 between
      const auto length = [&](const cores::lcdgames::Pane& pane) {
        return m.side_by_side ? 480 * pane.width / pane.height : 720 * pane.height / pane.width;
      };
      const int first = length(game->panes[0]);
      const int all = first + length(game->panes[1]) + 24 + 32;
      CHECK(std::abs(m.hinge * static_cast<float>(all) - static_cast<float>(16 + first + 12)) < 1.0f);
    }
  }
  for (const auto& game : cores::lcdgames::nintendo_games()) {
    INFO(game.id);
    CHECK((handheld_bezel(game.id) != nullptr || game.id == "bassmate")); // its case isn't drawn yet
  }
}

TEST_CASE("No bezel has a maker's name on it", "[frontend][bezel]") {
  std::vector<BezelModel> models(std::begin(kBezelModels), std::end(kBezelModels));
  const auto handhelds = handheld_bezels();
  models.insert(models.end(), handhelds.begin(), handhelds.end());
  for (const auto& m : models) {
    INFO(m.id);
    for (const auto& label : m.labels) {
      std::string text(label.text);
      INFO(text);
      std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
      for (const char* maker :
           {"acorn",    "amstrad",  "apple",       "atari",   "cambridge",   "canon",      "commodore", "digital",
            "epson",    "gce",      "ibm",         "kaypro",  "konami",      "microvitec", "milton",    "nec",
            "nintendo", "olivetti", "osborne",     "philips", "sharp",       "sinclair",   "sony",      "tandy",
            "tatung",   "tiger",    "radio shack", "vectrex", "game & watch"}) {
        CHECK(text.find(maker) == std::string::npos);
      }
    }
  }
}

TEST_CASE("Picture first: the picture as large as the window allows, the case running off", "[frontend][bezel]") {
  const Rect room{0, 0, 1600, 1000};
  for (const auto& m : kBezelModels) {
    INFO(m.id);
    const auto whole = fit_bezel(m, 352, 288, room, false, BezelFit::Case);
    const auto l = fit_bezel(m, 352, 288, room, false, BezelFit::Picture);
    CHECK(l.screen.h > whole.screen.h);
    // the picture fills the window's height but for its band of surround, and is centred
    CHECK(l.screen.h >= static_cast<int>(1000 / (1.0f + 2.0f * kBezelPictureFrame)) - 1);
    CHECK(std::abs((l.screen.y - room.y) - (room.y + room.h - l.screen.y - l.screen.h)) <= 1);
    // the case still sits where it should around it
    CHECK(l.screen.x - l.device.x == static_cast<int>(static_cast<float>(l.screen.w) * m.left + 0.5f));
  }
}

TEST_CASE("Picture and chin: between the two, with the whole chin in the window", "[frontend][bezel]") {
  const Rect room{0, 0, 1600, 1000};
  for (const auto& m : kBezelModels) {
    INFO(m.id);
    const auto whole = fit_bezel(m, 352, 288, room, false, BezelFit::Case);
    const auto first = fit_bezel(m, 352, 288, room, false, BezelFit::Picture);
    const auto chin = fit_bezel(m, 352, 288, room, false, BezelFit::Chin);
    CHECK(chin.screen.h >= whole.screen.h);
    CHECK(chin.screen.h <= first.screen.h);
    CHECK(chin.device.y + chin.device.h <= room.y + room.h + 1);  // the case's foot is in view
    CHECK(chin.screen.y >= room.y);                               // and the picture's top
  }
}

TEST_CASE("With integer scaling the bezel's picture is a whole multiple", "[frontend][bezel]") {
  const auto* tv = find_bezel("tv");
  REQUIRE(tv != nullptr);
  const auto l = fit_bezel(*tv, 352, 288, {0, 0, 1920, 1080}, true);
  CHECK(l.screen.w % 352 == 0);
  CHECK(l.screen.h % 288 == 0);
}

TEST_CASE("Picture and chin scales smoothly even with integer scaling", "[frontend][bezel]") {
  // Kept to whole multiples it came out the same as the whole case at common window sizes (the
  // user's report, a 1920-wide window with the keyboard docked: both 2x).
  const auto* tv = find_bezel("tv");
  REQUIRE(tv != nullptr);
  const Rect room{0, 0, 1460, 1137};
  const auto chin = fit_bezel(*tv, 352, 296, room, true, BezelFit::Chin);
  const auto smooth = fit_bezel(*tv, 352, 296, room, false, BezelFit::Chin);
  const auto whole = fit_bezel(*tv, 352, 296, room, true, BezelFit::Case);
  CHECK(chin.screen.w == smooth.screen.w);
  CHECK(chin.screen.h == smooth.screen.h);
  CHECK(chin.screen.h > whole.screen.h);
  CHECK(chin.device.y + chin.device.h <= room.y + room.h + 1);
  // the others keep to whole multiples
  CHECK(whole.screen.h % 296 == 0);
  CHECK(fit_bezel(*tv, 352, 296, room, true, BezelFit::Picture).screen.h % 296 == 0);
}

TEST_CASE("Every colour monitor's bezel has its tube's mask; the monochrome ones none", "[frontend][bezel]") {
  for (const auto& m : kBezelModels) {
    INFO(m.id);
    const std::string_view id = m.id;
    if (id == "gt65" || id == "bwtv" || id == "applemonitor2" || id == "applemonitor2c" || id == "pet2001" ||
        id == "cbm" || id == "cbm8032" || id == "pcw8256" || id == "pcw8512" || id == "pcw9512" || id == "sm124" ||
        id == "macintosh" || id == "macplus" || id == "macse" || id == "macclassic" || id == "ibm5151" ||
        id == "vr201" || id == "lisa" || id.starts_with("osborne") || id.starts_with("kaypro") || id == "qx10" ||
        id == "m20" || id == "vectrex") {
      CHECK(m.tube.mask == BezelTube::None);  // a monochrome tube
      continue;
    }
    if (id == "z88" || id == "m100" || id == "t102" || id == "t200" || id == "m10" || id == "pc8201" || id == "hx20" ||
        id == "nc100" || id == "nc200" || id == "px8" || id == "px4" || id == "x07" ||
        id == "stacy" || id == "macportable" || id == "powerbook100") {
      CHECK(m.tube.mask == BezelTube::Lcd);
      continue;
    }
    CHECK(m.tube.mask != BezelTube::None);
    // a 13" or 14" tube: a TV-grade mask (about 0.65 mm) to a computer monitor's (0.42 mm), or a multiscan
    // monitor's finer one (the 1950's 0.31 mm, the 1960's 0.28 mm, the 15" CZ-603D's 0.39 mm)
    CHECK(m.tube.triads_across >= 300.0f);
    CHECK(m.tube.triads_across <= (id == "c1950" || id == "c1960" || id == "cz603d" || id == "ibm5154" || id == "vga14" ? 800.0f : 600.0f));
    CHECK(m.tube.strength > 0.0f);
    CHECK(m.tube.strength <= 0.5f);
  }
}
