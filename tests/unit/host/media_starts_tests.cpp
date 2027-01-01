// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "host/state/codec.h"
#include "host/typing/loading.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kSource(VITRINE_SOURCE_DIR);

// "core slot" to the extensions that a line of tests/media/starts.txt speaks for ("*": all).
std::map<std::string, std::set<std::string>> listed() {
  std::map<std::string, std::set<std::string>> out;
  std::ifstream list(kSource / "tests/media/starts.txt");
  for (std::string line; std::getline(list, line);) {
    if (line.empty() || line.front() == '#') {
      continue;
    }
    const auto colon = line.find(" : ");
    INFO(line);
    REQUIRE(colon != std::string::npos);
    const auto how = line.substr(colon + 3);
    CHECK((how.starts_with("itself") || how.starts_with("never, ") || how.starts_with("open") || how.starts_with("by its contents")));
    std::istringstream words(line.substr(0, colon));
    std::string core, slot;
    words >> core >> slot;
    for (std::string ext; words >> ext;) {
      out[core + " " + slot].insert(ext);
    }
  }
  return out;
}

} // namespace

// Of every medium that a core takes, in each of its presets, it is known how it starts (docs/game-shelf.md).
TEST_CASE("Every core's media have a way to start, or a line that says why not", "[typing][starts]") {
  static host::FirmwareManager fw(kSource / "tests/data/local/firmware", kSource / "firmware");
  const auto lines = listed();
  for (const auto* f : cores::all_cores()) {
    DYNAMIC_SECTION(f->info().id) {
      std::vector<emu::SettingsValues> machines{emu::SettingsValues(f->sync_schema())};
      for (const auto& preset : f->presets()) {
        emu::SettingsValues sync(f->sync_schema());
        if (host::apply_preset(*f, sync, preset.id)) {
          machines.push_back(std::move(sync));
        }
      }
      host::SessionOptions options;
      options.firmware = fw.provider(f->firmware());
      std::map<std::string, std::set<std::string>> without; // slot to extensions
      for (const auto& sync : machines) {
        std::unique_ptr<host::Session> session;
        try {
          session = std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), options);
        } catch (const std::exception&) {
          continue; // its firmware isn't here
        }
        const auto* bay = session->core().service<emu::MediaBay>();
        if (bay == nullptr) {
          continue;
        }
        std::set<std::vector<std::string>> seen; // a second drive takes what the first one does
        for (const auto& slot : bay->slots()) {
          if (!seen.insert(slot.extensions).second) {
            continue;
          }
          const auto line = lines.find(f->info().id + " " + slot.id);
          // a dump of a disk's tracks starts as the slot's other images do
          const std::set<std::string> dumps{"hfe", "scp", "mfi", "raw", "ctr", "hxcstream", "mfm", "ipf"};
          const auto spoken_for = [&](const std::string& ext) {
            return line->second.contains(ext) || line->second.contains("*") ||
                   (dumps.contains(ext) && std::ranges::any_of(line->second, [&](const auto& other) {
                      return !dumps.contains(other) &&
                             std::ranges::find(slot.extensions, other) != slot.extensions.end();
                    }));
          };
          for (const auto& ext : slot.extensions) {
            const bool known = line != lines.end() && spoken_for(ext);
            if (!known && host::loading_script(*f, sync, "a." + ext, {}).empty()) {
              without[slot.id].insert(ext);
            }
          }
        }
      }
      for (const auto& [slot, extensions] : without) {
        std::string line = f->info().id + " " + slot;
        for (const auto& ext : extensions) {
          line += " " + ext;
        }
        FAIL_CHECK("No way to start: " << line);
      }
    }
  }
}

// Whatever a slot takes as a file, it takes from a zip too, and finds again for a movie.
TEST_CASE("Every core's media come out of a zip as they are", "[media][archives]") {
  static host::FirmwareManager fw(kSource / "tests/data/local/firmware", kSource / "firmware");
  const auto folder = test::temp_path("vitrine_zipped_media");
  std::filesystem::create_directories(folder);
  std::vector<std::uint8_t> image(6000);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at * 13 + 1);
  }
  std::map<std::string, std::filesystem::path> zips; // by extension
  const auto zip_of = [&](const std::string& ext) {
    auto& path = zips[ext];
    if (path.empty()) {
      host::ZipWriter zip;
      if (ext != "txt") { // (where a program may be a .txt, this one still isn't)
        zip.add("Game/readme.txt", std::as_bytes(std::span(image).first(100)), true);
      }
      zip.add("Game/the game." + ext, std::as_bytes(std::span(image)), true);
      const auto data = zip.finish();
      path = folder / (ext + ".zip");
      std::ofstream(path, std::ios::binary)
          .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    return path;
  };
  for (const auto* f : cores::all_cores()) {
    DYNAMIC_SECTION(f->info().id) {
      std::set<std::vector<std::string>> seen;
      std::vector<emu::SettingsValues> machines{emu::SettingsValues(f->sync_schema())};
      for (const auto& preset : f->presets()) {
        emu::SettingsValues sync(f->sync_schema());
        if (host::apply_preset(*f, sync, preset.id)) {
          machines.push_back(std::move(sync));
        }
      }
      host::SessionOptions options;
      options.firmware = fw.provider(f->firmware());
      for (const auto& sync : machines) {
        std::unique_ptr<host::Session> session;
        try {
          session = std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), options);
        } catch (const std::exception&) {
          continue; // its firmware isn't here
        }
        const auto* bay = session->core().service<emu::MediaBay>();
        for (std::size_t slot = 0; bay != nullptr && slot < bay->slots().size(); ++slot) {
          if (!seen.insert(bay->slots()[slot].extensions).second) {
            continue;
          }
          for (const auto& ext : bay->slots()[slot].extensions) {
            CAPTURE(bay->slots()[slot].id, ext);
            if (ext == "vmi") {
              continue; // it only names the .vms beside it
            }
            const auto path = zip_of(ext);
            CHECK(host::media_slot_for(path, *bay).has_value());
            const auto files = host::read_media_files(path, *bay, slot);
            REQUIRE(files.size() == 1);
            if (!files.front().path.ends_with("|*")) { // (else the core made a medium of the files)
              CHECK(files.front().data == image);
              CHECK(host::read_media_path(files.front().path) == image);
            }
          }
        }
      }
    }
  }
}
