// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SID ripper on a program assembled here and run on a C64 (the Open ROMs that ship with Vitrine): BASIC's SYS
// starts code that sets a raster interrupt whose handler calls a "player" at $0846; the player counts in $FB and
// writes the count / 8 to voice 1's frequency, with its waveform and envelope. The ripper must find $0846 as PLAY,
// and the PSID it makes must reproduce the game's registers frame for frame in the jukebox.

#include "cores/jukebox/sid_file.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "jukebox/rip/sid_ripper.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

using namespace vitrine;

namespace {

host::SessionOptions options_for(const char* core) {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(cores::find_core(core)->firmware());
  return o;
}

// 10 SYS 2061, then the code at $080D.
std::vector<std::uint8_t> test_program() {
  std::vector<std::uint8_t> p = {0x01, 0x08,                                                     // load at $0801
                                 0x0B, 0x08, 0x0A, 0x00, 0x9E, '2', '0', '6', '1', 0x00, 0x00, 0x00};  // 10 SYS2061
  const std::vector<std::uint8_t> code = {
      0x78,                    // $080D SEI
      0xA9, 0x7F, 0x8D, 0x0D, 0xDC,  // LDA #$7F : STA $DC0D  (no CIA interrupts)
      0xAD, 0x0D, 0xDC,              // LDA $DC0D
      0xA9, 0x01, 0x8D, 0x1A, 0xD0,  // LDA #$01 : STA $D01A  (the raster interrupt)
      0xA9, 0x1B, 0x8D, 0x11, 0xD0,  // LDA #$1B : STA $D011
      0xA9, 0x80, 0x8D, 0x12, 0xD0,  // LDA #$80 : STA $D012
      0xA9, 0x38, 0x8D, 0x14, 0x03,  // LDA #<handler : STA $0314
      0xA9, 0x08, 0x8D, 0x15, 0x03,  // LDA #>handler : STA $0315
      0xA9, 0x0F, 0x8D, 0x18, 0xD4,  // LDA #$0F : STA $D418
      0x58,                          // CLI
      0x4C, 0x35, 0x08,              // $0835 JMP $0835
      // $0838: the handler (the KERNAL has pushed A, X and Y)
      0x20, 0x46, 0x08,                    // JSR $0846
      0xA9, 0x01, 0x8D, 0x19, 0xD0,        // LDA #$01 : STA $D019
      0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40,  // PLA : TAY : PLA : TAX : PLA : RTI
      // $0846: the player
      0xE6, 0xFB, 0xA5, 0xFB,        // INC $FB : LDA $FB
      0x4A, 0x4A, 0x4A,              // LSR : LSR : LSR
      0x8D, 0x00, 0xD4,              // STA $D400
      0xA9, 0x21, 0x8D, 0x04, 0xD4,  // LDA #$21 : STA $D404
      0xA9, 0x09, 0x8D, 0x05, 0xD4,  // LDA #$09 : STA $D405
      0x60,                          // RTS
  };
  p.insert(p.end(), code.begin(), code.end());
  return p;
}

} // namespace

TEST_CASE("SID ripper: finds an interrupt-driven player and rips it as a PSID that plays the same", "[jukebox][rip][c64]") {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("C64Pal"));
  sync.set("rom_set", std::string("OpenRoms"));
  sync.set("drive", std::string("None"));
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options_for("c64"));
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slot = host::media_slot_for("music.prg", *bay);
  REQUIRE(slot.has_value());
  jukebox::SidRipper ripper(s);
  s.insert_media(*slot, test_program(), "music.prg");
  const auto idle = s.make_input();
  for (int i = 0; i < 50 * 20 && (ripper.tunes().empty() || ripper.tunes().back().registers.size() < 400); ++i) {
    s.run_frame(idle);
    ripper.frame_done();
  }
  REQUIRE(ripper.tunes().size() == 1);
  auto tune = ripper.tunes().front();
  CHECK(tune.play == 0x0846);
  CHECK(tune.raster);
  CHECK(tune.low_used.test(0xFB));  // the player's counter, put back by the PSID's INIT
  jukebox::verify(tune, "Test", options_for("jukebox"));
  CHECK(tune.match > 0.95);
  const auto psid = cores::sid::parse_sid(tune.psid);
  REQUIRE(psid.has_value());
  CHECK(psid->load >= 0x07E8);
  CHECK((psid->speed & 1) == 0);  // the screen's rate
}

// Which media the music finder plays on a C64: its disks, programs and cartridges by extension, a tape by its
// header (a Spectrum's .tap goes to the Spectrum).
TEST_CASE("SID ripper: the C64's media are told from the Spectrum's", "[jukebox][rip][c64]") {
  using vitrine::jukebox::is_c64_medium;
  const std::vector<std::uint8_t> none;
  CHECK(is_c64_medium("Game.D64", none));
  CHECK(is_c64_medium("game.prg", none));
  CHECK(is_c64_medium("game.crt", none));
  CHECK_FALSE(is_c64_medium("game.tzx", none));
  CHECK_FALSE(is_c64_medium("game.dsk", none));
  std::vector<std::uint8_t> c64_tap = {'C', '6', '4', '-', 'T', 'A', 'P', 'E', '-', 'R', 'A', 'W', 1, 0, 0, 0, 4, 0, 0, 0,
                                       0x30, 0x30, 0x30, 0x30};
  CHECK(is_c64_medium("game.tap", c64_tap));
  const std::vector<std::uint8_t> zx_tap = {0x13, 0x00, 0x00, 0x00, 'G', 'a', 'm', 'e'};
  CHECK_FALSE(is_c64_medium("game.tap", zx_tap));
}
