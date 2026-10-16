// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& model, bool snow) {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", model);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("ula_snow", snow);
  settings.set("gigascreen_blend", false);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

struct Picture {
  int changed_cells = 0;    // 8-pixel cells that differ from the screen memory's own picture
  int unexplained = 0;      // ...that aren't the cell to their left (a repeated pair) or a row-R byte
};

// The zxdesign.info snow test (DI; LD A,i; LD I,A; EI) with a JR $ loop after it, over a screen whose
// bitmap bytes are their own column number (so a repeated pair shows as the column before), black
// ink on white paper. Compares the picture with what the screen memory holds.
Picture run_snow_test(const std::string& model, std::uint8_t i, bool snow) {
  auto s = boot(model, snow);
  run(*s, 300);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  for (int a = 0x4000; a < 0x5800; ++a) {
    bus->poke(static_cast<std::uint64_t>(a), static_cast<std::uint8_t>((a & 0x1F) * 8 + 1));
  }
  for (int a = 0x5800; a < 0x5B00; ++a) {
    bus->poke(static_cast<std::uint64_t>(a), 0x38);
  }
  const std::vector<std::uint8_t> program = {0xF3, 0x3E, i, 0xED, 0x47, 0xFB, 0x18, 0xFE};
  for (std::size_t k = 0; k < program.size(); ++k) {
    bus->poke(0x8000 + k, program[k]);
  }
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  run(*s, 3);
  const auto v = s->core().video();
  // the full border: 48 pixels each side of the 256 x 192 screen
  Picture p;
  for (int y = 0; y < 192; ++y) {
    const auto row = v.row(48 + y);
    for (int col = 0; col < 32; ++col) {
      std::uint8_t shown = 0;
      for (int b = 0; b < 8; ++b) {
        if ((row[48 + col * 8 + b] & 0xFFFFFF) == 0) {
          shown = static_cast<std::uint8_t>(shown | (0x80 >> b));
        }
      }
      const auto expected = static_cast<std::uint8_t>(col * 8 + 1);
      if (shown == expected) {
        continue;
      }
      ++p.changed_cells;
      // a repeated pair shows the column before; a row-R read (low 7 address bits from R) shows any
      // column's byte, which this pattern makes col*8+1 for some col
      const bool repeat = col > 0 && shown == static_cast<std::uint8_t>((col - 1) * 8 + 1);
      const bool row_r = (shown & 7) == 1;
      if (!repeat && !row_r) {
        ++p.unexplained;
      }
    }
  }
  return p;
}

} // namespace

TEST_CASE("ULA snow: I in contended memory corrupts the picture on the 48K and 128K only", "[zx][ula][snow]") {
  // I = 0: never
  CHECK(run_snow_test("ZXSpectrum48", 0x00, true).changed_cells == 0);
  // I = &40: snow, every corrupted cell a repeated pair or a row-R read
  const auto snow48 = run_snow_test("ZXSpectrum48", 0x40, true);
  CHECK(snow48.changed_cells > 0);
  CHECK(snow48.unexplained == 0);
  // the setting off: a clean picture
  CHECK(run_snow_test("ZXSpectrum48", 0x40, false).changed_cells == 0);
  // the 128 snows too; the +3's gate array doesn't
  CHECK(run_snow_test("ZXSpectrum128", 0x40, true).changed_cells > 0);
  CHECK(run_snow_test("ZXSpectrum128Plus3", 0x40, true).changed_cells == 0);
}
