// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Romantic Robot's Multiface (the "Multiface" setting): the red button opens its menu over the running program, and
// "return" puts the program back as it was; the button works again after. The One on a 48K, the 128 on a 128, the 3
// on a +3. Local: the ROMs (TOSEC's) in tests/data/local/firmware/zxspectrum/multiface; otherwise each skips.

#include "cores/registry.h"
#include "cores/zxspectrum/hardware/input.h"
#include "cores/zxspectrum/hardware/multiface.h"
#include "cores/zxspectrum/media/snapshot.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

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

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/zxspectrum",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

bool have(const char* id) {
  for (const auto& r : zx().firmware()) {
    if (r.id == id) {
      return firmware().resolve(r).found();
    }
  }
  return false;
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const auto* n : names) {
    bool found = false;
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == n) {
        in.set_pressed(i, true);
        found = true;
      }
    }
    REQUIRE(found);
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  run(s, 6);
}

std::vector<std::uint32_t> frame(host::Session& s) {
  const auto v = s.core().video();
  std::vector<std::uint32_t> px;
  for (int y = 0; y < v.height; ++y) {
    const auto row = v.row(y);
    px.insert(px.end(), row.begin(), row.end());
  }
  return px;
}

struct Case {
  const char* machine;
  const char* multiface;
  const char* rom;
  int boot_frames;
};

} // namespace

TEST_CASE("Multiface: the red button opens its menu, and return puts the program back (local)", "[zx][multiface][local]") {
  for (const auto& c : {Case{"ZXSpectrum48", "One", "zx.mf1", 200}, Case{"ZXSpectrum128", "M128", "zx.mf128", 250},
                        Case{"ZXSpectrum128Plus3", "M3", "zx.mf3", 250}}) {
    INFO(c.multiface);
    if (!have(c.rom)) {
      WARN(std::string("skipped: ") + c.rom + " is local only");
      continue;
    }
    host::SessionOptions o;
    o.firmware = firmware().provider(zx().firmware());
    emu::SettingsValues sync(zx().sync_schema());
    sync.set("machine", std::string(c.machine));
    sync.set("multiface", std::string(c.multiface));
    host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
    run(s, c.boot_frames);
    const auto before = frame(s);
    for (int time = 0; time < 2; ++time) {
      INFO("press " << time + 1);
      press(s, {"Red Button"});
      run(s, 50);
      CHECK(frame(s) != before);  // its menu, on the bottom lines
      press(s, {"Key R"});        // return
      run(s, 50);
      CHECK(frame(s) == before);
    }
  }
}

// A snapshot taken with the Multiface's menu open (SZX: its MFCE block) and loaded into a fresh machine with the same
// Multiface: R returns to the program, as the Multiface's RAM and paging came with it.
TEST_CASE("Multiface: an SZX snapshot carries it, menu open (local)", "[zx][multiface][snapshot][local]") {
  for (const auto& c : {Case{"ZXSpectrum48", "One", "zx.mf1", 200}, Case{"ZXSpectrum128Plus3", "M3", "zx.mf3", 250}}) {
    INFO(c.multiface);
    if (!have(c.rom)) {
      WARN(std::string("skipped: ") + c.rom + " is local only");
      continue;
    }
    host::SessionOptions o;
    o.firmware = firmware().provider(zx().firmware());
    emu::SettingsValues sync(zx().sync_schema());
    sync.set("machine", std::string(c.machine));
    sync.set("multiface", std::string(c.multiface));
    host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
    run(s, c.boot_frames);
    const auto before = frame(s);
    press(s, {"Red Button"});
    run(s, 50);
    auto* exporter = s.core().service<emu::SnapshotExport>();
    REQUIRE(exporter != nullptr);
    CHECK(exporter->snapshot_extension() == "szx");
    exporter->request_snapshot();
    run(s, 1);
    const auto snap = exporter->take_snapshot();
    REQUIRE(snap);
    const auto read = cores::zx::read_szx(*snap);
    REQUIRE(read.multiface);
    CHECK(read.multiface->one == (std::string(c.multiface) == "One"));

    host::Session t(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
    run(t, 20);
    auto* bay = t.core().service<emu::MediaBay>();
    REQUIRE(bay != nullptr);
    std::size_t slot = 0;
    for (std::size_t i = 0; i < bay->slots().size(); ++i) {
      if (bay->slots()[i].id == "snapshot") {
        slot = i;
      }
    }
    t.insert_media(slot, *snap, "menu.szx");
    run(t, 50);
    CHECK(frame(t) != before);  // the menu, still
    press(t, {"Key R"});
    run(t, 50);
    CHECK(frame(t) == before);
  }
}

// The MFCE block reads back as written, and a snapshot without a Multiface has none.
TEST_CASE("Multiface: the SZX MFCE block", "[zx][multiface][snapshot]") {
  namespace zx = cores::zx;
  zx::Snapshot snap;
  snap.banks[5] = std::vector<std::uint8_t>(0x4000, 0);
  snap.banks[2] = std::vector<std::uint8_t>(0x4000, 0);
  snap.banks[0] = std::vector<std::uint8_t>(0x4000, 0);
  CHECK(!zx::read_szx(zx::write_szx(snap)).multiface);
  zx::Snapshot::Multiface m;
  m.one = false;
  m.paged = true;
  m.lockout = true;
  m.red_disabled = true;
  for (std::size_t i = 0; i < m.ram.size(); ++i) {
    m.ram[i] = static_cast<std::uint8_t>(i * 7);
  }
  snap.multiface = m;
  const auto back = zx::read_szx(zx::write_szx(snap)).multiface;
  REQUIRE(back);
  CHECK(!back->one);
  CHECK(back->paged);
  CHECK(back->lockout);
  CHECK(back->red_disabled);
  CHECK(back->ram == m.ram);
}

// With the Multiface One fitted, a state saved at N/2 and reloaded runs the same.
TEST_CASE("Multiface: determinism on a 48K (local)", "[zx][multiface][local]") {
  if (!have("zx.mf1")) {
    SKIP("the Multiface One's ROM is local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("multiface", std::string("One"));
  const auto report = host::verify_determinism(zx(), sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// Paging by its ports, as Fuse decodes them: the One pages in at IN &9F and out at IN &1F; the 128 and 3 hide until
// their button has been used.
TEST_CASE("Multiface: its ports page it in and out", "[zx][multiface]") {
  std::vector<std::uint8_t> rom(cores::zx::Multiface::kSize, 0xAA);
  cores::zx::Multiface one(cores::zx::Multiface::Kind::One, rom);
  std::uint8_t v = 0;
  CHECK(!one.read_port(0xFE, 0, v));  // the ULA's port is not its
  CHECK(one.read_port(0x9F, 0, v));
  CHECK(one.paged());
  CHECK(one.read(0x0000) == 0xAA);
  one.write(0x2000, 0x55);
  one.write(0x0000, 0x00);  // (ROM)
  CHECK(one.read(0x2000) == 0x55);
  CHECK(one.read(0x0000) == 0xAA);
  CHECK(one.read_port(0x1F, 0, v));
  CHECK(!one.paged());

  cores::zx::Multiface m128(cores::zx::Multiface::Kind::M128, rom);
  CHECK(m128.read_port(0xBF, 0, v));
  CHECK(!m128.paged());  // hidden until used
  m128.set_button(true);
  CHECK(m128.nmi());
  m128.on_fetch(0x0066);
  CHECK(m128.paged());
  m128.set_button(false);
  m128.set_button(true);
  CHECK(!m128.nmi());  // spent until an OUT arms it
  m128.set_button(false);
  m128.write_port(0x3F, 0);  // A7 low while paged: hidden again
  CHECK(m128.read_port(0x3F, 0, v));
  CHECK(!m128.paged());
  CHECK(m128.read_port(0xBF, 0x08, v));
  CHECK(!m128.paged());
  m128.set_button(true);
  CHECK(m128.nmi());  // armed again by the OUT
}

TEST_CASE("Multiface One: the switch and Kempston port", "[zx][multiface]") {
  std::vector<std::uint8_t> rom(cores::zx::Multiface::kSize, 0xAA);
  cores::zx::Multiface on(cores::zx::Multiface::Kind::One, rom, true);
  cores::zx::Keyboard keyboard;
  cores::zx::Joystick joystick(cores::zx::JoystickType::Kempston, 1);
  std::uint8_t v = 0;

  CHECK(on.read_port(0x9F, 0, v));
  CHECK(on.paged());
  joystick.set(0, true, keyboard);
  std::uint8_t mf_value = 0xFF;
  CHECK(on.read_port(0x1F, 0, mf_value));
  CHECK(!on.paged());
  const std::uint8_t port_value = static_cast<std::uint8_t>(joystick.line() & mf_value);
  CHECK(port_value == static_cast<std::uint8_t>(joystick.line()));

  cores::zx::Multiface off(cores::zx::Multiface::Kind::One, rom, false);
  CHECK(off.read_port(0x9F, 0, v));
  CHECK(!off.paged());
  off.set_button(true);
  CHECK(!off.nmi());
}
