// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"
#include "cores/ibmpc/ibmpc.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "host/startup_screen.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kDisks = kLocal / "ibmpc/mame-sl/ibm5150";

using Settings = std::initializer_list<std::pair<const char*, const char*>>;

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(ibmpc_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return firmware("ibmpc.5150-bios-1982") && firmware("ibmpc.5160-bios-1986") && firmware("ibmpc.characters");
}

std::unique_ptr<host::Session> make(Settings settings) {
  const auto& factory = ibmpc_factory();
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [name, value] : settings) {
    sync.set(name, std::string(value));
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

// The text page in memory, a line at a time.
std::string screen(host::Session& session, int columns) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  const emu::MemoryDomain* bus = domains->domains()[0];
  const bool monochrome =
      session.sync_settings().get_string("video") == "mda" || session.sync_settings().get_string("video") == "hercules";
  const std::uint64_t page = monochrome ? 0xB0000 : 0xB8000;
  std::string text;
  for (int row = 0; row < 25; ++row) {
    std::string line;
    for (int column = 0; column < columns; ++column) {
      const std::uint8_t code = bus->peek(page + static_cast<std::uint64_t>((row * columns + column) * 2));
      line += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
    }
    line.erase(line.find_last_not_of(' ') + 1);
    text += line + "\n";
  }
  return text;
}

bool run_until(host::Session& session, const std::string& text, int frames, int columns = 80) {
  for (int i = 0; i < frames; i += 20) {
    run(session, 20);
    if (screen(session, columns).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void type(host::Session& session, std::string_view text) {
  static const std::map<char, std::string> kNamed{{' ', "Space"}, {'\n', "Enter"}};
  // A US keyboard's shifted characters and the keys they are on.
  constexpr std::string_view kShifted = ":\"*+()&$<>";
  constexpr std::string_view kUnder = ";'8=9074,.";
  for (const char letter : text) {
    const auto named = kNamed.find(letter);
    const std::size_t place = kShifted.find(letter);
    const bool shifted = place != std::string_view::npos;
    const std::string name = named != kNamed.end() ? named->second : std::string(1, shifted ? kUnder[place] : letter);
    auto input = session.make_input();
    if (shifted) {
      input.set_pressed(*session.core().controller().find_button("Key Left Shift"), true);
      session.run_frame(input, {});
    }
    const auto button = session.core().controller().find_button("Key " + name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
    for (int i = 0; i < 4; ++i) {
      session.run_frame(input, {});
    }
    run(session, 4);
  }
}

bool insert(host::Session& session, std::size_t slot, const char* archive, std::string_view part) {
  const std::filesystem::path path = kDisks / archive;
  if (!std::filesystem::exists(path)) {
    return false;
  }
  for (auto& file : host::read_media_files(path, *session.core().service<emu::MediaBay>(), slot)) {
    if (file.path.find(part) != std::string::npos) {
      session.insert_media(slot, std::move(file));
      return true;
    }
  }
  return false;
}

} // namespace

TEST_CASE("The PC's three BIOSes start cassette BASIC, which answers a typed line (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  for (const char* bios : {"1982", "1981-10", "1981-04"}) {
    CAPTURE(bios);
    // Little memory, so that its test is short.
    auto session = make({{"bios_5150", bios}, {"ram", "64"}});
    const bool started = run_until(*session, "Ok", 1800, 40);
    INFO(screen(*session, 40));
    REQUIRE(started);
    type(*session, "PRINT 6*7\n");
    CHECK(run_until(*session, " 42", 100, 40));
  }
}

TEST_CASE("The XT's BIOSes start BASIC on every display (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  struct Choice {
    const char* bios;
    const char* video;
  };
  for (const auto& [bios, video] : {Choice{"1982", "cga"}, Choice{"1986", "mda"}, Choice{"1986", "hercules"}}) {
    CAPTURE(bios, video);
    auto session = make({{"model", "5160"}, {"bios_5160", bios}, {"ram", "64"}, {"video", video}});
    const int columns = std::string_view(video) == "cga" ? 40 : 80;
    const bool started = run_until(*session, "Ok", 2400, columns);
    INFO(screen(*session, columns));
    REQUIRE(started);
    type(*session, "PRINT 6*7\n");
    CHECK(run_until(*session, " 42", 100, columns));
  }
}

TEST_CASE("PC DOS starts from a diskette and lists and copies files (local)", "[ibmpc]") {
  if (!has_firmware() || !std::filesystem::exists(kDisks / "pcdos33.zip")) {
    SKIP("Local PC ROMs or DOS unavailable");
  }
  auto session = make({{"ram", "128"}});
  REQUIRE(insert(*session, 0, "pcdos33.zip", "startup"));
  const bool asked = run_until(*session, "Enter new date", 3600);
  INFO(screen(*session, 80));
  REQUIRE(asked);
  type(*session, "\n\n");
  REQUIRE(run_until(*session, "A>", 600));
  type(*session, "COPY CONFIG.SYS NEW.SYS\n");
  run(*session, 300);
  type(*session, "COPY COMMAND.COM TWO.COM\n");
  CHECK(run_until(*session, "1 File(s) copied", 1200));
  run(*session, 120);
  const auto written = session->core().service<emu::MediaBay>()->written(0, 0);
  REQUIRE(written.has_value());
  CHECK(written->image.size() == 368640);
  CHECK_FALSE(written->converted);
}

TEST_CASE("The PC saves a BASIC program on a cassette and loads it back (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "64"}});
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  session->insert_media(deck->media_slot(), host::MediaFile{"blank.csw", "blank.csw", deck->blank_tape()->image});
  const auto press = [&](const std::string& control) {
    auto input = session->make_input();
    input.set_pressed(*session->core().controller().find_button(control), true);
    session->run_frame(input, {});
    run(*session, 2);
  };
  REQUIRE(run_until(*session, "Ok", 1800, 40));
  type(*session, "10 PRINT 1234+4321\n");
  press("Record Tape");
  type(*session, "SAVE \"A\"\n");
  run(*session, 900);
  press("Rewind Tape");
  press("Play Tape");
  type(*session, "NEW\nLOAD \"A\"\n");
  CHECK(run_until(*session, "a       .B Found.\nOk", 2400, 40));
  type(*session, "RUN\n");
  const bool ran = run_until(*session, " 5555", 120, 40);
  INFO(screen(*session, 40));
  CHECK(ran);
}

TEST_CASE("BASIC's SOUND comes from the PC's speaker at its pitch (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "64"}});
  REQUIRE(run_until(*session, "Ok", 1800, 40));
  type(*session, "SOUND 440,60\n");
  run(*session, 20);
  int rises = 0;
  std::size_t frames = 0;
  bool high = false;
  const auto input = session->make_input();
  for (int i = 0; i < 60; ++i) {
    session->run_frame(input, {});
    const auto samples = session->core().audio().samples;
    for (std::size_t sample = 0; sample + 1 < samples.size(); sample += 2) {
      const bool now_high = samples[sample] > (high ? -500 : 500);
      rises += now_high && !high ? 1 : 0;
      high = now_high;
    }
    frames += samples.size() / 2;
  }
  const double pitch = rises * emu::kAudioSampleRate / static_cast<double>(frames);
  CHECK(pitch > 435.0);
  CHECK(pitch < 445.0);
}

TEST_CASE("BASIC reads the PC's joystick (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "64"}, {"joysticks", "1"}});
  REQUIRE(run_until(*session, "Ok", 1800, 40));
  type(*session, "10 A=STICK(0):B=STICK(1):CLS:PRINT A<60;A>100;B<60;B>100;STRIG(1):GOTO 10\nRUN\n");
  const auto& controller = session->core().controller();
  const auto shows = [&](int x, int y, bool fire, const std::string& expected) {
    auto input = session->make_input();
    input.set_axis(*controller.find_axis("P1 Stick X"), x);
    input.set_axis(*controller.find_axis("P1 Stick Y"), y);
    input.set_pressed(*controller.find_button("P1 Fire 1"), fire);
    for (int i = 0; i < 240; ++i) {
      session->run_frame(input, {});
      if (i > 60 && screen(*session, 40).find(expected) != std::string::npos) {
        return true;
      }
    }
    UNSCOPED_INFO(screen(*session, 40));
    return false;
  };
  CHECK(shows(-127, 127, false, "-1  0  0 -1  0"));
  CHECK(shows(127, -127, true, " 0 -1 -1  0 -1"));
}

TEST_CASE("A PC with an 8087 works out pi (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "128"}, {"coprocessor", "8087"}});
  REQUIRE(run_until(*session, "Ok", 2400, 40));
  // FINIT, FLDPI, FIMUL WORD [CS:40h] (10000), FBSTP [CS:50h], FWAIT, RETF: 31416 in packed BCD.
  type(*session, "10 DEF SEG=6144:FOR I=0 TO 19:READ A:POKE I,A:NEXT\n"
                 "20 POKE 64,16:POKE 65,39:B=0:CALL B\n"
                 "30 PRINT PEEK(80);PEEK(81);PEEK(82)\n"
                 "40 DATA 155,219,227,155,217,235,155,46,222,14,64,0,155,46,223,54,80,0,155,203\n"
                 "RUN\n");
  const bool right = run_until(*session, " 22  20  3", 400, 40);
  INFO(screen(*session, 40));
  CHECK(right);
}

TEST_CASE("A serial mouse answers when its port gives it power (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "64"}, {"serial", "mouse"}});
  REQUIRE(run_until(*session, "Ok", 1800, 40));
  type(*session, "10 OUT 1019,128:OUT 1016,96:OUT 1017,0:OUT 1019,2:OUT 1020,0\n"
                 "20 FOR I=1 TO 200:NEXT:OUT 1020,3\n"
                 "30 IF (INP(1021) AND 1)=0 THEN 30\n"
                 "40 PRINT INP(1016);:GOTO 30\nRUN\n");
  const bool answered = run_until(*session, " 77", 300, 40);
  INFO(screen(*session, 40));
  REQUIRE(answered);
  auto input = session->make_input();
  input.set_axis(*session->core().controller().find_axis("Mouse X"), 5);
  session->run_frame(input, {});
  const bool moved = run_until(*session, " 77  64  5  0", 60, 40);
  INFO(screen(*session, 40));
  CHECK(moved);
}

TEST_CASE("The Hercules card shows its graphics page (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"model", "5160"}, {"bios_5160", "1986"}, {"ram", "64"}, {"video", "hercules"}});
  REQUIRE(run_until(*session, "Ok", 2400));
  // The registers from the card's manual: 45 words by 87 rows of 4 lines.
  type(*session, "10 OUT 959,1:OUT 952,2:FOR I=0 TO 11:READ A:OUT 948,I:OUT 949,A:NEXT:OUT 952,10\n"
                 "20 GOTO 20\n30 DATA 53,45,46,7,91,2,87,87,2,3,0,0\nRUN\n");
  run(*session, 60);
  auto* domains = session->core().service<emu::MemoryDomains>();
  emu::MemoryDomain* bus = domains->domains()[0];
  for (std::uint64_t offset = 0; offset < 0x8000; ++offset) {
    bus->poke(0xB0000 + offset, 0);
  }
  // The second of the four interleaved banks holds line 1; its third byte's top bit is dot 16.
  bus->poke(0xB2002, 0x80);
  run(*session, 3);
  // The columns of the lit dots.
  const auto lit = [&] {
    std::vector<int> columns;
    const auto video = session->core().video();
    for (int y = 0; y < video.height; ++y) {
      for (int x = 0; x < video.width; ++x) {
        if ((video.pixels[y * video.pitch + x] & 0xFFFFFF) != 0) {
          columns.push_back(x);
        }
      }
    }
    return columns;
  };
  const std::vector<int> first = lit();
  REQUIRE(first.size() == 1);
  bus->poke(0xB2002, 0x00);
  bus->poke(0xB2003, 0x80);
  run(*session, 3);
  CHECK(lit() == std::vector<int>{first[0] + 8});
}

TEST_CASE("The XT starts DOS from its hard disk (local)", "[ibmpc]") {
  const std::filesystem::path disk = kLocal / "ibmpc/chd/ibm5150_hdd/msdos33a/msdos33a.chd";
  if (!has_firmware() || !std::filesystem::exists(disk)) {
    SKIP("Local PC ROMs or hard disk unavailable");
  }
  auto session = make({{"model", "5160"}, {"ram", "128"}, {"hard_disk", "wd1002"}});
  auto& bay = *session->core().service<emu::MediaBay>();
  for (auto& file : host::read_media_files(disk, bay, 2)) {
    session->insert_media(2, std::move(file));
  }
  const bool started = run_until(*session, "Enter new date", 6000);
  INFO(screen(*session, 80));
  CHECK(started);
}

TEST_CASE("The PC's start-up screen is taken after its memory test (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  const auto& factory = ibmpc_factory();
  const auto screen =
      host::capture_startup_screen(factory, emu::SettingsValues(factory.sync_schema()), options().firmware);
  CHECK(screen.result == host::StartupScreen::Result::Shown);
  CHECK(screen.frame >= 800);
  CHECK(screen.frame < 1200);
}

TEST_CASE("The PC replays exactly from a state (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  for (const char* video : {"cga-composite", "hercules"}) {
    CAPTURE(video);
    auto session = make({{"video", video}, {"ram", "64"}, {"coprocessor", "8087"}, {"serial", "mouse"}});
    (void)insert(*session, 0, "8088mph.zip", "final");
    run(*session, 900);
    const auto state = session->save_state();
    const auto hash = [&] {
      std::uint64_t value = 0;
      for (int i = 0; i < 300; ++i) {
        run(*session, 1);
        const auto view = session->core().video();
        for (int y = 0; y < view.height; ++y) {
          value = value * 31 + fnv1a64(std::as_bytes(view.row(y)));
        }
        value = value * 31 + fnv1a64(std::as_bytes(session->core().audio().samples));
      }
      return value;
    };
    const std::uint64_t first = hash();
    session->load_state(state);
    CHECK(hash() == first);
  }
}

} // namespace vitrine::cores
