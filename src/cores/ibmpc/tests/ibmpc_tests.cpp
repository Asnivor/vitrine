// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/tests/machine_bench.h"
#include "host/startup_screen.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace vitrine::cores {
using namespace ibmpc_tests;

TEST_CASE("The PC's three BIOSes start cassette BASIC, which answers a typed line (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  for (const char* bios : {"1982", "1981-10", "1981-04"}) {
    CAPTURE(bios);
    // Little memory, so that its test is short.
    auto session = make({{"bios_5150", bios}, {"ram", "64"}});
    const bool started = run_until(*session, "Ok", 4000, 40);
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
    const bool started = run_until(*session, "Ok", 4000, columns);
    INFO(screen(*session, columns));
    REQUIRE(started);
    type(*session, "PRINT 6*7\n");
    CHECK(run_until(*session, " 42", 100, columns));
  }
}

TEST_CASE("PC DOS starts from a diskette and lists and copies files (local)", "[ibmpc]") {
  if (!has_firmware() || !std::filesystem::exists(kDisks / "ibm5150/pcdos33.zip")) {
    SKIP("Local PC ROMs or DOS unavailable");
  }
  auto session = make({{"ram", "128"}});
  REQUIRE(insert(*session, 0, "ibm5150/pcdos33.zip", "startup"));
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
  REQUIRE(run_until(*session, "Ok", 4000, 40));
  type(*session, "10 PRINT 1234+4321\n");
  press("Record Tape");
  type(*session, "SAVE \"A\"\n");
  run(*session, 900);
  press("Rewind Tape");
  press("Play Tape");
  type(*session, "NEW\nLOAD \"A\"\n");
  CHECK(run_until(*session, "a       .B Found.\nOk", 2400));
  type(*session, "RUN\n");
  const bool ran = run_until(*session, " 5555", 120);
  INFO(screen(*session, 80));
  CHECK(ran);
}

TEST_CASE("BASIC's SOUND comes from the PC's speaker at its pitch (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "64"}});
  REQUIRE(run_until(*session, "Ok", 4000, 40));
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
  REQUIRE(run_until(*session, "Ok", 4000, 40));
  type(*session, "5 STRIG ON\n10 A=STICK(0):B=STICK(1):CLS:PRINT A<60;A>100;B<60;B>100;STRIG(1):GOTO 10\nRUN\n");
  const auto& controller = session->core().controller();
  const auto shows = [&](int x, int y, bool fire, const std::string& expected) {
    auto input = session->make_input();
    input.set_axis(*controller.find_axis("P1 Stick X"), x);
    input.set_axis(*controller.find_axis("P1 Stick Y"), y);
    input.set_pressed(*controller.find_button("P1 Fire 1"), fire);
    for (int i = 0; i < 240; ++i) {
      session->run_frame(input, {});
      if (i > 60 && screen(*session, 80).find(expected) != std::string::npos) {
        return true;
      }
    }
    UNSCOPED_INFO(screen(*session, 80));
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
  REQUIRE(run_until(*session, "Ok", 4000, 40));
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
  REQUIRE(run_until(*session, "Ok", 4000, 40));
  type(*session, "10 OUT 1019,128:OUT 1016,96:OUT 1017,0:OUT 1019,2:OUT 1020,0\n"
                 "20 FOR I=1 TO 200:NEXT:OUT 1020,3\n"
                 "30 WAIT 1021,1:PRINT INP(1016)\n"
                 "40 FOR I=1 TO 3:WAIT 1021,1:A(I)=INP(1016):NEXT:PRINT A(1);A(2);A(3)\nRUN\n");
  const bool answered = run_until(*session, " 77", 300);
  INFO(screen(*session, 80));
  REQUIRE(answered);
  auto input = session->make_input();
  input.set_axis(*session->core().controller().find_axis("Mouse X"), 5);
  session->run_frame(input, {});
  const bool moved = run_until(*session, " 64  5  0", 60);
  INFO(screen(*session, 80));
  CHECK(moved);
}

TEST_CASE("The Hercules card shows its graphics page (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"model", "5160"}, {"bios_5160", "1986"}, {"ram", "64"}, {"video", "hercules"}});
  REQUIRE(run_until(*session, "Ok", 4000));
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
  for (const char* adapter : {"wd1002", "ibm-1985"}) {
    CAPTURE(adapter);
    if (std::string_view(adapter) == "ibm-1985" && !options().firmware("ibmpc.fixed-disk-ibm-1985")) {
      continue;
    }
    auto session = make({{"model", "5160"}, {"ram", "128"}, {"hard_disk", adapter}});
    auto& bay = *session->core().service<emu::MediaBay>();
    for (auto& file : host::read_media_files(disk, bay, 2)) {
      session->insert_media(2, std::move(file));
    }
    const bool started = run_until(*session, "Enter new date", 6000);
    INFO(screen(*session, 80));
    CHECK(started);
  }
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
  CHECK(screen.frame < 1500); // the BIOS gives the empty drive some seconds before it goes to BASIC
}

TEST_CASE("The PCjr's BASIC answers a typed line, and its cartridges start (local)", "[ibmpc][pcjr]") {
  if (!options().firmware("ibmpc.pcjr-bios") || !options().firmware("ibmpc.pcjr-characters")) {
    SKIP("Local PCjr ROMs unavailable");
  }
  auto session = make({{"model", "pcjr"}});
  const bool started = run_until(*session, "Ok", 4000, 40);
  INFO(screen(*session, 40));
  REQUIRE(started);
  CHECK(screen(*session, 40).find("Version C1.20") != std::string::npos);
  type(*session, "PRINT 6*7\n");
  CHECK(run_until(*session, " 42", 100, 40));
  // A cartridge going in restarts the machine, and this one takes over from the BASIC in the ROM.
  constexpr std::size_t kCartridge = 2;
  if (insert(*session, kCartridge, "ibmpcjr_cart/basic.zip", "basic")) {
    CHECK(run_until(*session, "Version J1.00", 3000, 40));
    REQUIRE(run_until(*session, "Ok", 200, 40));
    type(*session, "PRINT 6*7\n");
    CHECK(run_until(*session, " 42", 100, 40));
  }
}

TEST_CASE("The Tandy 1000 SX starts DOS and answers a typed line (local)", "[ibmpc][tandy]") {
  if (!options().firmware("ibmpc.1000sx-bios") || !std::filesystem::exists(kDisks / "t1000/msdos33t.zip")) {
    SKIP("Local Tandy ROMs or DOS unavailable");
  }
  for (const char* memory : {"384", "640"}) {
    CAPTURE(memory);
    auto session = make({{"model", "1000sx"}, {"ram_tandy", memory}});
    REQUIRE(insert(*session, 0, "t1000/msdos33t.zip", "Disk1"));
    REQUIRE(run_until(*session, "Enter new date", 5000));
    type(*session, "\n\n");
    REQUIRE(run_until(*session, "A>", 600));
    type(*session, "CHKDSK\n");
    // The BIOS keeps 16 KB of what there is for the display.
    const bool counted = run_until(*session, std::string_view(memory) == "384" ? "376832" : "638976", 900);
    INFO(screen(*session, 80));
    CHECK(counted);
  }
}

TEST_CASE("The Tandy 1000 HX starts the DOS in its ROM (local)", "[ibmpc][tandy]") {
  if (!options().firmware("ibmpc.1000hx-bios")) {
    SKIP("Local Tandy ROMs unavailable");
  }
  auto session = make({{"model", "1000hx"}, {"ram_tandy", "256"}});
  const bool started = run_until(*session, "Run Personal DeskMate", 3000);
  INFO(screen(*session, 80));
  REQUIRE(started);
  type(*session, "\x1B");
  REQUIRE(run_until(*session, "A>", 300));
  type(*session, "VER\n");
  CHECK(run_until(*session, "MS-DOS version 2.11", 200));
  // Its settings are kept with the power off.
  auto* save = session->core().service<emu::SaveRam>();
  REQUIRE(save != nullptr);
  CHECK(save->save_ram().size() == 128);
}

TEST_CASE("The Amstrad PC1512 passes its self-test and starts DOS (local)", "[ibmpc][amstrad]") {
  if (!options().firmware("ibmpc.pc1512-bios-1987-even")) {
    SKIP("Local Amstrad ROMs unavailable");
  }
  for (const char* bios : {"1986", "1987"}) {
    CAPTURE(bios);
    auto session = make({{"model", "pc1512"}, {"bios_pc1512", bios}, {"ram_amstrad", "512"}});
    const bool asked = run_until(*session, "Insert a SYSTEM disk", 3000);
    INFO(screen(*session, 80));
    REQUIRE(asked);
    CHECK(screen(*session, 80).find("512k") != std::string::npos);
    if (insert(*session, 0, "pc1512_flop/system.zip", "46001.img")) {
      run(*session, 60);
      type(*session, "\n");
      REQUIRE(run_until(*session, "MOUSE   Device Driver", 3000));
      REQUIRE(run_until(*session, "A>", 300));
      run(*session, 200);
      type(*session, "VER\n");
      CHECK(run_until(*session, "MS-DOS Version 3.20", 200));
    }
    CHECK(session->core().service<emu::SaveRam>()->save_ram().size() == 50);
  }
}

TEST_CASE("The PCjr, the Tandys and the Amstrad replay exactly from a state (local)", "[ibmpc][pcjr][tandy][amstrad]") {
  if (!options().firmware("ibmpc.pcjr-bios") || !options().firmware("ibmpc.1000hx-bios") ||
      !options().firmware("ibmpc.pc1512-bios-1987-even") || !options().firmware("ibmpc.pc1640-iga-bios") ||
      !options().firmware("ibmpc.1000tx-bios") || !options().firmware("ibmpc.1000tl-rom-even") ||
      !options().firmware("ibmpc.1000sl2-rom-even")) {
    SKIP("Local ROMs unavailable");
  }
  for (const std::string_view model : {"pcjr", "1000hx", "1000tx", "1000tl", "1000sl2", "pc1512", "pc1640"}) {
    CAPTURE(model);
    auto session = make({{"model", model.data()}});
    (void)insert(*session, 0,
                 model == "pcjr"             ? "ibmpcjr_flop/kingqst.zip"
                 : model == "1000hx"         ? "t1000/kingqst.zip"
                 : model.starts_with("1000") ? "t1000/msdos32tx.zip"
                                             : "ibm5150/alleycat.zip",
                 model.starts_with("1000") && model != "1000hx" ? "tandy_1000" : "");
    run(*session, 1500);
    const auto state = session->save_state();
    const std::uint64_t first = replay_hash(*session);
    session->load_state(state);
    CHECK(replay_hash(*session) == first);
  }
}

TEST_CASE("BASIC finds the cards that a PC is given, and sends MIDI (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  auto session = make({{"ram", "64"}, {"sound", "sb-1.5"}, {"mpu401", "true"}});
  REQUIRE(run_until(*session, "Ok", 2000));
  type(*session, "OUT 550,1:OUT 550,0:FOR I=1 TO 9:NEXT:PRINT INP(554)\n"); // 226h and 22Ah
  CHECK(run_until(*session, " 170", 200));
  type(*session, "OUT 817,63:PRINT INP(816)\n"); // the MPU-401's UART mode, which it acknowledges
  CHECK(run_until(*session, " 254", 200));
  std::vector<int> sent;
  session->set_midi_sink([&sent](std::span<const emu::MidiOut::Byte> bytes) {
    for (const emu::MidiOut::Byte& byte : bytes) {
      sent.push_back(byte.value);
    }
  });
  type(*session, "OUT 816,144:OUT 816,60:OUT 816,100\n");
  run(*session, 60);
  CHECK(sent == std::vector<int>{144, 60, 100});
  // An envelope that sounds at once, and a note.
  type(*session, "10 DATA 32,1,35,1,64,16,67,0,96,240,99,240,128,119,131,119,160,152,176,49\n");
  type(*session, "20 FOR I=1 TO 10:READ A,B:OUT 904,A:OUT 905,B:NEXT\nRUN\n");
  int peak = 0;
  for (int i = 0; i < 120; ++i) {
    run(*session, 1);
    for (const std::int16_t sample : session->core().audio().samples) {
      peak = std::max(peak, std::abs(int{sample}));
    }
  }
  INFO(screen(*session, 40));
  CHECK(peak > 2000);
}

TEST_CASE("The PC replays exactly from a state (local)", "[ibmpc]") {
  if (!has_firmware()) {
    SKIP("Local PC ROMs unavailable");
  }
  for (const char* video : {"cga-composite", "hercules"}) {
    CAPTURE(video);
    auto session = make({{"video", video},
                         {"ram", "64"},
                         {"coprocessor", "8087"},
                         {"serial", "mouse"},
                         {"sound", "sb-1.5"},
                         {"mpu401", "true"},
                         {"printer_port", "disney"}});
    (void)insert(*session, 0, "ibm5150/8088mph.zip", "final");
    run(*session, 900);
    const auto state = session->save_state();
    const std::uint64_t first = replay_hash(*session);
    session->load_state(state);
    CHECK(replay_hash(*session) == first);
  }
}

} // namespace vitrine::cores
