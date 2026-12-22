// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// vAmigaTS (Dirk W. Hoffmann's vAmiga test suite, GPL-3.0; test data kept locally, never committed) as a regression
// suite: each test is an ADF that boots on Kickstart 1.3 and draws a picture, with vAmiga's own picture of it (the
// .raw files: 716 x 285 RGB, hires pixels from 4 x 0x31 and lines from the end of vertical blanking), which vAmiga's
// author checked against real machines' photographs. Vitrine runs the same disk and compares its picture with the .raw
// pixel for pixel. The colours are compared as a partition (each of the reference's colours is one of Vitrine's and
// the other way round), since vAmiga's regression palette is its adjusted "colour" one and Vitrine's the plain RGB.
// Where the suite is: VITRINE_VAMIGATS, else tests/data/local/amiga/vAmigaTS, else the references beside the work
// trees (docs/amiga.md section 4).

#include "cores/amiga/amiga_core.h"
#include "emu/services.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::optional<std::filesystem::path> suite_folder() {
  if (const char* env = std::getenv("VITRINE_VAMIGATS"); env != nullptr && *env != '\0') {
    return std::filesystem::path(env);
  }
  for (const auto& candidate : {kLocal / "amiga/vAmigaTS",
                                std::filesystem::path(VITRINE_SOURCE_DIR) / "../tools/newcores/ref/amiga/vAmigaTS"}) {
    if (std::filesystem::exists(candidate / "Agnus")) {
      return candidate;
    }
  }
  return std::nullopt;
}

// A test's script, as far as Vitrine can follow it: the machine, how long to run, the part of the picture compared.
struct Script {
  std::string scheme;     // A500_OCS_1MB...
  double seconds = 0;     // "wait N seconds" in all
  int x1 = 196, y1 = 26;  // the cutout, in vAmiga's hires columns and lines
  int x2 = 912, y2 = 311; //
  bool supported = true;  // false: it asks for something Vitrine has no setting for (a 68010, NTSC, collisions...)
};

Script read_script(const std::filesystem::path& path) {
  Script script;
  std::ifstream file(path);
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    std::istringstream words(line);
    std::string first;
    words >> first;
    if (first.empty() || first[0] == '#') {
      continue;
    }
    std::string second;
    words >> second;
    if (first == "regression" && second == "setup") {
      words >> script.scheme;
    } else if (first == "regression" && second == "run") {
      // the disk is the .adf beside the script
    } else if (first == "wait") {
      double amount = 0;
      std::istringstream(second) >> amount;
      std::string unit;
      words >> unit;
      script.seconds += unit.starts_with("second") ? amount : amount / 50.0;
    } else if (first == "screenshot" && second == "save") {
      // the end
    } else if (first == "screenshot" && second == "set") {
      std::string what;
      words >> what;
      std::string field;
      while (words >> field) {
        const auto equals = field.find('=');
        if (equals == std::string::npos) {
          continue;
        }
        const int value = std::stoi(field.substr(equals + 1));
        const std::string key = field.substr(0, equals);
        (key == "x1" ? script.x1 : key == "y1" ? script.y1 : key == "x2" ? script.x2 : script.y2) = value;
      }
    } else {
      script.supported = false;
    }
  }
  return script;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The Vitrine machine for one of the suite's schemes (nothing for those it has no machine for).
std::optional<std::map<std::string, std::string>> machine_for(const std::string& scheme) {
  if (scheme == "A500_OCS_1MB") {
    return std::map<std::string, std::string>{{"model", "a500"}, {"kickstart", "1.3"}, {"slow_ram", "512"}};
  }
  if (scheme == "A500_ECS_1MB") {
    // vAmiga's A500 with the 1 MB ECS Agnus: Vitrine's nearest is the A2000 (the same Agnus and Denise, the A2000's
    // board and clock besides)
    return std::map<std::string, std::string>{{"model", "a2000"}, {"kickstart", "1.3"}, {"slow_ram", "512"}};
  }
  return std::nullopt;
}

enum class Outcome { Same, Different, Skipped };

// Runs one test and compares its picture with the reference; `detail` says why it differs or was skipped.
Outcome run_test(const std::filesystem::path& script_path, std::string& detail) {
  const Script script = read_script(script_path);
  // the disk: the script's own name, else the folder's one ADF (bbusy0_ocs and bbusy0_ecs share bbusy0.adf)
  auto adf = std::filesystem::path(script_path).replace_extension(".adf");
  if (!std::filesystem::exists(adf)) {
    int found = 0;
    for (const auto& entry : std::filesystem::directory_iterator(script_path.parent_path())) {
      if (entry.path().extension() == ".adf") {
        adf = entry.path();
        ++found;
      }
    }
    if (found != 1) {
      adf.clear();
    }
  }
  const auto raw_path = std::filesystem::path(script_path).replace_extension(".raw");
  const auto machine = machine_for(script.scheme);
  if (!script.supported || !machine || adf.empty() || !std::filesystem::exists(raw_path)) {
    detail = "unsupported";
    return Outcome::Skipped;
  }
  const auto reference = read_file(raw_path);
  constexpr int kWidth = 716;
  constexpr int kHeight = 285;
  if (reference.size() != static_cast<std::size_t>(kWidth) * kHeight * 3) {
    detail = "the reference is not 716 x 285";
    return Outcome::Skipped;
  }

  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  std::vector<std::string> given;
  for (const auto& [key, value] : *machine) {
    sync.set_from_string(key, value);
    given.push_back(key);
  }
  host::apply_model_defaults(factory, sync, given);
  sync.set_from_string("drives", "1"); // the suite's machines have DF0 alone
  host::fit_to_model(factory, sync);
  std::unique_ptr<host::Session> session;
  try {
    session = std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& error) {
    detail = error.what();
    return Outcome::Skipped;
  }
  session->core().service<emu::MediaBay>()->add(0, read_file(adf), adf.filename().string());
  const int frames = static_cast<int>(script.seconds * 3'546'895.0 / (313.0 * 227.0) + 0.5);
  const auto input = session->make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session->run_frame(input, {frame == frames - 1, true});
  }

  // vAmiga's column x (hires, from 4 x 0x31) is Vitrine's x - 192 (its picture starts 24 hires pixels before the end
  // of horizontal blanking); line y is Vitrine's rows 2y and 2y + 1 from the end of vertical blanking.
  const emu::VideoView view = session->core().video();
  std::map<std::uint32_t, std::uint32_t> ours_of;
  std::map<std::uint32_t, std::uint32_t> theirs_of;
  std::size_t different = 0;
  for (int y = std::max(script.y1, 26); y < std::min(script.y2, 26 + kHeight); ++y) {
    const int row = (y - 26) * 2;
    if (row >= view.height) {
      break;
    }
    const auto pixels = view.row(row);
    for (int x = std::max(script.x1, 196); x < std::min(script.x2, 196 + kWidth); ++x) {
      const int column = x - 192;
      if (column < 0 || column >= view.width) {
        continue;
      }
      const std::size_t at = (static_cast<std::size_t>(y - 26) * kWidth + (x - 196)) * 3;
      const std::uint32_t theirs =
          static_cast<std::uint32_t>(reference[at]) << 16 | reference[at + 1] << 8 | reference[at + 2];
      const std::uint32_t ours = pixels[static_cast<std::size_t>(column)] & 0xFFFFFFu;
      const auto [mine, new_mine] = ours_of.try_emplace(theirs, ours);
      const auto [their, new_their] = theirs_of.try_emplace(ours, theirs);
      if (mine->second != ours || their->second != theirs) {
        ++different;
      }
    }
  }
  if (different == 0) {
    return Outcome::Same;
  }
  detail = std::to_string(different) + " pixels differ";
  return Outcome::Different;
}

std::vector<std::filesystem::path> scripts_in(const std::filesystem::path& folder) {
  std::vector<std::filesystem::path> scripts;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
    if (entry.path().extension() == ".retrosh") {
      scripts.push_back(entry.path());
    }
  }
  std::ranges::sort(scripts);
  return scripts;
}

} // namespace

// A handful of the suite's tests that Vitrine's picture matches, from different chips: run with the [amiga] tests.
TEST_CASE("Amiga: vAmigaTS, a sample of the suite matches vAmiga's reference pictures (local)", "[amiga][amigats]") {
  const auto suite = suite_folder();
  if (!suite) {
    SKIP("Missing the local vAmigaTS (VITRINE_VAMIGATS)");
  }
  for (const char* test :
       {"Agnus/Blitter/bbusy/bbusy0/bbusy0.retrosh", "Agnus/Copper/copbpl/copbpl1/copbpl1.retrosh",
        "Denise/Registers/BPL0DAT/bpl0dat1/bpl0dat1.retrosh", "Denise/Sprites/clip/clip1/clip1.retrosh",
        "Paula/Audio/timing/audtim1/audtim1.retrosh", "Paula/Drive/read/read1/read1.retrosh",
        "CPU/CpuCol/cpucol2/cpucol2.retrosh", "Memory/Ram/byteacc/byteacc1/byteacc1.retrosh"}) {
    INFO(test);
    std::string detail;
    const Outcome outcome = run_test(*suite / test, detail);
    INFO(detail);
    if (outcome == Outcome::Skipped && detail.starts_with("Missing")) {
      SKIP(detail);
    }
    CHECK(outcome == Outcome::Same);
  }
}

// The whole suite (thousands of tests, hours in a debug build; not in [amiga]): prints each result and the totals.
// Filter it by a folder with VITRINE_VAMIGATS_ONLY (e.g. "Agnus/Copper").
TEST_CASE("Amiga: vAmigaTS, the whole suite (local)", "[amigatsall][.slow]") {
  const auto suite = suite_folder();
  if (!suite) {
    SKIP("Missing the local vAmigaTS (VITRINE_VAMIGATS)");
  }
  std::filesystem::path folder = *suite;
  if (const char* only = std::getenv("VITRINE_VAMIGATS_ONLY"); only != nullptr && *only != '\0') {
    folder /= only;
  }
  int same = 0;
  int different = 0;
  int skipped = 0;
  for (const auto& script : scripts_in(folder)) {
    std::string detail;
    const Outcome outcome = run_test(script, detail);
    const auto name = std::filesystem::relative(script, *suite).generic_string();
    switch (outcome) {
    case Outcome::Same:
      ++same;
      break;
    case Outcome::Different:
      ++different;
      WARN("different: " << name << ": " << detail);
      break;
    case Outcome::Skipped:
      ++skipped;
      break;
    }
  }
  WARN(same << " the same, " << different << " different, " << skipped << " skipped");
  CHECK(different == 0);
}
