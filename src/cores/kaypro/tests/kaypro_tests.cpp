// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Kaypro: each model starts (local firmware), CP/M starts from its own disks and answers typed commands, programs
// run, a disk and the hard disk keep what was written on them, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"
#include "cores/kaypro/keyboard.h"
#include "cores/kaypro/models.h"

#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <map>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "kaypro";
const std::filesystem::path kDisks = kMedia / "mame-sl/kaypro/kaypro";
const std::map<std::string, std::filesystem::path> kSystemDisks = {
    {"kaypro2", kDisks / "cpm22/cp-m 2.2 (19xx)(digital research).imd"},
    {"kaypro4", kDisks / "kiv22/kiv-22.imd"},
    {"kaypro10", kDisks / "kay10a0s/kay10a0s.imd"},
    {"kaypro2x", kDisks / "cpm22g/kp22gdsd.td0"},
};

// The screen's memory as text: 2K of characters.
std::string screen(host::Session& session) {
  auto* video = domain(session, "Video RAM");
  std::string text;
  for (std::uint64_t place = 0; place < 0xC00; ++place) {
    const auto code = video->peek(place) & 0x7F;
    text += code < 0x20 ? '.' : static_cast<char>(code);
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

bool ready(const std::string& model) {
  return have_firmware(kCore, true) && std::filesystem::exists(kSystemDisks.at(model));
}

std::unique_ptr<host::Session> start_cpm(const std::string& model) {
  auto session = boot(kCore, {{"model", model.c_str()}});
  insert(*session, 0, kSystemDisks.at(model));
  return session;
}

// The later boards' prompt has the user number too.
bool prompts(host::Session& session) {
  return run_until(session, 60, [&] { return shows(session, "A>") || shows(session, "A0>"); });
}

} // namespace

TEST_CASE("Kaypro: the frame rates", "[kaypro]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the Kaypro's ROMs are not in tests/data/local/firmware");
  }
  CHECK(boot(kCore)->core().refresh_rate().to_double() == 60.0);
  const auto later = boot(kCore, {{"model", "kaypro10"}})->core().refresh_rate().to_double();
  CHECK(later > 49.36);
  CHECK(later < 49.37);
}

TEST_CASE("Kaypro: every model starts (local)", "[kaypro][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the Kaypro's ROMs are not in tests/data/local/firmware");
  }
  for (const auto& model : cores::kaypro::kModels) {
    INFO(model.id);
    const auto session = boot(kCore, {{"model", model.id}});
    run(*session, 300);
    INFO(screen(*session));
    CHECK((shows(*session, "KAYPRO") || shows(*session, "Kaypro")));
    CHECK(colours(*session) >= 2);
  }
}

TEST_CASE("Kaypro: a run is deterministic and a savestate halfway replays it (local)", "[kaypro][local]") {
  for (const char* model : {"kaypro2", "kaypro10", "kaypro2x"}) {
    if (!ready(model)) {
      SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
    }
    INFO(model);
    check_deterministic([&] { return start_cpm(model); }, 600);
  }
}

TEST_CASE("Kaypro: CP/M starts on every model and answers a typed command (local)", "[kaypro][disk][local]") {
  for (const auto& [model, disk] : kSystemDisks) {
    if (!ready(model)) {
      SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
    }
    INFO(model);
    const auto session = start_cpm(model);
    const bool started = prompts(*session);
    INFO(screen(*session));
    CHECK(started);
    if (!started) {
      continue;
    }
    type(*session, kCore, "DIR\n", 300);
    INFO(screen(*session));
    CHECK(shows(*session, "COM"));
  }
}

TEST_CASE("Kaypro: every key sends its character, and all are on the on-screen keyboard (local)", "[kaypro][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the Kaypro's ROMs are not in tests/data/local/firmware");
  }
  std::set<std::string> shown;
  for (const auto& row : cores::kaypro::keyboard_rows(true)) {
    for (const auto& key : row.keys) {
      shown.insert(key.control);
    }
  }
  const auto session = boot(kCore);
  run(*session, 120);
  const auto press = [&](const char* name) {
    INFO(name);
    CHECK(shown.count(name) == 1);
    const auto button = session->controller().find_button(name);
    REQUIRE(button.has_value());
    auto input = session->make_input();
    input.set_pressed(*button, true);
    int loudest = 0; // the keyboard clicks for each key it sends
    for (int frame = 0; frame < 6; ++frame) {
      session->run_frame(input);
      for (const auto sample : session->core().audio().samples) {
        loudest = std::max(loudest, sample < 0 ? -int{sample} : int{sample});
      }
    }
    CHECK(loudest > 200);
    run(*session, 6);
  };
  for (const auto& row : cores::kaypro::kMatrix) {
    for (const char* name : row) {
      if (name != nullptr) {
        press(name);
      }
    }
  }
}

TEST_CASE("Kaypro: a file saved on a disk is still there (local)", "[kaypro][disk][local]") {
  if (!ready("kaypro2")) {
    SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
  }
  const auto session = start_cpm("kaypro2");
  REQUIRE(prompts(*session));
  type(*session, kCore, "SAVE 4 KEPT.TXT\n", 600);
  const auto written = session->core().service<emu::MediaBay>()->written(0, 0);
  REQUIRE(written.has_value());
  INFO(written->note);
  REQUIRE_FALSE(written->image.empty());

  auto again = boot(kCore);
  again->insert_media(0, written->image, "saved." + written->extension);
  REQUIRE(prompts(*again));
  type(*again, kCore, "DIR KEPT.*\n", 300);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT"));
}

TEST_CASE("Kaypro: a .COM program gets a disk of its own (local)", "[kaypro][disk][local]") {
  // LD DE,text / LD C,9 / JP 5: it prints a line and returns
  std::vector<std::uint8_t> program = {0x11, 0x08, 0x01, 0x0E, 0x09, 0xC3, 0x05, 0x00};
  for (const char c : std::string_view("IT RUNS$")) {
    program.push_back(static_cast<std::uint8_t>(c));
  }
  for (const char* model : {"kaypro2", "kaypro4"}) {
    if (!ready(model)) {
      SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
    }
    INFO(model);
    const auto session = start_cpm(model);
    REQUIRE(prompts(*session));
    session->insert_media(1, program, "HELLO.COM");
    type(*session, kCore, "B:HELLO\n", 600);
    INFO(screen(*session));
    CHECK(shows(*session, "IT RUNS"));
  }
}

TEST_CASE("Kaypro 10: CP/M is put on a new hard disk and starts from it (local)", "[kaypro][disk][local]") {
  if (!ready("kaypro10")) {
    SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
  }
  constexpr std::size_t kHardDiskBytes = 306 * 4 * 17 * 512;
  const auto session = start_cpm("kaypro10");
  session->insert_media(1, std::vector<std::uint8_t>(kHardDiskBytes), "new.img"); // as the media tool makes one
  REQUIRE(prompts(*session));
  type(*session, kCore, "PIP B:=STAT.COM\n", 500); // the hard disk is B while the system came from the floppy
  type(*session, kCore, "PUTSYS\n", 1500);
  INFO(screen(*session));
  CHECK(shows(*session, "PUTSYS VER"));

  session->eject_media(0);
  type(*session, kCore, "{Reset}", 1000);
  type(*session, kCore, "\nDIR\n", 200);
  INFO(screen(*session));
  CHECK(shows(*session, "STAT     COM"));
}

TEST_CASE("Kaypro: what a program prints reaches the printer (local)", "[kaypro][local]") {
  const auto [model, device] = GENERATE(table<const char*, const char*>({{"kaypro2", "LPT:"}, {"kaypro2x", "UL1:"}}));
  CAPTURE(model, device);
  if (!ready(model)) {
    SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
  }
  const auto session = start_cpm(model);
  REQUIRE(prompts(*session));
  type(*session, kCore, std::string("STAT LST:=") + device + "\n", 400); // the parallel port, the serial one
  std::string paper;
  host::Typist typist(session->core(), kCore);
  typist.type("{Ctrl+P}DIR\n"); // CP/M copies the screen to the printer
  const auto* printer = session->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  for (int frame = 0; frame < 900; ++frame) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
    for (const auto character : printer->printed()) {
      paper += static_cast<char>(character & 0x7F);
    }
  }
  INFO(screen(*session));
  INFO(paper);
  CHECK(paper.find("COM") != std::string::npos);
}

TEST_CASE("Kaypro: PIP takes a file from a computer on the serial port (local)", "[kaypro][serial][local]") {
  const std::string model = GENERATE("kaypro2", "kaypro2x");
  CAPTURE(model);
  if (!ready(model)) {
    SKIP("the Kaypro's ROMs or its system disks are not in tests/data/local");
  }
  const auto session = start_cpm(model);
  REQUIRE(prompts(*session));
  const auto slots = session->core().service<emu::MediaBay>()->slots();
  const auto slot = static_cast<std::size_t>(std::ranges::find(slots, "serial", &emu::MediaSlot::id) - slots.begin());
  REQUIRE(slot < slots.size());
  std::string text;
  for (int line = 1; line <= 20; ++line) {
    text += "LINE " + std::to_string(line) + " CAME BY CABLE\n";
  }
  session->insert_media(slot, std::vector<std::uint8_t>(text.begin(), text.end()), "cable.txt");
  type(*session, kCore, "PIP CON:=TTY:\n", 1500);
  INFO(screen(*session));
  CHECK(shows(*session, "LINE 19 CAME BY CABLE"));
  CHECK(shows(*session, "LINE 20 CAME BY CABLE"));
  // Control-Z ends it: CP/M takes commands again.
  type(*session, kCore, "STAT DEV:\n", 400);
  INFO(screen(*session));
  CHECK(shows(*session, "RDR: is"));
}
