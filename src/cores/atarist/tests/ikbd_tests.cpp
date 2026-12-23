// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/atarist.h"
#include "cores/atarist/ikbd.h"
#include "host/firmware/firmware_manager.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

namespace vitrine::cores::atarist {
namespace {

constexpr int kFrequency = 8021248;
using Bytes = std::vector<std::uint8_t>;

emu::FirmwareProvider local_firmware() {
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  return manager.provider(atarist_factory().firmware());
}

// A keyboard at the end of its line, and what the computer's end hears.
struct Line {
  Line(const std::string& processor, const std::string& port0) : keyboard(controller, params(processor, port0)) {
    acia.write(0, 0x03);
    acia.write(0, 0x16); // eight bits, one stop, /64, as TOS sets it
    keyboard.reset();
    keyboard.update(emu::InputFrame(controller));
  }

  emu::CoreCreateParams params(const std::string& processor, const std::string& port0) {
    sync.set("keyboard", processor);
    sync.set("port0", port0);
    return {sync, settings, true, local_firmware(), {}};
  }

  // What comes in so many milliseconds.
  Bytes run(int milliseconds) {
    Bytes heard;
    for (int i = 0; i < milliseconds * 200; ++i) {
      keyboard.advance(kFrequency / 200000, kFrequency, acia);
      if ((acia.read(0) & 1) != 0) {
        heard.push_back(acia.read(1));
      }
    }
    return heard;
  }

  Bytes command(std::initializer_list<std::uint8_t> bytes, int milliseconds = 40) {
    Bytes heard;
    for (const auto b : bytes) {
      acia.write(1, b);
      const auto more = run(3);
      heard.insert(heard.end(), more.begin(), more.end());
    }
    const auto more = run(milliseconds);
    heard.insert(heard.end(), more.begin(), more.end());
    return heard;
  }

  Bytes hold(std::initializer_list<const char*> buttons, int milliseconds = 60) {
    emu::InputFrame input(controller);
    for (const auto* b : buttons) {
      input.set_pressed(controller.find_button(b).value(), true);
    }
    keyboard.update(input);
    return run(milliseconds);
  }

  Bytes move(int x, int y, int milliseconds = 60) {
    emu::InputFrame input(controller);
    input.set_axis(controller.find_axis("Mouse X").value(), x);
    input.set_axis(controller.find_axis("Mouse Y").value(), y);
    keyboard.update(input);
    keyboard.update(emu::InputFrame(controller));
    return run(milliseconds);
  }

  emu::SettingsValues sync{atarist_factory().sync_schema()};
  emu::SettingsValues settings{atarist_factory().settings_schema()};
  emu::ControllerDefinition controller{"Atari ST"};
  devices::Mc6850 acia;
  Ikbd keyboard;
};

} // namespace

TEST_CASE("Vitrine's own ST keyboard answers as Atari's ROM does", "[atarist][ikbd]") {
  if (!local_firmware()("atarist.keyboard")) {
    SKIP("The keyboard's ROM isn't here");
  }
  for (const std::string port0 : {"mouse", "joystick"}) {
    Line real("rom", port0), own("protocol", port0);
    REQUIRE(real.keyboard.uses_rom());
    REQUIRE_FALSE(own.keyboard.uses_rom());
    const auto both = [&](const char* what, auto&& act) {
      INFO(port0 << ": " << what);
      const Bytes expected = act(real), got = act(own);
      CHECK(got == expected);
    };
    both("power on", [](Line& l) { return l.run(400); });
    both("reset", [](Line& l) { return l.command({0x80, 0x01}, 400); });
    for (const auto* key :
         {"Key A", "Key F10", "Key Help", "Key Keypad Enter", "Key Right Shift", "Key \\", "Key Up"}) {
      both(key, [&](Line& l) { return l.hold({key}); });
      both("let go", [](Line& l) { return l.hold({}); });
    }
    both("clock set", [](Line& l) { return l.command({0x1B, 0x89, 0x12, 0x31, 0x23, 0x59, 0x59}); });
    both("clock", [](Line& l) { return l.command({0x1C}); });
    both("a new year", [](Line& l) {
      l.run(1200);
      return l.command({0x1C});
    });
    both("fire 1", [](Line& l) { return l.hold({"P1 Fire"}); });
    both("fire 1 up", [](Line& l) { return l.hold({}); });
    both("stick 1", [](Line& l) { return l.hold({"P1 Up", "P1 Left"}); });
    both("stick 1 let go", [](Line& l) { return l.hold({}); });
    if (port0 == "mouse") {
      both("left button", [](Line& l) { return l.hold({"Mouse Left"}); });
      both("both buttons", [](Line& l) { return l.hold({"Mouse Left", "Mouse Right"}); });
      both("no buttons", [](Line& l) { return l.hold({}); });
      both("threshold", [](Line& l) { return l.command({0x0B, 20, 20}); });
      both("short of the threshold", [](Line& l) { return l.move(10, 0); });
      both("over it", [](Line& l) { return l.move(10, 5); });
      both("absolute", [](Line& l) { return l.command({0x09, 0x02, 0x80, 0x01, 0x90}); });
      both("place set", [](Line& l) { return l.command({0x0E, 0, 0, 100, 0, 50}); });
      both("where", [](Line& l) { return l.command({0x0D}); });
      both("moved", [](Line& l) { return l.move(30, -20); });
      both("where then", [](Line& l) { return l.command({0x0D}); });
      both("click", [](Line& l) { return l.hold({"Mouse Right"}); });
      both("click over", [](Line& l) { return l.hold({}); });
      both("where and clicks", [](Line& l) { return l.command({0x0D}); });
      both("bottom up", [](Line& l) { return l.command({0x0F}); });
      both("moved down", [](Line& l) { return l.move(0, 10); });
      both("where from the bottom", [](Line& l) { return l.command({0x0D}); });
      both("top down", [](Line& l) { return l.command({0x10}); });
      both("buttons as keys", [](Line& l) { return l.command({0x07, 0x04}); });
      both("left key", [](Line& l) { return l.hold({"Mouse Left"}); });
      both("left key up", [](Line& l) { return l.hold({}); });
      both("cursor keys", [](Line& l) { return l.command({0x0A, 5, 5}); });
      both("moved as keys", [](Line& l) { return l.move(12, -7, 100); });
      both("mouse off", [](Line& l) { return l.command({0x12}); });
    }
    both("asked", [](Line& l) { return l.command({0x15}); });
    both("asked and quiet", [](Line& l) { return l.hold({"P1 Down", "P1 Fire"}); });
    both("ask", [](Line& l) { return l.command({0x16}); });
    both("events", [](Line& l) {
      l.hold({});
      return l.command({0x14});
    });
    both("pause", [](Line& l) { return l.command({0x13}); });
    both("a key while paused", [](Line& l) {
      auto heard = l.hold({"Key B"});
      const auto more = l.hold({});
      heard.insert(heard.end(), more.begin(), more.end());
      return heard;
    });
    both("resume", [](Line& l) { return l.command({0x11}); });
    for (const int asked : {0x87, 0x88, 0x8B, 0x8C, 0x8F, 0x92, 0x94, 0x9A}) {
      INFO(asked);
      both("status", [&](Line& l) { return l.command({static_cast<std::uint8_t>(asked)}); });
    }
    both("joysticks off", [](Line& l) { return l.command({0x1A}); });
    both("no joystick", [](Line& l) { return l.hold({"P1 Up"}); });
    both("status off", [](Line& l) {
      l.hold({});
      return l.command({0x9A});
    });
  }
}

TEST_CASE("Vitrine's own ST keyboard goes from mode to mode as Atari's ROM does", "[atarist][ikbd]") {
  if (!local_firmware()("atarist.keyboard")) {
    SKIP("The keyboard's ROM isn't here");
  }
  for (const std::string port0 : {"mouse", "joystick"}) {
    for (const Bytes& modes :
         {Bytes{}, Bytes{0x14}, Bytes{0x15}, Bytes{0x12}, Bytes{0x12, 0x14}, Bytes{0x12, 0x15}, Bytes{0x15, 0x08},
          Bytes{0x14, 0x08}, Bytes{0x1A}, Bytes{0x1A, 0x08}, Bytes{0x12, 0x1A}, Bytes{0x15, 0x14}}) {
      std::array<std::vector<Bytes>, 2> heard;
      for (std::size_t own = 0; own < 2; ++own) {
        Line l(own == 1 ? "protocol" : "rom", port0);
        l.run(400);
        for (const auto m : modes) {
          l.command({m});
        }
        auto& h = heard[own];
        h.push_back(l.hold({"Mouse Left"}));
        h.push_back(l.hold({}));
        h.push_back(l.hold({"P2 Fire"}));
        h.push_back(l.hold({}));
        h.push_back(l.hold({"P1 Fire"}));
        h.push_back(l.hold({}));
        h.push_back(l.hold({"P1 Up"}));
        h.push_back(l.hold({"P1 Up", "P1 Fire"}));
        h.push_back(l.hold({}));
        if (port0 == "mouse" || modes == Bytes{0x14}) { // a joystick's switches can look like a step of the mouse
          h.push_back(l.hold({"P2 Up"}));
          h.push_back(l.hold({}));
        }
        for (const std::uint8_t ask : {0x16, 0x88, 0x92, 0x94, 0x9A}) {
          h.push_back(l.command({ask}));
        }
      }
      INFO(port0 << " after " << modes.size() << " commands, the last " << (modes.empty() ? 0 : int{modes.back()}));
      CHECK(heard[1] == heard[0]);
    }
  }
}

TEST_CASE("Vitrine's own ST keyboard watches the joysticks as Atari's ROM does", "[atarist][ikbd]") {
  if (!local_firmware()("atarist.keyboard")) {
    SKIP("The keyboard's ROM isn't here");
  }
  std::array<std::vector<Bytes>, 4> heard;
  for (std::size_t own = 0; own < 2; ++own) {
    Line l(own == 1 ? "protocol" : "rom", "joystick");
    l.run(400);
    // joystick 0 as cursor keys: one every 0.2 seconds for half a second, then every 0.1
    l.command({0x19, 5, 5, 2, 2, 1, 1});
    auto& keys = heard[own];
    keys.push_back(l.hold({"P2 Right"}, 1150));
    keys.push_back(l.hold({}));
    keys.push_back(l.hold({"P2 Fire"}));
    keys.push_back(l.hold({"P1 Fire"}));
    keys.push_back(l.command({0x99}));
    auto& watched = heard[2 + own];
    l.command({0x17, 5});
    watched.push_back(l.hold({"P1 Down", "P2 Fire"}, 1000));
  }
  CHECK(heard[1] == heard[0]);
  // twenty reports a second by Atari's document, two bytes each; the ROM is a little late with each
  CHECK(heard[2][0].size() == 36);
  CHECK(heard[3][0].size() == 40);
  CHECK(Bytes(heard[2][0].end() - 2, heard[2][0].end()) == Bytes(heard[3][0].end() - 2, heard[3][0].end()));
}

} // namespace vitrine::cores::atarist
