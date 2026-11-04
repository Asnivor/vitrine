// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/media/media_set.h"
#include "host/session.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using namespace vitrine;

namespace {

host::Session make_session() {
  const auto* f = cores::find_core("testcore");
  REQUIRE(f != nullptr);
  return host::Session(*f, emu::SettingsValues(f->sync_schema()), emu::SettingsValues(f->settings_schema()));
}

// Three "disks" of a game, as files with distinct contents.
std::vector<std::filesystem::path> make_set() {
  const auto dir = vitrine::test::temp_path("vitrine_media_set_tests");
  std::filesystem::create_directories(dir);
  std::vector<std::filesystem::path> out;
  int n = 0;
  for (const char* name : {"Game (Disk 10).tap", "Game (Disk 2).tap", "Game (Disk 1).tap"}) {
    const auto p = dir / name;
    std::ofstream f(p, std::ios::binary);
    const char data[] = {static_cast<char>(++n), 7, 7};
    f.write(data, sizeof data);
    out.push_back(p);
  }
  return out;
}

std::vector<std::string> names(host::Session& s) {
  return s.core().service<emu::MediaBay>()->queue(0);
}

} // namespace

TEST_CASE("Natural order reads numbers as numbers and ignores case", "[host][media-set]") {
  CHECK(host::natural_less("Disk 2", "Disk 10"));
  CHECK_FALSE(host::natural_less("Disk 10", "Disk 2"));
  CHECK(host::natural_less("Game (Disk 1 of 4 Side A).dsk", "Game (Disk 1 of 4 Side B).dsk"));
  CHECK(host::natural_less("Game (Disk 1 of 4 Side B).dsk", "Game (Disk 2 of 4 Side A).dsk"));
  CHECK(host::natural_less("robocop - side a.tzx", "Robocop - Side B.tzx"));
  CHECK(host::natural_less("Part 007", "Part 8"));
  CHECK_FALSE(host::natural_less("same", "same"));
}

TEST_CASE("A media set goes in in the media's own order, whatever order it was chosen in", "[host][media-set]") {
  const auto set = make_set();
  auto a = make_session();
  const auto r = host::load_media_set(a, 0, set, false);
  CHECK(r.added == 3u);
  CHECK(r.first == "Game (Disk 1).tap");
  CHECK(names(a) == std::vector<std::string>{"Game (Disk 1).tap", "Game (Disk 2).tap", "Game (Disk 10).tap"});
  CHECK(a.core().service<emu::MediaBay>()->current(0) == 0u);

  // chosen the other way round: the same queue, and the same events for a movie to log
  auto b = make_session();
  const std::vector<std::filesystem::path> reversed(set.rbegin(), set.rend());
  host::load_media_set(b, 0, reversed, false);
  CHECK(names(b) == names(a));
  REQUIRE(b.media_history().size() == a.media_history().size());
  for (std::size_t i = 0; i < a.media_history().size(); ++i) {
    CHECK(b.media_history()[i].action == a.media_history()[i].action);
    CHECK(b.media_history()[i].sha1 == a.media_history()[i].sha1);
    CHECK(b.media_history()[i].index == a.media_history()[i].index);
  }
  CHECK(b.dump_state_text() == a.dump_state_text());
}

TEST_CASE("A media set already queued is not added again; its first goes back in", "[host][media-set]") {
  const auto set = make_set();
  auto s = make_session();
  host::load_media_set(s, 0, set, false);
  s.select_media(0, 2);  // the machine moved on to disk 10
  const auto again = host::load_media_set(s, 0, set, false);
  CHECK(again.added == 0u);
  CHECK(again.already == 3u);
  CHECK(names(s).size() == 3u);
  CHECK(s.core().service<emu::MediaBay>()->current(0) == 0u);  // disk 1 again

  // one new, two known: only the new one is added, after the others
  auto t = make_session();
  host::load_media_set(t, 0, std::span(set).subspan(1), false);  // disks 2 and 1
  const auto more = host::load_media_set(t, 0, set, true);       // all three, only adding
  CHECK(more.added == 1u);
  CHECK(more.already == 2u);
  CHECK(names(t) == std::vector<std::string>{"Game (Disk 1).tap", "Game (Disk 2).tap", "Game (Disk 10).tap"});
  CHECK(t.core().service<emu::MediaBay>()->current(0) == 0u);  // adding leaves what is in
}

TEST_CASE("A media set with nothing readable says why", "[host][media-set]") {
  auto s = make_session();
  const std::vector<std::filesystem::path> missing{"no such file.tap"};
  CHECK_THROWS(host::load_media_set(s, 0, missing, false));
}
