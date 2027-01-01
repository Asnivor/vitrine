// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Saturn with its BIOS and discs (local).

#include "cores/saturn/cartridge.h"
#include "cores/saturn/follower.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::saturn::Cartridge;
using cores::saturn::Follower;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/saturn";

} // namespace

TEST_CASE("Saturn: a clock follows the processors' without losing any", "[saturn]") {
  Follower clock(3, 7);
  clock.run_to(5);
  CHECK(clock.now() == 2);
  CHECK(clock.moment(3) == 7);
  clock.run_to(6);
  CHECK(clock.now() == 2);
  clock.run_to(7);
  CHECK(clock.now() == 3);
  clock.run_to(7'000'007);
  CHECK(clock.now() == 3'000'003);
  CHECK(clock.moment(Follower::kNever) == Follower::kNever);
}

TEST_CASE("Saturn: what is in the slot says what it is", "[saturn]") {
  constexpr std::uint32_t kName = 0x4FFFFFE;
  Cartridge cartridge;
  CHECK((cartridge.read(kName) & 0xFF) == 0xFF);
  cartridge.insert(Cartridge::Kind::Backup);
  CHECK((cartridge.read(kName) & 0xFF) == 0x21);
  cartridge.insert(Cartridge::Kind::Memory1M);
  CHECK((cartridge.read(kName) & 0xFF) == 0x5A);
  cartridge.insert(Cartridge::Kind::Memory4M);
  CHECK((cartridge.read(kName) & 0xFF) == 0x5C);
  cartridge.write(0x2400000, 0x1234, 0xFFFF);
  cartridge.write(0x2600002, 0x5678, 0xFF00);
  CHECK(cartridge.read(0x2400000) == 0x1234);
  CHECK((cartridge.read(0x2600002) & 0xFF00) == 0x5600);
}

TEST_CASE("Saturn: the same after going back to a state (local)", "[saturn][determinism]") {
  for (const std::string model : {"us", "eu"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("saturn", model, {{"port2", "mouse"}});
      cores::testing::check_replay(machine, 400, [](int frame) {
        return frame % 30 < 6 ? std::vector<std::string>{"P1 A", "P1 Right", "P2 Mouse Left"}
                              : std::vector<std::string>{};
      });
    }
  }
}

// The whole state of a game, with the recompiler and without
TEST_CASE("Saturn: the recompiler does what the interpreter does (local)", "[saturn][recompiler]") {
  const auto disc = kDiscs / "Virtua Fighter 2 (USA) (RE).chd";
  if (!std::filesystem::exists(disc)) {
    SKIP("Missing local Saturn discs");
  }
  TestMachine quick("saturn", "us"), right("saturn", "us");
  emu::SettingsValues settings(right.session().factory().settings_schema());
  settings.set("recompiler", false);
  right.session().core().put_settings(settings);
  for (TestMachine* machine : {&quick, &right}) {
    machine->insert_file("cdrom", disc);
  }
  constexpr int kFrames = 1200, kStep = 60;
  for (int frame = 0; frame < kFrames; frame += kStep) {
    INFO("frame " << frame);
    quick.run(kStep);
    right.run(kStep);
    REQUIRE((quick.session().save_state() == right.session().save_state()));
  }
}

// The same, every dot and every sample, with the picture and the sound on threads of their own and without. The first
// disc's sound program switches its interrupt on, which brings the sound back.
TEST_CASE("Saturn: other threads make the very same picture and sound (local)", "[saturn]") {
  const auto [name, model] = GENERATE(std::pair<std::string, std::string>{"Virtua Fighter 2 (USA) (RE)", "us"},
                                      std::pair<std::string, std::string>{"Dragon Force (USA)", "us"});
  const auto disc = kDiscs / (name + ".chd");
  if (!std::filesystem::exists(disc)) {
    SKIP("Missing local Saturn discs");
  }
  TestMachine aside("saturn", model), here("saturn", model);
  emu::SettingsValues settings(here.session().factory().settings_schema());
  settings.set("picture_aside", false);
  settings.set("sprites_aside", false);
  settings.set("sound_aside", false);
  here.session().core().put_settings(settings);
  for (TestMachine* machine : {&aside, &here}) {
    machine->insert_file("cdrom", disc);
  }
  constexpr int kFrames = 1500, kStep = 5;
  for (int frame = 0; frame < kFrames; frame += kStep) {
    INFO("frame " << frame);
    aside.run(kStep);
    here.run(kStep);
    const auto mine = aside.session().core().video(), other = here.session().core().video();
    REQUIRE(mine.width == other.width);
    REQUIRE(mine.height == other.height);
    const auto dots = static_cast<std::size_t>(mine.pitch) * static_cast<std::size_t>(mine.height);
    REQUIRE(std::equal(mine.pixels, mine.pixels + dots, other.pixels));
    const auto heard = aside.session().core().audio().samples, expected = here.session().core().audio().samples;
    REQUIRE(std::equal(heard.begin(), heard.end(), expected.begin(), expected.end()));
  }
  REQUIRE((aside.session().save_state() == here.session().save_state()));
}

TEST_CASE("Saturn: discs that lean on details of the machine start (local)", "[saturn]") {
  struct Disc {
    std::string name, model, cartridge;
    int frames;
  };
  const auto folder = kDiscs / "quirks";
  const Disc disc = GENERATE(
      // asks where the drive's sectors go while the CD block still resets that
      Disc{"Independence Day (USA)", "us", "", 4200},
      // copies more than there is of the sound's memory, and past the end of the VDP1's
      Disc{"GunBlaze-S (Japan)", "jp", "", 3500},
      // waits until the drive says that it seeks
      Disc{"Magical Drop III - Toretate Zoukangou! (Japan) (2M)", "jp", "", 2700},
      // each with half of the game in a cartridge
      Disc{"King of Fighters '95, The (Europe)", "eu", "King of Fighters '95 (mpr-18811-mx)", 1600},
      Disc{"Ultraman - Hikari no Kyojin Densetsu (Japan)", "jp", "Ultraman (mpr-19367-mx)", 4600});
  DYNAMIC_SECTION(disc.name) {
    if (!std::filesystem::exists(folder / (disc.name + ".chd"))) {
      SKIP("Missing local Saturn discs");
    }
    TestMachine machine("saturn", disc.model);
    if (!disc.cartridge.empty()) {
      machine.insert_file("cartridge", kDiscs / "cartridges" / (disc.cartridge + ".bin"));
    }
    machine.insert_file("cdrom", folder / (disc.name + ".chd"));
    // More than a maker's logo or a message
    constexpr int kStep = 60, kLarge = 25'000;
    int most = 0;
    for (int frame = 0; frame < disc.frames; frame += kStep) {
      machine.run(kStep);
      most = std::max(most, machine.lit_pixels());
    }
    CHECK(most > kLarge);
  }
}

// "OutRun" tells its first sound program to make way for the next, which that does with the 68000's reset instruction. The
// game then waits until the next takes each command, whose first byte becomes zero.
TEST_CASE("Saturn: the sound's processor starts itself anew (local)", "[saturn]") {
  const auto disc = kDiscs / "quirks" / "Sega Ages - OutRun (Japan).chd";
  if (!std::filesystem::exists(disc)) {
    SKIP("Missing local Saturn discs");
  }
  TestMachine machine("saturn", "jp");
  machine.insert_file("cdrom", disc);
  machine.run(1800);
  emu::MemoryDomain* const memory = machine.session().core().service<emu::MemoryDomains>()->find("Sound RAM");
  REQUIRE(memory != nullptr);
  constexpr std::uint64_t kCommand = 0x7FE00;
  CHECK(memory->peek(kCommand) == 0);
}

TEST_CASE("Saturn: its backup memories come from files, and go back into them (local)", "[saturn][saturnbackup]") {
  using devices::kSaturnCartridge, devices::kSaturnMemory;
  constexpr std::size_t kMemory = 2, kCartridge = 3; // the slots
  TestMachine machine("saturn", "us");
  auto& session = machine.session();
  const auto& bay = *session.core().service<emu::MediaBay>();
  REQUIRE(bay.slots()[kMemory].id == "memory");
  REQUIRE(bay.slots()[kCartridge].id == "memory_cartridge");
  CHECK(bay.card(kMemory)->image == devices::blank_saturn_backup(kSaturnMemory));
  CHECK(bay.new_card(kCartridge)->image.size() == kSaturnCartridge);

  devices::SaturnSave save;
  save.name = "SEGARALLY_1";
  save.data.assign(5000, 'x');
  session.insert_media(kMemory, devices::saturn_bup_of(save), "rally.bup");
  CHECK_FALSE(bay.written(kMemory, 0));
  CHECK(devices::saturn_saves(bay.card(kMemory)->image).size() == 1);

  auto memory = devices::blank_saturn_backup(kSaturnMemory);
  const auto spaced = devices::spaced_saturn_backup(memory);
  session.insert_media(kMemory, spaced, "yabause.bin");
  const auto in = *bay.current(kMemory);
  for (auto* domain : session.core().service<emu::MemoryDomains>()->domains()) {
    if (domain->name() == "Backup RAM") {
      domain->poke(0x5000, 'y');
    }
  }
  memory[0x5000] = 'y';
  const auto written = bay.written(kMemory, in);
  REQUIRE(written);
  CHECK(written->extension == "bin");
  CHECK(written->image == devices::spaced_saturn_backup(memory));

  // a state has the memory, whatever the file has become since
  const auto state = session.save_state();
  TestMachine later("saturn", "us");
  later.session().insert_media(kMemory, spaced, "yabause.bin");
  CHECK_THROWS(later.session().load_state(state)); // (the state had two files)
  session.eject_media(kMemory);
  CHECK(bay.card(kMemory)->image == devices::blank_saturn_backup(kSaturnMemory));
  session.load_state(state);
  CHECK(bay.card(kMemory)->image == devices::spaced_saturn_backup(memory));
  CHECK_THROWS(session.insert_media(kCartridge, std::vector<std::uint8_t>(99), "read.me"));
}

TEST_CASE("Saturn: the discs start (local)", "[saturn]") {
  for (const std::string name : {"Virtua Fighter (USA)", "Guardian Heroes (USA)"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("saturn", "us");
      machine.insert_file("cdrom", kDiscs / (name + ".chd"));
      int most = 0;
      for (int second = 0; second < 40; ++second) {
        machine.press({"P1 Start"}, 6, 54);
        most = std::max(most, machine.lit_pixels());
      }
      CHECK(most > 10'000);
    }
  }
}
