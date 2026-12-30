// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The WonderSwans with their cartridges (local). Their own test cartridge is in tests/roms/wonderswan.

#include "cores/shared/tests/test_machine.h"
#include "cores/wonderswan/cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using cores::wonderswan::Cartridge;

namespace {

const std::filesystem::path kOurs = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/wonderswan/wonderswan.ws";
const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/wswan/unpacked";
const TestMachine::Sync kAtOnce = {{"boot_rom", false}};

// Each byte is the number of its bank.
std::vector<std::uint8_t> banks(std::size_t size, std::uint8_t memory, std::uint8_t mapper) {
  std::vector<std::uint8_t> image(size);
  for (std::size_t at = 0; at < size; ++at) {
    image[at] = static_cast<std::uint8_t>(at >> 16);
  }
  image[size - 5] = memory;
  image[size - 4] = 0x04;
  image[size - 3] = mapper;
  return image;
}

} // namespace

TEST_CASE("WonderSwan cartridge: its banks and its RAM", "[wonderswan]") {
  Cartridge cartridge;
  cartridge.insert(banks(0x200000, 0x03, 0));
  cartridge.power_on();
  CHECK(cartridge.read(0x20000, true) == 0x1F);
  CHECK(cartridge.read(0x40000, true) == 0x14);
  cartridge.out(0xC2, 5, 0);
  cartridge.out(0xC3, 6, 0);
  cartridge.out(0xC0, 0, 0);
  CHECK(cartridge.read(0x20000, true) == 5);
  CHECK(cartridge.read(0x30000, true) == 6);
  CHECK(cartridge.read(0x40000, true) == 4);
  cartridge.out(0xC1, 0, 0);
  cartridge.write(0x10010, 0x77);
  cartridge.out(0xC1, 1, 0);
  CHECK(cartridge.read(0x10010, true) == 0);
  cartridge.out(0xC1, 2, 0); // there are two
  CHECK(cartridge.read(0x10010, true) == 0x77);
  CHECK(cartridge.kept().size() == 0x20000);
}

TEST_CASE("WonderSwan cartridge: one of an odd size ends at the top", "[wonderswan]") {
  auto image = banks(0x30000, 0, 0);
  Cartridge cartridge;
  cartridge.insert(image);
  cartridge.power_on();
  CHECK(cartridge.read(0xE0000, true) == 1);
  CHECK(cartridge.read(0xC0000, true) == 0xFF);
}

TEST_CASE("WonderSwan cartridge: the KARNAK's timer", "[wonderswan]") {
  Cartridge cartridge;
  cartridge.insert(banks(0x10000, 0, 0));
  cartridge.power_on();
  cartridge.out(0xD6, 0x80 | 1, 0);
  int until = 0;
  while (!cartridge.interrupt() && until < 1000) {
    cartridge.clock();
    ++until;
  }
  CHECK(until == 4 * 8);
  cartridge.out(0xD8, 0x77, 0); // two steps up
  CHECK(cartridge.in(0xD9, 0) > 0x80);
}

TEST_CASE("WonderSwan: the same after going back to a state", "[wonderswan][determinism]") {
  for (const std::string model : {"wonderswan", "color"}) {
    TestMachine machine("wonderswan", model, kAtOnce);
    machine.insert_file("cartridge", kOurs);
    cores::testing::check_replay(machine, 200, [](int frame) {
      return frame % 20 < 8 ? std::vector<std::string>{"P1 A", "P1 Up"} : std::vector<std::string>{"P1 Second Left"};
    });
  }
}

TEST_CASE("WonderSwan: held upright, the picture and the keys turn", "[wonderswan]") {
  TestMachine machine("wonderswan", "color", {{"boot_rom", false}, {"held", std::string("upright")}});
  machine.insert_file("cartridge", kOurs);
  machine.run(10);
  CHECK(machine.session().core().video().width == 144);
  CHECK(machine.session().core().video().height == 224);
}

TEST_CASE("WonderSwan: the cartridges start and take their keys", "[wonderswan]") {
  std::error_code none;
  for (const auto& entry : std::filesystem::directory_iterator(kCartridges, none)) {
    const std::string extension = entry.path().extension().string();
    if (extension != ".ws" && extension != ".wsc") {
      continue;
    }
    DYNAMIC_SECTION(entry.path().filename().string()) {
      // Dicing Knight has the older name, and on the older console only says that it wants the newer.
      const bool older = extension == ".ws" && entry.path().stem() != "dicing";
      TestMachine machine("wonderswan", older ? "wonderswan" : "color", kAtOnce);
      machine.insert_file("cartridge", entry.path());
      machine.run(500);
      const auto before = machine.picture();
      for (int press = 0; press < 8; ++press) {
        machine.press({"P1 Start"}, 10, 100);
        machine.press({"P1 A"}, 10, 100);
      }
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("WonderSwan: the console's own program starts a cartridge", "[wonderswan]") {
  for (const auto& [model, name] :
       {std::pair{"wonderswan", "gunpey.ws"}, std::pair{"color", "gunpey.ws"}, std::pair{"crystal", "gunpey.ws"}}) {
    const auto path = kCartridges / name;
    if (!std::filesystem::exists(path)) {
      SKIP("no cartridge");
    }
    TestMachine machine("wonderswan", model);
    machine.insert_file("cartridge", path);
    machine.run(700);
    CHECK(machine.lit_pixels() > 100);
  }
}
