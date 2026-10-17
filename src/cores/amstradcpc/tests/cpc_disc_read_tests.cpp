// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcDiskReadTests and CpcPinballDreamsTests (local media, not in the repository):
// AMSDOS catalogues Shaker's disc, spins the drive up and down again, and fails a missing file cleanly; an
// 80-track Pinball Dreams goes in a 3.5" drive and loads a table past track 42 (slow: run with [.slow]).

#include "cores/amstradcpc/tests/cpc_test_support.h"

using namespace cpc_test;

namespace {

std::optional<std::vector<std::uint8_t>> local_disc(const std::filesystem::path& p) {
  if (!std::filesystem::exists(p)) {
    return std::nullopt;
  }
  return read_file(p);
}

std::unique_ptr<host::Session> booted_with(const std::vector<std::uint8_t>& disc, const std::string& name) {
  auto s = boot();
  s->insert_media(0, disc, name);  // drive A is the first slot on a machine with a drive
  run(*s, 250);
  return s;
}

bool screen_has(host::Session& s, const std::string& what) {
  return screen_contains(ram_of(s), read_file(firmware_dir() / "os6128.rom"), what);
}

} // namespace

TEST_CASE("CPC disc: CAT reads Shaker's directory (local)", "[amstradcpc][disc][local]") {
  const auto disc = local_disc(local_dir() / "amstradcpc" / "shaker" / "shaker27.dsk");
  if (!disc) {
    SKIP("no Shaker image (local only)");
  }
  auto s = booted_with(*disc, "shaker27.dsk");
  type(*s, "cat");
  for (int i = 0; i < 400 && !screen_has(*s, "free"); ++i) {
    run(*s, 1);
  }
  INFO(screen_dump(ram_of(*s), read_file(firmware_dir() / "os6128.rom")));
  CHECK(screen_has(*s, "Drive A: user 0"));
  for (const char* f : {"SHAKE27A.BIN", "SHAKE27B.BIN", "SHAKE27C.BIN", "SHAKE27D.BIN", "SHAKE27E.BIN"}) {
    CHECK(screen_has(*s, f));
  }
  CHECK(screen_has(*s, "50K free"));  // 178K DATA format, 128K in five files
}

TEST_CASE("CPC disc: CAT spins the drive and stops it again (local)", "[amstradcpc][disc][local]") {
  const auto disc = local_disc(local_dir() / "amstradcpc" / "shaker" / "shaker27.dsk");
  if (!disc) {
    SKIP("no Shaker image (local only)");
  }
  auto s = booted_with(*disc, "shaker27.dsk");
  auto* activity = s->core().service<emu::DriveActivity>();
  auto* light = s->core().service<emu::DriveLight>();
  REQUIRE(activity != nullptr);
  CHECK_FALSE(activity->drives()[0].motor);
  type(*s, "cat");
  bool motor = false, lit = false;
  for (int i = 0; i < 400 && !screen_has(*s, "free"); ++i) {
    run(*s, 1);
    motor |= activity->drives()[0].motor;
    lit |= light->light_on();
  }
  CHECK(motor);
  CHECK(lit);
  int to_stop = 0;
  while (activity->drives()[0].motor && to_stop < 600) {
    run(*s, 1);
    ++to_stop;
  }
  INFO("stopped after " << to_stop << " frames");
  CHECK(to_stop > 100);  // AMSDOS holds the motor for a few seconds after the last access
  CHECK(to_stop < 400);
}

TEST_CASE("CPC disc: a missing file fails and leaves BASIC usable (local)", "[amstradcpc][disc][local]") {
  const auto disc = local_disc(local_dir() / "amstradcpc" / "shaker" / "shaker27.dsk");
  if (!disc) {
    SKIP("no Shaker image (local only)");
  }
  auto s = booted_with(*disc, "shaker27.dsk");
  type(*s, "load\"nosuch.bin\"");
  bool failed = false;
  for (int i = 0; i < 400 && !failed; ++i) {
    run(*s, 1);
    failed = screen_has(*s, "not found");
  }
  CHECK(failed);
  type(*s, "print 6*7");
  run(*s, 10);
  CHECK(screen_has(*s, "42"));
}

TEST_CASE("CPC disc: an 80-track Pinball Dreams goes in a 3.5\" drive and loads past track 42 (local)",
          "[amstradcpc][disc][local][.slow]") {
  const auto disc = local_disc(local_dir() / "amstradcpc" / "disk" / "PinballDreams35.dsk");
  if (!disc) {
    SKIP("no Pinball Dreams image (local only)");
  }
  auto s = booted_with(*disc, "pd.dsk");
  auto* activity = s->core().service<emu::DriveActivity>();
  CHECK(activity->drives()[0].kind == "3.5inch");
  type(*s, "run\"disc");
  run(*s, 3000);
  press(*s, {"Key SPACE"});
  run(*s, 1000);
  press(*s, {"Key F4"});
  int max_cylinder = 0;
  auto* info = s->core().service<emu::DiskInfo>();
  for (int f = 0; f < 600; ++f) {
    run(*s, 1);
    max_cylinder = std::max(max_cylinder, info->disk_live(0).cylinder);
  }
  CHECK(max_cylinder > 42);
}
