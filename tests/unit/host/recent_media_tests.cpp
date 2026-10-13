// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/recent_media.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace vitrine::host;
using Entry = RecentMedia::Entry;

TEST_CASE("Recent media: newest first, once each, at most a dozen", "[host][recent]") {
  std::vector<std::string> list;
  list = add_recent(list, "a.tzx");
  list = add_recent(list, "b.tzx");
  CHECK(list == std::vector<std::string>{"b.tzx", "a.tzx"});
  list = add_recent(list, "a.tzx");  // opened again: back to the top, not twice
  CHECK(list == std::vector<std::string>{"a.tzx", "b.tzx"});
  for (int i = 0; i < 20; ++i) {
    list = add_recent(list, std::to_string(i) + ".dsk");
  }
  CHECK(list.size() == RecentMedia::kMax);
  CHECK(list.front() == "19.dsk");
}

TEST_CASE("Recent media are kept per core and slot in the config", "[host][recent]") {
  Config config;
  RecentMedia recent(config);
  recent.add("zxspectrum", "tape", {"games/Starbike.tzx"});
  recent.add("zxspectrum", "disk", {"games/Robocop.dsk"});
  recent.add("zxspectrum", "tape", {"games/Robocop.tzx"});
  CHECK(recent.list("zxspectrum", "tape") ==
        std::vector<Entry>{{"games/Robocop.tzx"}, {"games/Starbike.tzx"}});
  CHECK(recent.list("zxspectrum", "disk") == std::vector<Entry>{{"games/Robocop.dsk"}});
  CHECK(recent.list("testcore", "tape").empty());
  const auto stored = std::filesystem::path("games/Robocop.dsk").lexically_normal().string();  // native slashes
  CHECK(config.get_string_list("cores/zxspectrum/recent/disk") == std::vector<std::string>{stored});

  recent.remove("zxspectrum", "tape", {"games/Starbike.tzx"});
  CHECK(recent.list("zxspectrum", "tape") == std::vector<Entry>{{"games/Robocop.tzx"}});
}

TEST_CASE("A set chosen together is one recent entry, the same whatever order it was chosen in", "[host][recent]") {
  Config config;
  RecentMedia recent(config);
  recent.add("zxspectrum", "disk", {"g/Hits (Disk 2).dsk", "g/Hits (Disk 10).dsk", "g/Hits (Disk 1).dsk"});
  const std::vector<Entry> one{{"g/Hits (Disk 1).dsk", "g/Hits (Disk 2).dsk", "g/Hits (Disk 10).dsk"}};
  CHECK(recent.list("zxspectrum", "disk") == one);
  recent.add("zxspectrum", "disk", {"g/Hits (Disk 10).dsk", "g/Hits (Disk 1).dsk", "g/Hits (Disk 2).dsk"});
  CHECK(recent.list("zxspectrum", "disk") == one);  // the same set: still one entry
  recent.add("zxspectrum", "disk", {"g/Hits (Disk 1).dsk"});  // one of them alone is another entry
  CHECK(recent.list("zxspectrum", "disk").size() == 2u);
  recent.remove("zxspectrum", "disk", one.front());
  CHECK(recent.list("zxspectrum", "disk") == std::vector<Entry>{{"g/Hits (Disk 1).dsk"}});
}

#ifdef _WIN32
TEST_CASE("Recent media ignore letter case and slash direction on Windows", "[host][recent]") {
  const auto list = add_recent({"C:/Games/Robocop.dsk"}, "c:\\games\\ROBOCOP.DSK");
  CHECK(list == std::vector<std::string>{"c:\\games\\ROBOCOP.DSK"});
}
#endif
