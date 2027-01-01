// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sinclair's ZX Printer (the "ZX Printer" setting): BASIC's COPY prints the screen's 176 rows, dot for dot.

#include "cores/registry.h"
#include "devices/printer/zx_printer/zx_printer.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/printer/dot_printout.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::SessionOptions options() {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/zxspectrum",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(zx().firmware());
  return o;
}

emu::SettingsValues sync_for(const char* machine, bool printer) {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string(machine));
  sync.set("zx_printer", printer);
  return sync;
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void key(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const auto* n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

// the display file's byte for pixel row y, column c
std::uint16_t screen_address(int y, int c) {
  return static_cast<std::uint16_t>(0x4000 | ((y & 0xC0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2) | c);
}

std::uint8_t pattern(int y, int c) { return static_cast<std::uint8_t>((y * 37 + c * 11) ^ (c << 3)); }

} // namespace

// The port as the ROM sees it: stopped, bit 6 low (a printer); started, the encoder (bit 0) comes on as the stylus
// passes each dot, and bit 7 as it reaches the paper.
TEST_CASE("ZX Printer: its port", "[zx][zxprinter]") {
  devices::ZxPrinter p(69888);
  CHECK(p.read(0) == 0x3E);
  CHECK(devices::ZxPrinter::decodes(0x00FB));
  CHECK(!devices::ZxPrinter::decodes(0x00FE));
  p.write(0x00, 1000);  // the motor on, fast; the stylus off
  CHECK(p.running());
  CHECK((p.read(1000) & 0x80) == 0);           // at dot time -64: not at the paper yet
  CHECK((p.read(1000 + 220 * 60) & 0x80) != 0);  // -4: the stylus reaching it
  CHECK((p.read(1000 + 220 * 64) & 0x01) != 0);  // past the last dot written: the encoder
  p.write(0x80, 1000 + 220 * 64);              // the stylus on from dot 0
  p.write(0x00, 1000 + 220 * 72);              // and off from dot 8
  p.write(0x04, 1000 + 220 * 80);              // stopped: the line printed
  CHECK(!p.running());
  REQUIRE(p.printed().size() == devices::ZxPrinter::kRowBytes);
  CHECK(p.printed()[0] == 0xFF);
  CHECK(p.printed()[1] == 0x00);
}

TEST_CASE("ZX Printer: recognises an 8x8 character row", "[zx][zxprinter]") {
  devices::ZxPrinter p(69888);
  std::array<std::uint8_t, 128 * 8> font{};
  const std::array<std::uint8_t, 8> a = {0x18, 0x3C, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00};
  const std::array<std::uint8_t, 8> b = {0x7C, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x7C, 0x00};
  for (int row = 0; row < 8; ++row) {
    font[static_cast<std::size_t>('A' * 8 + row)] = a[static_cast<std::size_t>(row)];
    font[static_cast<std::size_t>('B' * 8 + row)] = b[static_cast<std::size_t>(row)];
  }
  p.set_character_source([] { return static_cast<std::uint16_t>(0); },
                         [&font](std::uint16_t address) { return font[address]; });

  for (int row = 0; row < 8; ++row) {
    const std::int64_t start = 1000 + static_cast<std::int64_t>(row) * 220 * 384;
    p.write(0x00, start);
    for (int column = 0; column < devices::ZxPrinter::kWidth; ++column) {
      bool on = false;
      if (column < 8) {
        on = ((a[static_cast<std::size_t>(row)] >> (7 - column)) & 1) != 0;
      } else if (column < 16) {
        on = ((b[static_cast<std::size_t>(row)] >> (15 - column)) & 1) == 0;
      }
      p.write(on ? 0x80 : 0x00, start + static_cast<std::int64_t>(220) * (64 + column));
    }
    if (row < 7) {
      p.clear_printed(); // a frame ends, and the line of text goes on
    } else {
      p.write(0x04, start + static_cast<std::int64_t>(220) * 320); // the motor stops after the eighth row
    }
  }

  const std::string text(p.printed_text().begin(), p.printed_text().end());
  CHECK(text == "AB\n");
}

// COPY on a 48K: the 176 rows of the screen above the editing lines, each as the screen has it.
TEST_CASE("ZX Printer: COPY prints the screen", "[zx][zxprinter]") {
  host::Session s(zx(), sync_for("ZXSpectrum48", true), emu::SettingsValues(zx().settings_schema()), options());
  REQUIRE(s.printer_dot_width() == 256);
  host::DotPrintout out;
  std::vector<std::uint8_t> rows;
  s.set_printer_dots_sink([&](int width, std::span<const std::uint8_t> r) {
    out.add(width, r);
    rows.insert(rows.end(), r.begin(), r.end());
  });
  run(s, 150);
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  for (int y = 0; y < 176; ++y) {
    for (int c = 0; c < 32; ++c) {
      bus->poke(screen_address(y, c), pattern(y, c));
    }
  }
  key(s, {"Key Z"});  // COPY
  key(s, {"Key Return"});
  run(s, 600);
  REQUIRE(out.rows() == 176);
  CHECK(out.png().size() > 100);
  REQUIRE(rows.size() == 176 * 32);
  int wrong = 0;
  for (int y = 0; y < 176; ++y) {
    for (int c = 0; c < 32; ++c) {
      if (rows[static_cast<std::size_t>(y * 32 + c)] != pattern(y, c)) {
        if (wrong++ < 5) {
          UNSCOPED_INFO("row " << y << " column " << c << ": " << int(rows[static_cast<std::size_t>(y * 32 + c)])
                               << " for " << int(pattern(y, c)));
        }
      }
    }
  }
  CHECK(wrong == 0);
}

// Without one, COPY finds no printer (bit 6 high) and prints nothing; the machine has no printer service.
TEST_CASE("ZX Printer: not fitted", "[zx][zxprinter]") {
  host::Session s(zx(), sync_for("ZXSpectrum48", false), emu::SettingsValues(zx().settings_schema()), options());
  CHECK(!s.has_printer());
  CHECK(s.printer_dot_width() == 0);
  // the +2A's expansion port doesn't take it
  host::Session p3(zx(), sync_for("ZXSpectrum128Plus2a", true), emu::SettingsValues(zx().settings_schema()), options());
  CHECK(p3.printer_dot_width() == 0);
}

// With the +D its port is the +D's: the two can't be fitted together. (Local: the +D's ROM.)
TEST_CASE("ZX Printer: not with the +D (local)", "[zx][zxprinter][local]") {
  if (!std::filesystem::exists(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/zxspectrum/plusd.rom")) {
    SKIP("the +D's ROM is local only");
  }
  auto sync = sync_for("ZXSpectrum48", true);
  sync.set("disk_interface", std::string("PlusD"));
  std::string error;
  try {
    host::Session bad(zx(), sync, emu::SettingsValues(zx().settings_schema()), options());
  } catch (const std::exception& e) {
    error = e.what();
  }
  CHECK(error.find("ZX Printer") != std::string::npos);
}

// Printing mid-run: a state saved at N/2 and reloaded runs the same.
TEST_CASE("ZX Printer: determinism", "[zx][zxprinter]") {
  const auto report = host::verify_determinism(zx(), sync_for("ZXSpectrum48", true), 200, 1, options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}
