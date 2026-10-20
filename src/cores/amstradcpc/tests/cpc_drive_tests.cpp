// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcSecondDriveTests and CpcDiskWriteTests: the FD-1 as drive B (only with the
// setting, only on models with a drive port), each drive cataloguing its own disc, and a SAVE written to a
// disc being part of the savestate. Vitrine gives drive B its own queue, so its controls cycle that.

#include "cores/amstradcpc/media.h"
#include "cores/amstradcpc/tests/cpc_test_support.h"

using namespace cpc_test;

namespace {

std::vector<std::uint8_t> binary(const std::string& name) {
  const std::vector<std::uint8_t> code = {0x3E, 0x5A, 0x32, 0x00, 0x80, 0x18, 0xFE};
  std::vector<std::uint8_t> h(128, 0);
  std::copy(name.begin(), name.end(), h.begin() + 1);
  h[18] = 2;
  h[22] = 0x40;
  h[24] = static_cast<std::uint8_t>(code.size());
  h[27] = 0x40;
  h[64] = static_cast<std::uint8_t>(code.size());
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += h[static_cast<std::size_t>(i)];
  }
  h[67] = static_cast<std::uint8_t>(sum);
  h[68] = static_cast<std::uint8_t>(sum >> 8);
  h.insert(h.end(), code.begin(), code.end());
  return h;
}

std::vector<std::uint8_t> disc_with(const std::string& name) { return cores::cpc::amsdos_to_disk(binary(name)); }

std::optional<std::size_t> slot_of(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      return i;
    }
  }
  return std::nullopt;
}

bool listed(host::Session& s, const std::string& drive, const std::string& what) {
  if (!drive.empty()) {
    type(s, "|" + drive);
  }
  type(s, "cls:cat");
  run(s, 150);
  const auto os = read_file(firmware_dir() / "os6128.rom");
  const auto ram = ram_of(s);
  UNSCOPED_INFO(screen_dump(ram, os));
  return screen_contains(ram, os, what);
}

} // namespace

TEST_CASE("CPC drive B: only with the setting, only where there is a drive port", "[amstradcpc][drives]") {
  auto off = boot("CPC6128");
  CHECK_FALSE(slot_of(*off, "drive_b").has_value());
  CHECK_FALSE(off->controller().find_button("Drive B: Eject").has_value());
  for (const char* model : {"CPC6128", "CPC664", "CPC6128Plus"}) {
    INFO(model);
    auto on = boot(model, {{"second_drive", "true"}});
    CHECK(slot_of(*on, "drive_b").has_value());
    for (const char* b : {"Drive B: Insert Next Disk", "Drive B: Insert Previous Disk", "Drive B: Eject"}) {
      CHECK(on->controller().find_button(b).has_value());
    }
  }
  for (const char* model : {"CPC464", "CPC464Plus", "GX4000"}) {
    INFO(model);
    auto on = boot(model, {{"second_drive", "true"}});
    CHECK_FALSE(slot_of(*on, "drive_b").has_value());
    CHECK_FALSE(on->controller().find_button("Drive B: Eject").has_value());
  }
}

TEST_CASE("CPC drive B: each drive catalogues its own disc", "[amstradcpc][drives]") {
  for (const char* model : {"CPC6128", "CPC6128Plus"}) {
    INFO(model);
    auto s = boot(model, {{"second_drive", "true"}});
    s->insert_media(*slot_of(*s, "drive_a"), disc_with("DRIVEA  BIN"), "discA.dsk");
    s->insert_media(*slot_of(*s, "drive_b"), disc_with("DRIVEB  BIN"), "discB.dsk");
    run(*s, 250);
    CHECK(listed(*s, "b", "DRIVEB"));
    CHECK(listed(*s, "", "Drive B: user 0"));
    CHECK_FALSE(listed(*s, "", "DRIVEA"));
    CHECK(listed(*s, "a", "DRIVEA"));
    CHECK_FALSE(listed(*s, "", "DRIVEB"));
  }
}

TEST_CASE("CPC drive B: its controls eject and cycle its own queue", "[amstradcpc][drives]") {
  auto s = boot("CPC6128", {{"second_drive", "true"}});
  const auto b = *slot_of(*s, "drive_b");
  s->insert_media(b, disc_with("ONE     BIN"), "one.dsk");
  s->add_media(b, disc_with("TWO     BIN"), "two.dsk");
  auto* bay = s->core().service<emu::MediaBay>();
  CHECK(bay->current(b) == 0u);
  press(*s, {"Drive B: Insert Next Disk"});
  CHECK(bay->current(b) == 1u);
  press(*s, {"Drive B: Eject"});
  CHECK_FALSE(bay->current(b).has_value());
  press(*s, {"Drive B: Insert Previous Disk"});
  CHECK(bay->current(b) == 1u);
}

TEST_CASE("CPC disc writes are part of the savestate, drive B's too", "[amstradcpc][drives]") {
  for (const bool drive_b : {false, true}) {
    INFO("drive B " << drive_b);
    auto s = boot("CPC6128", {{"second_drive", drive_b ? "true" : "false"}});
    s->insert_media(*slot_of(*s, "drive_a"), disc_with("DRIVEA  BIN"), "discA.dsk");
    if (drive_b) {
      s->insert_media(*slot_of(*s, "drive_b"), disc_with("DRIVEB  BIN"), "discB.dsk");
    }
    run(*s, 250);
    if (drive_b) {
      type(*s, "|b");
    }
    const auto before = s->save_state();
    type(*s, "save\"hiscore\"");
    run(*s, 300);
    const auto after = s->save_state();
    s->load_state(before);
    CHECK_FALSE(listed(*s, "", "HISCORE"));
    s->load_state(after);
    CHECK(listed(*s, "", "HISCORE"));
  }
}

namespace {

std::shared_ptr<devices::FluxDisk> blank_disc(int cylinders, int sides) {
  auto disk = std::make_shared<devices::FluxDisk>();
  for (int s = 0; s < sides; ++s) {
    disk->set_track(cylinders - 1, s, std::make_shared<devices::MfmTrack>(std::vector<std::uint8_t>(16, 0), 128));
  }
  return disk;
}

bool three_inch(const cores::cpc::Machine& m, int drive) {
  return m.drive(drive)->profile().sides == 1;
}

} // namespace

TEST_CASE("CPC drives: a 3\" drive takes a 40-track disc; an 80-track disc, or a fitted 3.5\", is a 3.5\"",
          "[amstradcpc][disc]") {
  auto m = make_machine(cores::cpc::Model::Cpc6128);
  CHECK(m->insert_disk(0, blank_disc(40, 1)) == false);
  CHECK(three_inch(*m, 0));
  CHECK(m->insert_disk(0, blank_disc(80, 2)) == true);  // no 3" drive reaches 80 tracks
  CHECK_FALSE(three_inch(*m, 0));
  CHECK(m->insert_disk(0, blank_disc(40, 1)) == false);  // and back
  CHECK(three_inch(*m, 0));

  auto c = config_for(cores::cpc::Model::Cpc6128);
  c.drive_a_35 = true;
  cores::cpc::Machine fitted(std::move(c));
  CHECK(fitted.insert_disk(0, blank_disc(40, 2)) == true);
  CHECK_FALSE(three_inch(fitted, 0));
  CHECK(fitted.drive(0)->profile().sides == 2);  // both heads
}

TEST_CASE("CPC drives: a double-sided disc is two discs for a 3\" drive, one for a fitted 3.5\"", "[amstradcpc][disc]") {
  // an EDSK of 40 tracks, two sides, nothing on them
  std::vector<std::uint8_t> dsk(0x100, 0);
  const char* sig = "EXTENDED CPC DSK File\r\nDisk-Info\r\n";
  std::copy(sig, sig + 34, dsk.begin());
  dsk[0x30] = 40;
  dsk[0x31] = 2;
  for (int t = 0; t < 80; ++t) {
    dsk[0x34 + static_cast<std::size_t>(t)] = 1;  // 256 bytes: a track header, no sectors
    std::vector<std::uint8_t> track(0x100, 0);
    const char* tsig = "Track-Info\r\n";
    std::copy(tsig, tsig + 12, track.begin());
    track[0x10] = static_cast<std::uint8_t>(t / 2);
    track[0x11] = static_cast<std::uint8_t>(t % 2);
    track[0x14] = 2;
    track[0x15] = 0;
    dsk.insert(dsk.end(), track.begin(), track.end());
  }
  const auto queued = [&](const char* drive_a) {
    auto s = boot("CPC6128", {{"drive_a", drive_a}});
    auto* bay = s->core().service<emu::MediaBay>();
    s->insert_media(*slot_of(*s, "drive_a"), dsk, "two.dsk");
    return bay->queue(*slot_of(*s, "drive_a")).size();
  };
  CHECK(queued("Drive3Inch") == 2);   // side A and side B
  CHECK(queued("Drive35Inch") == 1);  // the whole disc
}

TEST_CASE("CPC: a disc SAVEd to comes back as a written Extended DSK that catalogues the file (decision 20)",
          "[amstradcpc][drives]") {
  auto s = boot("CPC6128", {});
  s->insert_media(*slot_of(*s, "drive_a"), disc_with("DRIVEA  BIN"), "discA.dsk", "C:/somewhere/discA.dsk");
  run(*s, 250);
  CHECK(s->written_media().empty());
  type(*s, "save\"hiscore\"");
  run(*s, 300);
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "dsk");
  CHECK(written[0].path == "C:/somewhere/discA.dsk");
  // the written disc, in a machine of its own, has the file
  auto t = boot("CPC6128", {});
  t->insert_media(*slot_of(*t, "drive_a"), written[0].image, "discA.dsk");
  run(*t, 250);
  CHECK(listed(*t, "", "HISCORE"));
}
