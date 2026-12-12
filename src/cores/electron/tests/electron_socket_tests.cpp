// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Plus 1's rear socket's expansion cartridges (machine.h, Socket): the disc interfaces read their discs, the
// Sound Expansions' SN76489 sounds, every device boots. The ROMs are TOSEC's Expansion Carts and the test discs, local
// only (tests/data/local); without them these skip.

#include "electron_test_support.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

using namespace vitrine;
using namespace vitrine::electron_test;

namespace {

std::unique_ptr<host::Session> boot_with(const std::string& rear) {
  const auto* f = cores::find_core("electron");
  REQUIRE(f != nullptr);
  auto sync = sync_for(true, "None");
  sync.set("rear_socket", rear);
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), options());
}

bool have(const char* rom) { return have_roms() && std::filesystem::exists(firmware_dir() / rom); }

void type_line(host::Session& s, const std::string& text) {
  auto press = [&](std::initializer_list<std::string> keys) {
    auto in = s.make_input();
    for (const auto& k : keys) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    for (int i = 0; i < 3; ++i)
      s.run_frame(in);
    for (int i = 0; i < 3; ++i)
      s.run_frame(s.make_input());
  };
  for (const char c : text) {
    switch (c) {
    case '*':
      press({"Key SHIFT", "Key Colon"});
      break;
    case ':':
      press({"Key Colon"});
      break;
    case '&':
      press({"Key SHIFT", "Key 6"});
      break;
    case '?':
      press({"Key SHIFT", "Key Slash"});
      break;
    case '=':
      press({"Key SHIFT", "Key Minus"});
      break;
    default:
      press({std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
      break;
    }
  }
  press({"Key RETURN"});
}

} // namespace

TEST_CASE("Electron rear socket: each device boots to BASIC (local)", "[electron]") {
  struct Case {
    const char* rear;
    const char* rom; // (needed)
    const char* banner;
  };
  for (const auto& c : {Case{"Pegasus400", "peg400.rom", "PEGASUS 400"}, Case{"AP3", "ap3.rom", "PRES ADFS"},
                        Case{"AP4", "acp_dfs220.rom", "1770 DFS"}, Case{"SoundExpansion", "sndexp100.rom", ""},
                        Case{"SoundExpansion3", "sound_expansion_3.0.rom", ""}, Case{"ABR", "plus1.rom", ""},
                        Case{"AQR", "plus1.rom", ""}}) {
    INFO(c.rear);
    if (!have(c.rom)) {
      continue;
    }
    auto s = boot_with(c.rear);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("BASIC") != std::string::npos);
    CHECK(text.find(c.banner) != std::string::npos);
  }
}

TEST_CASE("Electron rear socket: the disc interfaces read their discs (local)", "[electron]") {
  const auto ssd = media_dir() / "ssd" / "camelot.ssd";
  const auto adm = media_dir() / "adfs" / "test.adm";
  struct Case {
    const char* rear;
    const char* rom;
    std::filesystem::path disc;
    const char* expect;
  };
  for (const auto& c : {Case{"Pegasus400", "peg400.rom", ssd, "CAMELOT"}, Case{"AP4", "acp_dfs220.rom", ssd, "CAMELOT"},
                        Case{"AP3", "ap3.rom", adm, "HELLO"}}) {
    INFO(c.rear);
    if (!have(c.rom) || !std::filesystem::exists(c.disc)) {
      continue;
    }
    auto s = boot_with(c.rear);
    run(*s, 50);
    s->insert_media(slot_of(*s, "drive_0"), read_file(c.disc), c.disc.filename().string());
    type_line(*s, "*CAT");
    run(*s, 300);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(c.expect) != std::string::npos);
  }
}

TEST_CASE("Electron rear socket: the Sound Expansion's SN76489 sounds (local)", "[electron]") {
  struct Case {
    const char* rear;
    const char* rom;
    const char* poke;
  };
  for (const auto& c : {Case{"Cartridge", "plus1.rom", "?&FC84=144:?&FC85=0:?&FC85=1"},
                        Case{"SoundExpansion", "sndexp100.rom", "?&FC84=144:?&FC85=0:?&FC85=1"},
                        Case{"SoundExpansion3", "sound_expansion_3.0.rom", "?&FC98=144:?&FC99=0:?&FC99=1"}}) {
    INFO(c.rear);
    if (!have(c.rom)) {
      continue;
    }
    auto s = boot_with(c.rear);
    run(*s, 100);
    type_line(*s, c.poke); // tone 1 at full volume
    double sum = 0;
    std::size_t n = 0;
    for (int i = 0; i < 50; ++i) {
      s->run_frame(s->make_input());
      for (const auto v : s->core().audio().samples) {
        sum += static_cast<double>(v) * v;
        ++n;
      }
    }
    const double rms = n > 0 ? std::sqrt(sum / static_cast<double>(n)) : 0;
    INFO("rms " << rms);
    if (std::string(c.rear) == "Cartridge") {
      CHECK(rms < 10); // (no chip there)
    } else {
      CHECK(rms > 500);
    }
  }
}

TEST_CASE("Electron rear socket: the Cumana reads a double-density DFS disc (local)", "[electron]") {
  if (!have("cumana100.rom")) {
    SKIP("The Cumana's ROM is not in tests/data/local/firmware/electron");
  }
  // an ADFS M-sized image (80 tracks of 16 MFM sectors, one side): the Cumana's DFS reads double density only; its
  // catalogue's title in sector 0 as Acorn's
  std::vector<std::uint8_t> disc(80 * 16 * 256, 0);
  const char title[] = "VITRINE ";
  std::memcpy(disc.data(), title, 8);
  std::memcpy(disc.data() + 8, "HELLO  $", 8);
  disc[256 + 5] = 8;                          // one file
  disc[256 + 6] = 0x05;                       // (option 0; the sector count's high bits)
  disc[256 + 7] = 0x00;                       // 1280 sectors
  disc[256 + 8 + 4] = 0x10;                   // its length &10
  disc[256 + 8 + 7] = 2;                      // at sector 2
  auto s = boot_with("Cumana");
  run(*s, 50);
  s->insert_media(slot_of(*s, "drive_0"), disc, "dd.adm");
  run(*s, 400);
  type_line(*s, "*CAT");
  run(*s, 300);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("VITRINE") != std::string::npos);  // its title: read in MFM from track 0
  // (its own catalogue's layout differs from Acorn's beyond the title: not known, so not checked)
}

TEST_CASE("Electron rear socket: a disc interface and the Plus 3 can't both be fitted", "[electron]") {
  if (!have("peg400.rom")) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  const auto* f = cores::find_core("electron");
  auto sync = sync_for(true, "ADFS");
  sync.set("rear_socket", std::string("Pegasus400"));
  CHECK_THROWS(host::Session(*f, sync, emu::SettingsValues(f->settings_schema()), options()));
}
