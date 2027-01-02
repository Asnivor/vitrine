// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/last_played.h"

#include "cores/registry.h"
#include "host/config.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace vitrine;

TEST_CASE("What was played last is kept, for as long as its files are there", "[host][last-played]") {
  const auto folder =
      std::filesystem::temp_directory_path() / ("vitrine-last-played-" + std::to_string(std::random_device{}()));
  std::filesystem::create_directories(folder);
  const auto first = folder / "Game (Disk 1).dsk", second = folder / "Game (Disk 2).dsk";
  for (const auto& file : {first, second}) {
    std::ofstream(file) << "x";
  }
  host::Config config;
  CHECK_FALSE(host::last_played(config, cores::find_core).has_value());

  const auto* factory = cores::find_core("zxspectrum");
  REQUIRE(factory != nullptr);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", "ZXSpectrum128");
  host::LastPlayed last{.core = "zxspectrum", .title = "Game", .sync_settings = sync.to_json(), .game = true};
  last.media = {{"disk", {first, second}}};
  host::keep_last_played(config, last);

  const auto back = host::last_played(config, cores::find_core);
  REQUIRE(back.has_value());
  CHECK(back->core == "zxspectrum");
  CHECK(back->title == "Game");
  CHECK(back->game);
  CHECK(back->media == last.media);
  const auto settings = host::settings_of(*back, *factory);
  CHECK(settings.get_string("machine") == "ZXSpectrum128");
  CHECK(host::machine_label(*factory, settings) == "ZX Spectrum 128");

  // settings that can't be read are the machine's own
  last.sync_settings = "{";
  CHECK(host::settings_of(last, *factory) == emu::SettingsValues(factory->sync_schema()));

  std::filesystem::remove(second);
  CHECK_FALSE(host::last_played(config, cores::find_core).has_value());
  last.media.clear(); // a machine with nothing in it is no game to go back to
  host::keep_last_played(config, last);
  CHECK_FALSE(host::last_played(config, cores::find_core).has_value());
  last.core = "nosuchmachine";
  last.media = {{"disk", {first}}};
  host::keep_last_played(config, last);
  CHECK_FALSE(host::last_played(config, cores::find_core).has_value());
  std::filesystem::remove_all(folder);
}
