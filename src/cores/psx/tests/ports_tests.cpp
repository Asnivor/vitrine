// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/controls.h"
#include "cores/psx/ports.h"
#include "cores/psx/serial.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace {
using namespace vitrine::cores::psx;

std::vector<unsigned> exchange(Ports& ports, unsigned port, std::initializer_list<unsigned> command) {
  ports.deselect();
  std::vector<unsigned> out;
  for (unsigned byte : command) {
    const auto result = ports.transfer(port, byte);
    out.push_back(result.value);
    CHECK(result.ack == (out.size() < command.size()));
  }
  return out;
}

TEST_CASE("PlayStation SIO0 DSR stays low for the acknowledgement pulse", "[psx][psxports]") {
  Serial serial;
  Ports ports;
  Interrupts interrupts;
  ports.pads[1].kind = Pad::Kind::Digital;
  serial.attach(ports);
  serial.write(Serial::kBaud, 136u << 16, 0xffff0000, interrupts);
  serial.write(Serial::kMode, 0x3003000d, ~0u, interrupts);
  serial.write(Serial::kData, 1, 255, interrupts);
  serial.advance(1088 + 337, interrupts);
  CHECK(serial.read(Serial::kData, 1) == 0xffffffff);
  CHECK(interrupts.status() == 0);
  serial.advance(1, interrupts);
  CHECK((serial.read(Serial::kStatus, 4) & 0x280) == 0x280);
  CHECK(interrupts.status() == 128);
  serial.advance(100, interrupts);
  serial.write(Serial::kMode, 0x30130000, 0xffff0000, interrupts);
  serial.write(Serial::kData, 0x42, 255, interrupts);
  serial.advance(1088, interrupts);
  CHECK((serial.read(Serial::kData, 1) & 255) == 0x41);
}

TEST_CASE("PlayStation DualShock config, lock and motor mapping", "[psx][psxports]") {
  Ports ports;
  auto& pad = ports.pads[0];
  pad.kind = Pad::Kind::DualShock;
  pad.buttons = 0x400a;
  pad.sticks = {8, 250, 112, 33};
  CHECK(exchange(ports, 0, {1, 0x42, 0, 0, 0}) == std::vector<unsigned>{255, 0x41, 0x5a, 0xf7, 0xbf});
  exchange(ports, 0, {1, 0x43, 0, 1, 0});
  CHECK(pad.config);
  exchange(ports, 0, {1, 0x44, 0, 1, 3, 0, 0, 0, 0});
  CHECK(exchange(ports, 0, {1, 0x45, 0, 0, 0, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 0xf3, 0x5a, 1, 2, 1, 2, 1, 0});
  exchange(ports, 0, {1, 0x4d, 0, 0, 1, 255, 255, 255, 255});
  exchange(ports, 0, {1, 0x43, 0, 0, 0, 0, 0, 0, 0});
  pad.toggle(true);
  CHECK(pad.analog);
  CHECK(exchange(ports, 0, {1, 0x42, 0, 1, 123, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 0x73, 0x5a, 0xf5, 0xbf, 8, 250, 112, 33});
  CHECK(pad.small == 1);
  CHECK(pad.large == 123);
}

TEST_CASE("PlayStation mouse, guns, steering and flight controls", "[psx][psxports]") {
  Ports ports;
  auto& pad = ports.pads[1];
  pad.kind = Pad::Kind::Mouse;
  pad.buttons = 0x800;
  pad.sticks = {255, 4};
  CHECK(exchange(ports, 1, {1, 0x42, 0, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 0x12, 0x5a, 255, 0xf4, 255, 4});
  pad.kind = Pad::Kind::Guncon;
  pad.buttons = 0x2000;
  pad.x = 321;
  pad.y = 78;
  CHECK(exchange(ports, 1, {1, 0x42, 0, 0, 0, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 0x63, 0x5a, 255, 0xdf, 65, 1, 78, 0});
  pad.kind = Pad::Kind::Justifier;
  pad.buttons = 0x8000;
  CHECK(exchange(ports, 1, {1, 0x42, 0, 16, 0}) == std::vector<unsigned>{255, 0x31, 0x5a, 255, 127});
  CHECK(pad.light);
  pad.kind = Pad::Kind::Negcon;
  pad.sticks = {120, 235, 45, 0};
  CHECK(exchange(ports, 1, {1, 0x42, 0, 0, 0, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 0x23, 0x5a, 255, 255, 120, 235, 45, 0});
  pad.kind = Pad::Kind::Joystick;
  CHECK(pad.id() == 0x53);
  pad.kind = Pad::Kind::DualAnalog;
  for (unsigned id : {0x73, 0x53, 0x41}) {
    pad.toggle(true);
    CHECK(pad.id() == id);
    pad.toggle(false);
  }
}

TEST_CASE("PlayStation pad: the left stick steers while Analog is off", "[psx][psxports]") {
  vitrine::emu::SettingsSchema schema;
  Controls::settings(schema);
  Ports ports;
  vitrine::emu::ControllerDefinition definition("PlayStation");
  Controls controls;
  controls.connect(ports, definition, vitrine::emu::SettingsValues(schema));
  vitrine::emu::InputFrame input(definition);
  constexpr unsigned kUp = 0x10, kRight = 0x20;
  controls.sample(ports, input, false);
  CHECK(ports.pads[0].buttons == 0);
  input.set_axis(*definition.find_axis("P1 Left Stick X"), 255);
  input.set_axis(*definition.find_axis("P1 Left Stick Y"), 20);
  controls.sample(ports, input, false);
  CHECK(ports.pads[0].buttons == (kUp | kRight));
  ports.pads[0].analog = true;
  controls.sample(ports, input, false);
  CHECK(ports.pads[0].buttons == 0);

  // The Xbox button is the menu's, and both sticks pushed in are Analog
  for (const auto& [control, binding] : Controls::bindings()) {
    CHECK(binding.find("Guide") == std::string::npos);
  }
  CHECK(Controls::bindings().at("P1 Analog") == "Tab, Pad1 LStick+Pad1 RStick");
}

TEST_CASE("PlayStation multitaps return four eight-byte slots per port", "[psx][psxports]") {
  Ports ports;
  ports.multitap.fill(true);
  for (unsigned i = 0; i < 8; ++i) {
    ports.pads[i].kind = Pad::Kind::Dance;
    ports.pads[i].buttons = 256u << i;
  }
  for (unsigned port : {0, 1}) {
    ports.deselect();
    CHECK(ports.transfer(port, 1).ack);
    CHECK(ports.transfer(port, 0x42).value == 0x80);
    CHECK(ports.transfer(port, 1).value == 0x5a);
    for (unsigned i = 0; i < 32; ++i) {
      auto result = ports.transfer(port, i % 8 == 0 ? 0x42 : 0);
      CHECK(result.ack == (i < 31));
      if (i % 8 == 3) {
        CHECK(result.value == (255u ^ (1u << (port + 2 * (i / 8)))));
      }
    }
  }
}

TEST_CASE("PlayStation card checksum, invalid sectors and mid-write replay", "[psx][psxports]") {
  Ports ports;
  ports.present.fill(true);
  Ports::format(ports.cards[1]);
  CHECK(ports.cards[1][0] == 'M');
  CHECK(ports.cards[1][127] == 14);
  CHECK(exchange(ports, 1, {129, 'S', 0, 0, 0, 0, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 8, 0x5a, 0x5d, 0x5c, 0x5d, 4, 0, 0, 128});
  ports.deselect();
  const auto send = [&](unsigned value) { return ports.transfer(1, value).value; };
  for (unsigned value : {129, 87, 0, 0, 1, 2}) {
    send(value);
  }
  for (unsigned value = 0; value < 64; ++value) {
    send(value);
  }
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  ports.sync_state(writer);
  for (unsigned checksum : {0, 3}) {
    auto reader = vitrine::emu::StateArchive::reader(state);
    ports.sync_state(reader);
    reader.finish();
    for (unsigned value = 64; value < 128; ++value) {
      send(value);
    }
    CHECK(send(checksum) == 127);
    CHECK(send(0) == 0x5c);
    CHECK(send(0) == 0x5d);
    CHECK(send(0) == (checksum ? 0x47u : 0x4eu));
    CHECK(ports.cards[1][258 * 128 + 37] == (checksum ? 37 : 0));
  }
  ports.deselect();
  for (unsigned value : {129, 82, 0, 0, 1, 2, 0, 0}) {
    send(value);
  }
  CHECK(send(0) == 1);
  CHECK(send(0) == 2);
  for (unsigned i = 0; i < 128; ++i) {
    CHECK(send(0) == i);
  }
  CHECK(send(0) == 3);
  CHECK(send(0) == 0x47);
  CHECK(exchange(ports, 1, {129, 'R', 0, 0, 4, 0, 0, 0, 0, 0}) ==
        std::vector<unsigned>{255, 0, 0x5a, 0x5d, 0, 4, 0x5c, 0x5d, 255, 255});
}

} // namespace
