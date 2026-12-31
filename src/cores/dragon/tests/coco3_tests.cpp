// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tandy Color Computer 3: both models boot Super Extended BASIC, take typing, and replay deterministically.
// The ROMs are local only (tests/data/local/firmware/coco3); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware";
}

bool have_roms(const char* rom) {
  return std::filesystem::exists(firmware_dir() / "coco3" / rom);
}

host::SessionOptions options() {
  const auto* f = cores::find_core("dragon");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& ram = "128K", const std::string& dos = "None",
                             bool printer = false) {
  const auto* f = cores::find_core("dragon");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("ram", ram);
  sync.set("dos", dos);
  sync.set("printer", printer);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& ram = "128K",
                                    const std::string& dos = "None", bool printer = false) {
  const auto* f = cores::find_core("dragon");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(model, ram, dos, printer),
                                         emu::SettingsValues(f->settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// The text screen (32 x 16 at &0400) as ASCII: the VDG's characters are &00-&3F inverse, &40-&7F normal.
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  for (int r = 0; r < 16; ++r) {
    for (int x = 0; x < 32; ++x) {
      int c = bus->peek(0x0400 + static_cast<std::uint64_t>(r * 32 + x)) & 0x7F;
      c &= 0x3F;
      c = c < 0x20 ? c + 0x40 : c;
      out.push_back(static_cast<char>(c));
    }
    out.push_back('\n');
  }
  return out;
}

void type(host::Session& s, std::initializer_list<std::initializer_list<const char*>> keys) {
  for (const auto& chord : keys) {
    auto in = s.make_input();
    for (const char* k : chord) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    run(s, 4, &in);
    run(s, 4);
  }
}

} // namespace

TEST_CASE("CoCo 3: both models boot to Super Extended BASIC (local)", "[dragon]") {
  for (const auto& [model, rom] : {std::pair{"CoCo3", "coco3.rom"}, std::pair{"CoCo3PAL", "coco3p.rom"}}) {
    if (!have_roms(rom)) {
      SKIP("The CoCo 3 ROMs are not in tests/data/local/firmware/coco3");
    }
    INFO(model);
    auto s = boot(model);
    run(*s, 200);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("EXTENDED COLOR BASIC 2.0") != std::string::npos);
    CHECK(text.find("OK") != std::string::npos);
    // 59.69 Hz (NTSC: 14.31818 MHz over 912 x 263) and 50.04 Hz (PAL: 14.2375 MHz over 912 x 312)
    const double rate = s->core().refresh_rate().to_double();
    CHECK(rate > (std::string(model) == "CoCo3" ? 59.6 : 49.9));
    CHECK(rate < (std::string(model) == "CoCo3" ? 59.8 : 50.2));
  }
}

TEST_CASE("CoCo 3: BASIC takes typing (PRINT 6*7) (local)", "[dragon]") {
  if (!have_roms("coco3.rom")) {
    SKIP("The CoCo 3 ROMs are not in tests/data/local/firmware/coco3");
  }
  auto s = boot("CoCo3");
  run(*s, 200);
  type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key 6"}, {"Key SHIFT", "Key Colon"}, {"Key 7"},
            {"Key ENTER"}});
  run(*s, 20);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("PRINT6*7") != std::string::npos);
  CHECK(text.find(" 42") != std::string::npos);
}

TEST_CASE("CoCo 3: BASIC prints with PRINT #-2 through the serial printer (local)", "[dragon][printer]") {
  if (!have_roms("coco3.rom")) {
    SKIP("The CoCo 3 ROMs are not in tests/data/local/firmware/coco3");
  }
  auto s = boot("CoCo3", "128K", "None", true);
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 200);
  type(*s, {{"Key P"},
            {"Key R"},
            {"Key I"},
            {"Key N"},
            {"Key T"},
            {"Key SHIFT", "Key 3"},
            {"Key Minus"},
            {"Key 2"},
            {"Key Comma"},
            {"Key SHIFT", "Key 2"},
            {"Key H"},
            {"Key E"},
            {"Key L"},
            {"Key L"},
            {"Key O"},
            {"Key SHIFT", "Key 2"},
            {"Key ENTER"}});
  run(*s, 100);
  CHECK(out == "HELLO\r");
}

TEST_CASE("CoCo 3: the 512K model boots, and its RAM is there (local)", "[dragon]") {
  if (!have_roms("coco3.rom")) {
    SKIP("The CoCo 3 ROMs are not in tests/data/local/firmware/coco3");
  }
  auto s = boot("CoCo3", "512K");
  run(*s, 200);
  CHECK(screen(*s).find("OK") != std::string::npos);
  auto* mem = s->core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  CHECK(mem->main_memory()->size() == 512 * 1024);
}

TEST_CASE("CoCo 3: both models replay deterministically from a savestate (local)", "[dragon]") {
  const auto* f = cores::find_core("dragon");
  for (const auto& [model, rom] :
       {std::pair{"CoCo3", "coco3.rom"}, std::pair{"CoCo3PAL", "coco3p.rom"}}) {
    if (!have_roms(rom)) {
      SKIP("The CoCo 3 ROMs are not in tests/data/local/firmware/coco3");
    }
    INFO(model);
    const auto report = host::verify_determinism(*f, sync_for(model), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

// The picture as the machine shows it: BASIC's text black on a green field (the VDG's INV and palette registers
// 12-13), the black border of a VDG text screen, and one field a frame (BASIC's TIMER, counted at the field
// sync, goes up by one a frame).
TEST_CASE("CoCo 3: BASIC's screen is black on green, a field a frame (local)", "[dragon]") {
  if (!have_roms("coco3.rom")) {
    SKIP("The CoCo 3 ROMs are not in tests/data/local/firmware/coco3");
  }
  auto s = boot("CoCo3");
  run(*s, 200);
  const auto view = s->core().video();
  REQUIRE(view.pixels != nullptr);
  const auto pixel = [&](int x, int y) { return view.row(y)[static_cast<std::size_t>(x)]; };
  const auto green = [](std::uint32_t p) { return ((p >> 8) & 0xFF) > 0xC0 && ((p >> 16) & 0xFF) < 0x40; };
  const auto black = [](std::uint32_t p) { return (p & 0xFFFFFF) == 0; };
  // the field, at the screen's middle (rows of spaces), and the border at the picture's corner
  CHECK(green(pixel(view.width / 2, view.height * 3 / 4)));
  CHECK(black(pixel(2, 2)));

  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  const auto timer = [&] { return bus->peek(0x0112) * 256 + bus->peek(0x0113); };
  const auto before = timer();
  run(*s, 60);
  const auto counted = timer() - before;
  CHECK(counted >= 58);
  CHECK(counted <= 61);
}
