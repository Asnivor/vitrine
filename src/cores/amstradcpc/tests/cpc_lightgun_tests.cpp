// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcLightPhazerTests: the Trojan Light Phazer latches the CRTC's address under its
// aim (and nothing on a dark screen); the Magnum answers its handshake only with the trigger released; the
// West Phaser's and Gun Stick's sensors are read live from joystick row 9; and Skeet Shoot (local) shoots
// the target aimed at.

#include "cores/amstradcpc/media.h"
#include "cores/amstradcpc/tests/cpc_test_support.h"

using namespace cpc_test;
using cores::cpc::LightGun;
using cores::cpc::Model;
using Code = std::vector<std::uint8_t>;

namespace {

constexpr int kAxisMax = 1024;

Code screen_program(bool lit, bool poll_joystick = false) {
  Code c{0xF3, 0x31, 0xF0, 0xBF};
  for (const auto& [r, v] : std::initializer_list<std::pair<int, int>>{
           {0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 38}, {5, 0}, {6, 25}, {7, 30}, {9, 7}, {12, 0x30}, {13, 0}}) {
    c.insert(c.end(), {0x01, static_cast<std::uint8_t>(r), 0xBC, 0xED, 0x49, 0x01, static_cast<std::uint8_t>(v), 0xBD, 0xED, 0x49});
  }
  c.insert(c.end(), {0x01, 0x89, 0x7F, 0xED, 0x49});
  const std::uint8_t ink = lit ? 0x4B : 0x54;
  for (std::uint8_t pen = 0; pen < 4; ++pen) {
    c.insert(c.end(), {0x01, pen, 0x7F, 0xED, 0x49, 0x0E, ink, 0xED, 0x49});
  }
  c.insert(c.end(), {0x01, 0x10, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  c.insert(c.end(), {0x21, 0x00, 0xC0, 0x11, 0x01, 0xC0, 0x01, 0xFF, 0x3F, 0x36, 0xFF, 0xED, 0xB0});
  if (poll_joystick) {
    // the joystick row as the West Phaser's and Gun Stick's games read it, every read ANDed into &8000
    c.insert(c.end(), {0x01, 0x82, 0xF7, 0xED, 0x49, 0x01, 0x0E, 0xF4, 0xED, 0x49, 0x01, 0xC0, 0xF6, 0xED, 0x49,
                       0x01, 0x00, 0xF6, 0xED, 0x49, 0x01, 0x92, 0xF7, 0xED, 0x49, 0x01, 0x49, 0xF6, 0xED, 0x49,
                       0x06, 0xF4, 0x16, 0xFF, 0xED, 0x78, 0xA2, 0x57, 0x32, 0x00, 0x80, 0x18, 0xF7});
    return c;
  }
  c.insert(c.end(), {0x18, 0xFE});
  return c;
}

int light_pen(const cores::cpc::Machine& m) { return (m.crtc.reg(16) << 8) | m.crtc.reg(17); }

// The display's top-left corner: the first pixel that is not the black border.
std::pair<int, int> display_origin(const cores::cpc::Machine& m) {
  const auto& px = m.monitor.picture();
  const int w = m.monitor.width(), h = m.monitor.height();
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const auto c = px[static_cast<std::size_t>(y * w + x)];
      if (((c >> 16) & 0xFF) > 0x40 && ((c >> 8) & 0xFF) > 0x40 && (c & 0xFF) > 0x40) {
        return {x, y};
      }
    }
  }
  return {-1, -1};
}

} // namespace

TEST_CASE("CPC light gun: the Trojan latches the address under its aim", "[amstradcpc][lightgun]") {
  auto m = boot_cart(screen_program(true), Model::Gx4000, -1, 1, LightGun::Trojan);
  frames(*m, 3);
  const auto [left, top] = display_origin(*m);
  REQUIRE(left >= 0);
  constexpr int kCol = 10, kRow = 12;
  const int bx = left + kCol * 16 + 8, by = top + kRow * 16 + 8;
  m->aim_light_gun(bx * (kAxisMax + 1) / m->monitor.width() + 1, by * (kAxisMax + 1) / m->monitor.height() + 1, kAxisMax);
  frames(*m, 2);
  const int expected = 0x3000 + kRow * 40 + kCol + cores::cpc::Crtc::kLightPenDelayCharacters;
  INFO(std::hex << light_pen(*m) << " expected " << expected);
  CHECK(light_pen(*m) == expected);
}

TEST_CASE("CPC light gun: a dark screen latches nothing", "[amstradcpc][lightgun]") {
  auto m = boot_cart(screen_program(false), Model::Gx4000, -1, 1, LightGun::Trojan);
  m->aim_light_gun(kAxisMax / 2, kAxisMax / 2, kAxisMax);
  frames(*m, 5);
  CHECK(light_pen(*m) == 0);
}

TEST_CASE("CPC light gun: the Magnum answers its handshake only with the trigger released", "[amstradcpc][lightgun]") {
  const Code loop = {0xF3, 0x01, 0xFE, 0xFB, 0x3E, 0x7F, 0xED, 0x79, 0x3E, 0x80, 0xED, 0x79, 0x18, 0xF6};
  const auto run_with = [&](bool held) {
    auto m = boot_cart(loop, Model::Cpc6128, -1, 1, LightGun::Magnum);
    m->aim_light_gun(kAxisMax / 2, kAxisMax / 2, kAxisMax);
    m->gun_trigger = held;
    frames(*m, 3);
    return light_pen(*m);
  };
  CHECK(run_with(false) != 0);
  CHECK(run_with(true) == 0);
}

TEST_CASE("CPC light gun: a joystick gun's sensor is read live from row 9", "[amstradcpc][lightgun]") {
  for (const auto& [gun, bit] : {std::pair{LightGun::WestPhaser, 0x01}, std::pair{LightGun::GunStick, 0x02}}) {
    const auto poll = [&](bool lit) {
      auto m = boot_cart(screen_program(lit, true), Model::Cpc6128, -1, 1, gun);
      m->aim_light_gun(kAxisMax / 2, kAxisMax / 2, kAxisMax);
      frames(*m, 12);  // the fill alone takes more than four frames
      return m->peek(0x8000);
    };
    INFO(static_cast<int>(gun));
    CHECK((poll(true) & bit) == 0);
    CHECK((poll(false) & bit) == bit);
  }
}

TEST_CASE("CPC mouse: its steps and buttons are read from row 9", "[amstradcpc][mouse]") {
  const auto poll = [&](int x, int y, bool left) {
    auto m = boot_cart(screen_program(true, true), Model::Cpc6128, -1, 1, LightGun::None, true);
    m->amx_mouse().move(x, y, left, false, false);
    frames(*m, 12);
    return m->peek(0x8000);
  };
  CHECK((poll(0, 0, false) & 0x7F) == 0x7F);
  CHECK((poll(1000, -1000, true) & 0x7F) == 0x56); // right, up and fire 1
}

TEST_CASE("CPC light gun: Skeet Shoot shoots the target aimed at (local)", "[amstradcpc][lightgun][local]") {
  const auto path = local_dir() / "amstradcpc" / "cart" / "Skeet Shoot (1990)(Trojan).cpr";
  if (!std::filesystem::exists(path)) {
    SKIP("Skeet Shoot not present (local only)");
  }
  // positions in the 768 x 544 picture: the coin on the title, then the menu's targets
  constexpr int kCoinX = 389, kCoinY = 281, kTargetX = 157, kHighScoresY = 151, kStartY = 439;
  const auto shoot = [&](int ty) {
    auto config = config_for(Model::Gx4000);
    config.light_gun = LightGun::Trojan;
    cores::cpc::Machine m(std::move(config));
    m.insert_cartridge(cores::cpc::read_cartridge(read_file(path)));
    m.hard_reset();
    const auto aim = [&](int x, int y) {
      m.aim_light_gun(x * (kAxisMax + 1) / m.monitor.width(), y * (kAxisMax + 1) / m.monitor.height(), kAxisMax);
    };
    // the Trojan's trigger is joystick fire (row 9 bit 4), as the core wires it
    const auto fire = [&] {
      m.gun_trigger = true;
      m.key_status[9 * 8 + 4] = true;
      frames(m, 5);
      m.gun_trigger = false;
      m.key_status[9 * 8 + 4] = false;
    };
    aim(kCoinX, kCoinY);
    frames(m, 900);
    fire();
    frames(m, 400);
    aim(kTargetX, ty);
    frames(m, 5);
    fire();
    frames(m, 350);
    // the high score table is on a pink world map; the game opens on a range under a blue sky
    int pink = 0, sky = 0;
    const auto& px = m.monitor.picture();
    for (const auto c : px) {
      const int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
      pink += r > 200 && g < 80 && b > 60 ? 1 : 0;
      sky += r < 120 && g > 100 && b > 200 ? 1 : 0;
    }
    const auto n = static_cast<int>(px.size());
    UNSCOPED_INFO("target y " << ty << ": pink " << pink << ", sky " << sky << " of " << n);
    return pink > n / 10 ? std::string("high scores") : sky > n / 5 ? std::string("game") : std::string("other");
  };
  CHECK(shoot(kHighScoresY) == "high scores");
  CHECK(shoot(kStartY) == "game");
}
