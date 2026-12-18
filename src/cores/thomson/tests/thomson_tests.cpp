// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/machine.h"
#include "cores/thomson/thomson.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <map>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool accelerate = true, bool disk = false) {
  const auto& factory = cores::thomson_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  const std::map<std::string, std::string> prefixes{
      {"TO8", "to8_"}, {"TO8D", "to8_to8d_"}, {"TO9", "to9_"},          {"TO9+", "to9p_"},
      {"MO6", "mo6_"}, {"MO5 NR", "mo5nr_"},  {"PC 128", "mo6_pro128_"}};
  if (prefixes.contains(model)) {
    for (const auto& file : factory.firmware()) {
      const auto& id = file.id;
      if (id.starts_with("thomson." + prefixes.at(model)) && !(model == "TO8" && id.starts_with("thomson.to8_to8d")) &&
          !(model == "MO6" && id.starts_with("thomson.mo6_pro128")) && !options.firmware(id)) {
        SKIP("Missing local firmware " << id);
      }
      if (model == "TO8D" && id.starts_with("thomson.to8_basic") && !options.firmware(id)) {
        SKIP("Missing local firmware " << id);
      }
    }
  } else {
    const std::string id = model == "MO5" ? "mo5" : model == "MO5E" ? "mo5e" : model == "TO7" ? "to7" : "to770";
    if (!options.firmware("thomson." + id) || (model == "MO5" && !options.firmware("thomson.basic"))) {
      SKIP("Missing local firmware for " << model);
    }
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("accelerate_loaders", accelerate);
  if (disk && !options.firmware("thomson.cd90")) {
    SKIP("Missing local controller ROM");
  }
  sync.set("cd90_640", disk);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

TEST_CASE("Thomson firmware draws a screen and replays from a frame boundary (local)", "[thomson]") {
  for (const std::string model : {"TO7", "TO7/70", "MO5", "MO5E"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 75);
      const auto state = session->save_state();
      run(*session, 75);
      auto* ram = session->core().service<emu::MemoryDomains>()->main_memory();
      int transitions = 0;
      for (int cell = 1; cell < 8000; ++cell) {
        if (ram->peek(cell) != ram->peek(cell - 1)) {
          ++transitions;
        }
      }
      CHECK(transitions > 100);
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 75);
      CHECK(session->digest() == expected);
    }
  }
}

void press(host::Session& session, const std::string& key, bool shift = false) {
  auto input = session.make_input();
  input.set_pressed(session.controller().find_button("Key Shift").value(), shift);
  input.set_pressed(session.controller().find_button("Key " + key).value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

void insert_local(host::Session& session, std::size_t slot, const std::filesystem::path& path) {
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local media " << path);
  }
  auto* bay = session.core().service<emu::MediaBay>();
  for (auto& file : host::read_media_files(path, *bay, slot)) {
    session.insert_media(slot, std::move(file.data), file.name, file.path);
  }
}

void basic_cartridge(host::Session& session) {
  insert_local(session, 0, kLocal / "thomson/mame-sl/to7_cart/to7_cart/basic.zip");
}

void select_basic_with_pen(host::Session& session) {
  // First square on the TO7 monitor screen in visible (including border) coordinates.
  auto input = session.make_input();
  input.set_axis(session.controller().find_axis("Pen X").value(), 36);
  input.set_axis(session.controller().find_axis("Pen Y").value(), 96);
  for (int frame = 0; frame < 30; ++frame) {
    input.set_pressed(session.controller().find_button("Pen On Screen").value(), frame >= 10 && frame < 20);
    session.run_frame(input);
  }
}

bool answered(host::Session& session) {
  // The result is the pair of glyphs in columns 1 and 2 of the next line.
  // Compare the pixels seen in the TO7 and MO5 CLI dumps, independently of cursor phase.
  auto* ram = session.core().service<emu::MemoryDomains>()->main_memory();
  constexpr int kFour[] = {0, 4, 12, 20, 36, 126, 4, 0};
  constexpr int kTwo[] = {0, 60, 66, 2, 60, 64, 126, 0};
  bool found = false;
  for (int row = 0; row < 25; ++row) {
    bool match = true;
    for (int line = 0; line < 8; ++line) {
      const int offset = (row * 8 + line) * 40;
      match = match && ram->peek(offset + 1) == kFour[line] && ram->peek(offset + 2) == kTwo[line];
    }
    found = found || match;
  }
  return found;
}

TEST_CASE("Thomson second generation boots BASIC, prints 42 and replays (local)", "[thomson][thomson2][thomsonbasic]") {
  for (const std::string model : {"TO8", "TO8D", "TO9", "TO9+", "MO6", "MO5 NR", "PC 128"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      const bool keypad = model.starts_with("TO");
      run(*session, 130);
      press(*session, model == "TO9" ? "KP3" : keypad ? "KP1" : "1");
      // TO9 waits for the empty drive at $E2C6 before starting BASIC 128.
      run(*session, model == "TO9" ? 360 : 130);
      for (const auto* key : {"P", "R", "I", "N", "T", "Space"}) {
        press(*session, key);
      }
      press(*session, keypad ? "KP6" : "6");
      if (model == "MO5 NR") {
        press(*session, "*");
      } else {
        press(*session, model == "PC 128" ? "+" : "1", !keypad);
      }
      press(*session, keypad ? "KP7" : "7");
      const auto saved = session->save_state();
      press(*session, "Enter");
      run(*session, 25);
      CHECK(answered(*session));
      const auto expected = session->digest();
      session->load_state(saved);
      press(*session, "Enter");
      run(*session, 25);
      CHECK(session->digest() == expected);
    }
  }
}

TEST_CASE("Thomson BASIC prints 42 through the keyboard matrix (local)", "[thomson][thomsonbasic]") {
  for (const std::string model : {"TO7", "TO7/70", "MO5", "MO5E"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      if (model.starts_with("TO")) {
        basic_cartridge(*session);
        run(*session, 90);
        if (model == "TO7") {
          select_basic_with_pen(*session);
        } else {
          press(*session, "1");
        }
      }
      run(*session, 90);
      for (const auto* key : {"P", "R", "I", "N", "T", "Space", "6", "*", "7", "Enter"}) {
        press(*session, key);
      }
      run(*session, 35);
      CHECK(answered(*session));
    }
  }
}

TEST_CASE("TO8D loads MultiDOS and resumes during disk access (local)", "[thomson][thomson2media][thmfc1]") {
  auto session = boot("TO8D");
  const std::string title =
      "MultiDOS TO8D v1.0 (1986)(Thomson)(TO8D)(FR)['B' for Auto-Initiation, '2' for MultiDOS, 'C' for disk creation]";
  auto path = kLocal / "thomson/tosec-2025/Thomson/TO8, TO8D, TO9, TO9+/System" / title / (title + ".fd");
#ifdef _WIN32
  // TOSEC repeats the full title in the folder name, exceeding MAX_PATH.
  path = L"\\\\?\\" + path.make_preferred().wstring();
#endif
  insert_local(*session, 2, path);
  run(*session, 140);
  press(*session, "KP2");
  run(*session, 150);
  const auto state = session->save_state();
  run(*session, 24);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 24);
  CHECK(session->digest() == expected);
  run(*session, 380);
  for (const auto* key : {"P", "R", "I", "N", "T", "Space", "KP6", "1", "KP7", "Enter"}) {
    press(*session, key);
  }
  run(*session, 25);
  CHECK(answered(*session));
  // The 3 1/2 Disk BASIC 1.1 banner begins with a three, unlike cartridge BASIC.
  auto* ram = session->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(ram->peek(40) == 0x3c);
}

TEST_CASE("MO6 reads Bomber from a DCMO6 cassette (local)", "[thomson][thomson2media][thomsontape]") {
  auto session = boot("MO6");
  const std::string title = "Bomber (19xx)(Hebdogiciel)(PD)";
  insert_local(*session, 1, kLocal / "thomson/tosec-2025/Thomson/MO6/Games" / title / (title + ".k7"));
  run(*session, 140);
  press(*session, "2");
  run(*session, 150);
  for (const auto* key : {"R", "U", "N"}) {
    press(*session, key);
  }
  press(*session, "3", true);
  press(*session, "3", true);
  press(*session, "Enter");
  run(*session, 420);
  // The REM at the beginning of the tokenised program identifies the loaded game.
  const std::string title_line = "BOMBER Hebdogiciel";
  auto* ram = session->core().service<emu::MemoryDomains>()->main_memory();
  std::string program;
  for (int i = 0x4000; i < 0x8000; ++i) {
    program.push_back(static_cast<char>(ram->peek(i)));
  }
  CHECK(program.find(title_line) != std::string::npos);
}

void quote(host::Session& session) {
  auto input = session.make_input();
  input.set_pressed(session.controller().find_button("Key Shift").value(), true);
  input.set_pressed(session.controller().find_button("Key 2").value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

void press_control(host::Session& session, const std::string& name) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

TEST_CASE("Thomson MO5 records BASIC and reloads it; the TO7 records (local)",
          "[thomson][thomsontape][thomsonrecord]") {
  for (const bool mo : {false, true}) {
    DYNAMIC_SECTION((mo ? "MO5" : "TO7")) {
      auto session = boot(mo ? "MO5" : "TO7");
      if (!mo) {
        basic_cartridge(*session);
      }
      run(*session, 150);
      auto* deck = session->core().service<emu::TapeDeckStatus>();
      const auto blank = deck->blank_tape();
      REQUIRE(blank.has_value());
      session->insert_media(1, blank->image, "blank.csw");
      press_control(*session, "Record Tape");

      for (const char* key : {"1", "0", "Space", "P", "R", "I", "N", "T", "Space", "6", "*", "7"}) {
        press(*session, key);
      }
      press(*session, "Enter");
      run(*session, 100);
      for (const char* key : {"S", "A", "V", "E", "\"", "T", "\""}) {
        if (std::string(key) == "\"") {
          quote(*session);
        } else {
          press(*session, key);
        }
      }
      press(*session, "Enter");
      run(*session, 600); // (the save, to the prompt)
      if (mo) {
        const auto state = session->save_state();
        run(*session, 100);
        session->load_state(state);
        run(*session, 100);
      }
      press_control(*session, "Stop Tape");

      auto* bay = session->core().service<emu::MediaBay>();
      const auto written = bay->written(1, bay->current(1).value_or(0));
      REQUIRE(written.has_value());
      if (!mo) {
        // The TO7 records its two tones (the MC6846's CTO: 6.3 kHz cycles of 68 + 91 us halves and 4.5 kHz halves of
        // about 113 us), but its own recording does not load back yet (docs/thomson.md, open items): check only that
        // it recorded a signal.
        CHECK(written->image.size() > 20000);
        continue;
      }

      auto fresh = boot(mo ? "MO5" : "TO7");
      if (!mo) {
        basic_cartridge(*fresh);
      }
      run(*fresh, 150);
      fresh->insert_media(1, written->image, "saved.csw");
      for (const char* key : {"L", "O", "A", "D", "\"", "T", "\""}) {
        if (std::string(key) == "\"") {
          quote(*fresh);
        } else {
          press(*fresh, key);
        }
      }
      press(*fresh, "Enter");
      press_control(*fresh, "Play Tape");
      auto* fresh_deck = fresh->core().service<emu::TapeDeckStatus>();
      for (int frame = 0; frame < 1800 && fresh_deck->playing(); ++frame) {
        fresh->run_frame(fresh->make_input());
      }
      run(*fresh, 100);
      for (const char* key : {"R", "U", "N"}) {
        press(*fresh, key);
      }
      press(*fresh, "Enter");
      run(*fresh, 100);
      CHECK(answered(*fresh));
    }
  }
}

TEST_CASE("Thomson cassette LOAD yields the same BASIC program at both speeds (local)", "[thomson][thomsontape]") {
  for (const bool mo : {false, true}) {
    DYNAMIC_SECTION((mo ? "La Grignote II" : "Pilote")) {
      std::vector<std::uint8_t> reference;
      for (const bool fast : {true, false}) {
        auto session = boot(mo ? "MO5" : "TO7", fast);
        if (!mo) {
          basic_cartridge(*session);
        }
        const auto path = kLocal / (mo ? "thomson/tosec-2025/Thomson/MO5/Games/[K7]/Grignote II, La "
                                         "(1985)(DCsoft)(FR)/Grignote II, La (1985)(DCsoft)(FR).k7"
                                       : "thomson/tosec-2025/Thomson/TO7/Games/[K7]/Pilote (198x)(Huet, "
                                         "Sylvain)(FR)(PD)/Pilote (198x)(Huet, Sylvain)(FR)(PD).k7");
        insert_local(*session, 1, path);
        run(*session, 90);
        if (!mo) {
          press(*session, "1");
          run(*session, 90);
        }
        for (const auto* key : {"L", "O", "A", "D"}) {
          press(*session, key);
        }
        quote(*session);
        quote(*session);
        press(*session, "Enter");
        auto* deck = session->core().service<emu::TapeDeckStatus>();
        if (fast) {
          const auto state = session->save_state();
          run(*session, 5);
          const auto digest = session->digest();
          session->load_state(state);
          run(*session, 5);
          CHECK(session->digest() == digest);
        }
        for (int frame = 0; frame < 1800 && (deck->playing() || deck->position_seconds() < (mo ? 19 : 7)); ++frame) {
          session->run_frame(session->make_input(), {false, false});
        }
        run(*session, 25);
        INFO(deck->position_seconds());
        REQUIRE(deck->position_seconds() > (mo ? 19 : 7));
        auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
        // The first data record holds a three-byte file header, then tokenised
        // BASIC. Compare the complete body, including the pointers rewritten by BASIC.
        const int start = mo ? 0x2600 : 0x6600;
        std::vector<std::uint8_t> program;
        for (int i = 0; i < (mo ? 0xab4 : 0x1c1); ++i) {
          program.push_back(bus->peek(start + i));
        }
        const std::string text(program.begin(), program.end());
        REQUIRE(text.find(mo ? "GRIGNOTE II" : "31,127,127") != std::string::npos);
        if (fast) {
          reference = program;
        } else {
          CHECK(program == reference);
        }
      }
    }
  }
}

TEST_CASE("MO5 boots the Blitz chess cartridge (local)", "[thomson][thomsoncart]") {
  auto session = boot("MO5");
  insert_local(*session, 0,
               kLocal / "thomson/tosec-2025/Thomson/MO5/Games/[M5]/Blitz (1985)(To Tek)/Blitz (1985)(To Tek).m5");
  run(*session, 300);
  auto* memory = session->core().service<emu::MemoryDomains>();
  CHECK(memory->find("System Bus")->peek(0xefe0) == 'B');
  CHECK(memory->main_memory()->peek(3 * 40 + 1) != 0);
}

TEST_CASE("MO5 Disk BASIC boots Blitz (local)", "[thomson][thomsonfd]") {
  auto session = boot("MO5", true, true);
  insert_local(*session, 2,
               kLocal / "thomson/tosec-2025/Thomson/MO5/Games/[FD]/Blitz! (1985)(To Tek)(FR)[3.5'', bootable]/Blitz! "
                        "(1985)(To Tek)(FR)[3.5'', bootable].fd");
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  run(*session, 180);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
  run(*session, 1060);
  CHECK(bus->peek(0xefe0) == 'B');
  CHECK(bus->peek(0xb000) == 0x1a);
}
TEST_CASE("TO7 colour plane and expansion decode", "[thomson][thomsonbus]") {
  using namespace vitrine::cores::thomson;
  auto machine = std::make_unique<Machine>(Model::To7, false);
  machine->write(0x4000, 0x15);
  CHECK(machine->read(0x4000) == 0xd5);
  machine->write(0xe7c1, 0);
  machine->write(0xe7c2, 1);
  machine->write(0xe7c3, 1);
  machine->write(0x4000, 0x21);
  CHECK(machine->read(0x4000) == 0x21);
  machine->write(0xe7c3, 0);
  CHECK(machine->read(0x4000) == 0xd5);
  machine->write(0x8000, 0xaa);
  CHECK(machine->read(0x8000) == 0xff);
  CHECK(machine->installed_ram().size() == 24 * 1024);
}

TEST_CASE("TO7/70 bank strobe follows the PIA direction register", "[thomson][thomsonbus]") {
  using namespace vitrine::cores::thomson;
  for (bool expanded : {false, true}) {
    auto machine = std::make_unique<Machine>(Model::To770, expanded);
    // CRB selects DDRB at reset. Pull down PB3 or PB4 to select an internal bank.
    machine->write(0xe7c9, 0x0f);
    machine->write(0xa000, 0x11);
    machine->write(0xe7c9, 0x17);
    machine->write(0xa000, 0x22);
    machine->write(0xe7c9, 0xe7);
    machine->write(0xa000, 0x33);
    CHECK(machine->read(0xa000) == (expanded ? 0x33 : 0xff));
    machine->write(0xe7c9, 0x0f);
    CHECK(machine->read(0xa000) == 0x11);
    machine->write(0xe7c9, 0x17);
    CHECK(machine->read(0xa000) == 0x22);
  }
}

TEST_CASE("MO5 write inhibit and cartridge bank strobes", "[thomson][thomsonbus]") {
  using namespace vitrine::cores::thomson;
  auto machine = std::make_unique<Machine>(Model::Mo5, true);
  machine->write(0xa7cb, 0x0c);
  machine->write(0xb000, 0x55);
  machine->write(0xa7cb, 0x04);
  machine->write(0xb000, 0xaa);
  CHECK(machine->read(0xb000) == 0x55);
  std::vector<std::uint8_t> cart(0x10000);
  cart[0x3ffd] = 0x42;
  cart[0x4000] = 0x13;
  cart[0x8000] = 0x24;
  machine->cartridge(cart);
  machine->reset(false);
  CHECK(machine->read(0xbffd) == 0x42);
  CHECK(machine->read(0xb000) == 0x13);
  machine->write(0xa7cb, 6);
  CHECK(machine->read(0xb000) == 0x24);
}
TEST_CASE("Thomson recorder framing and CSW demodulation", "[thomson][thomsonsignal]") {
  using vitrine::cores::thomson::cassette;
  const std::array<std::uint8_t, 1> byte = {0x80};
  // The MO recorder feeds transitions directly. The leading one has
  // two short half cycles followed by seven zeros of twice the length.
  const auto mo = cassette(byte, true, false);
  REQUIRE(mo.size() == 1);
  CHECK(mo.front().periods == std::vector<int>{1458, 1458, 2916, 2916, 2916, 2916, 2916, 2916, 2916});
  const auto to = cassette(byte, false, false);
  REQUIRE(to.size() == 1);
  CHECK(to.front().levels == std::vector<std::uint8_t>{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1});

  // 6300 Hz mark then 4500 Hz space, durations in 3.5 MHz tape units.
  devices::TapeBlock wave;
  for (int i = 0; i < 100; ++i) {
    wave.add_period(i < 50 ? 278 : 389, (i & 1) != 0);
  }
  const auto decoded = cassette(devices::write_csw({wave}), false, true);
  REQUIRE_FALSE(decoded.empty());
  REQUIRE(decoded.front().levels.size() >= 80);
  CHECK(decoded.front().levels[10] == 1);
  CHECK(decoded.front().levels[70] == 0);
}

TEST_CASE("Thomson buzzer and game DAC each drive both channels", "[thomson][thomsonsignal]") {
  using namespace vitrine::cores::thomson;
  for (const bool dac : {false, true}) {
    auto machine = std::make_unique<Machine>(Model::To7, true);
    // A BRA to itself in RAM keeps the test independent of any monitor ROM.
    machine->rom_[0xfffe] = 0x60;
    machine->rom_[0xffff] = 0;
    machine->poke_ram(0x6000, 0x20);
    machine->poke_ram(0x6001, 0xfe);
    if (dac) {
      machine->write(0xe7cd, 0x3f);
      machine->write(0xe7cf, 4);
      machine->write(0xe7cd, 0x3f);
    } else {
      machine->write(0xe7c1, 0x38);
    }
    machine->execute_frame(false);
    const auto samples = machine->audio_;
    REQUIRE(samples.size() >= 1900);
    CHECK(std::any_of(samples.begin(), samples.end(), [](auto sample) { return sample != 0; }));
    bool stereo = true;
    for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
      stereo = stereo && samples[i] == samples[i + 1];
    }
    CHECK(stereo);
  }
}
} // namespace
