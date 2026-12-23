// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The KC compact: the CIO's interrupts, the colour ROM, the firmware's start and its floppy unit. Its ROMs are local.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace cpc_test;
using cores::cpc::KcCompactInterrupts;
using vitrine::devices::Z8536;

namespace {

std::filesystem::path kc_firmware(const char* name) { return local_dir() / "firmware" / "amstradcpc" / name; }

bool have_kc_firmware() {
  if (std::filesystem::exists(kc_firmware("kccos.rom")) && std::filesystem::exists(kc_firmware("farben.rom"))) {
    return true;
  }
  WARN("the KC compact's ROMs are not here (tests/data/local/firmware/amstradcpc)");
  return false;
}

// The CIO as the firmware's table at &06B1 sets counter/timer 3 up.
void set_up_counter(KcCompactInterrupts& kc) {
  const auto control = [&](int value) { kc.cio.write(Z8536::Address::Control, static_cast<std::uint8_t>(value)); };
  (void)kc.cio.read(Z8536::Address::Control);
  control(0);
  (void)kc.cio.read(Z8536::Address::Control);
  for (const int v : {0x00, 0x01, 0x22, 0x05, 0x02, 0x06, 0xEE, 0x01, 0x94, 0x1A, 0x00, 0x1B, 0x1A, 0x1E, 0xFC, 0x0C,
                      0x04}) {
    control(v);
  }
  kc.watch_counter();
}

struct Lines {
  KcCompactInterrupts kc;
  int line = 0;  // of 312; VSYNC in the first sixteen

  void step() {
    kc.hsync_rises();
    kc.hsync_falls(line % 312 < 16);
    ++line;
  }
};

} // namespace

TEST_CASE("KC compact: an interrupt every 52 lines, from VSYNC's second HSYNC", "[amstradcpc][kccompact]") {
  Lines lines;
  set_up_counter(lines.kc);
  while (lines.line < 2 * 312) {
    lines.step();
    if (lines.kc.requested()) {
      lines.kc.acknowledge();
    }
  }
  std::vector<int> at;
  while (lines.line < 4 * 312) {
    const int now = lines.line % 312;
    lines.step();
    if (lines.kc.requested()) {
      at.push_back(now);
      lines.kc.acknowledge();
    }
  }
  CHECK(at == std::vector<int>{1, 53, 105, 157, 209, 261, 1, 53, 105, 157, 209, 261});
}

TEST_CASE("KC compact: a late acknowledge and the mode register's bit 4 clear the halving flip-flop",
          "[amstradcpc][kccompact]") {
  Lines lines;
  set_up_counter(lines.kc);
  while (lines.line < 2 * 312 + 1 || !lines.kc.requested()) {
    lines.step();
    if (lines.line <= 2 * 312 + 1) {
      lines.kc.acknowledge();
    }
  }
  SECTION("an acknowledge 30 lines late puts the next off by 26") {
    const int asked = lines.line;
    while (lines.line < asked + 30) {
      lines.step();
    }
    lines.kc.acknowledge();
    while (!lines.kc.requested()) {
      lines.step();
    }
    CHECK(lines.line - asked == 78);
  }
  SECTION("bit 4 with 26 lines counted asks for an interrupt itself") {
    lines.kc.acknowledge();
    const int asked = lines.line;
    while (lines.line < asked + 10) {
      lines.step();
    }
    lines.kc.write_counter_reset();
    CHECK_FALSE(lines.kc.requested());
    while (lines.line < asked + 30) {
      lines.step();
    }
    CHECK_FALSE(lines.kc.requested());
    lines.kc.write_counter_reset();
    CHECK(lines.kc.requested());
  }
}

TEST_CASE("KC compact: it starts, types and shows its colour ROM's colours", "[amstradcpc][kccompact][local]") {
  if (!have_kc_firmware()) {
    return;
  }
  auto s = boot("KCCompact", {{"kc_disk_unit", "false"}});
  CHECK_FALSE(s->controller().find_button("Key F5").has_value());
  CHECK(s->controller().find_button("Key F4").has_value());
  run(*s, 150);
  const auto os = read_file(kc_firmware("kccos.rom"));
  auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "KC compact"));
  CHECK(screen_contains(ram, os, "Ready"));
  type(*s, "print 6*7;peek(0)");
  run(*s, 20);
  ram = ram_of(*s);
  CHECK(screen_contains(ram, os, "42"));
  // the firmware's blue border and yellow ink, at the ROM's half and full levels
  type(*s, "border 3");
  run(*s, 60);
  const auto video = s->core().video();
  REQUIRE(video.pixels != nullptr);
  const auto corner = video.pixels[static_cast<std::size_t>(video.pitch) * 20 + 20] & 0xFFFFFF;
  CHECK(corner == 0x800000);
}

TEST_CASE("KC compact: the firmware's clock counts 300 interrupts a second", "[amstradcpc][kccompact][local]") {
  if (!have_kc_firmware()) {
    return;
  }
  auto config = config_for(cores::cpc::Model::Cpc6128);
  config.model = cores::cpc::Model::KcCompact;
  config.crtc_type = 0;
  config.amsdos_rom.clear();
  config.os_rom = read_file(kc_firmware("kccos.rom"));
  config.colour_rom = read_file(kc_firmware("farben.rom"));
  cores::cpc::Machine m(std::move(config));
  frames(m, 100, false);
  int interrupts = 0;
  for (int i = 0; i < 50; ++i) {
    frames(m, 1, false);
    interrupts += m.ga.interrupts_last_frame;
  }
  CHECK(interrupts == 300);
}

TEST_CASE("KC compact: its floppy unit reads a disk and banks its memory", "[amstradcpc][kccompact][local]") {
  const auto disk = local_dir() / "clones" / "kccompact" / "Robotron KC Compact - Various (TOSEC-v2014-05-13)" /
                    "KC Demo 1 (1989)(VEB Mikroelektronik W. Pieck)[CPCEmu image]" /
                    "KC Demo 1 (1989)(VEB Mikroelektronik W. Pieck)[CPCEmu image].dsk";
  if (!have_kc_firmware() || !std::filesystem::exists(disk)) {
    return;
  }
  auto s = boot("KCCompact");
  s->insert_media(0, read_file(disk), "demo.dsk");
  run(*s, 150);
  const auto os = read_file(kc_firmware("kccos.rom"));
  type(*s, "cat");
  for (int i = 0; i < 600 && !screen_contains(ram_of(*s), os, "free"); ++i) {
    run(*s, 1);
  }
  INFO(screen_dump(ram_of(*s), os));
  CHECK(screen_contains(ram_of(*s), os, "Drive A: user 0"));
  CHECK(screen_contains(ram_of(*s), os, "free"));
}
