// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "host/frame_digest.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Test ROMs of our own (docs/ci.md, "Tests without firmware"): small programs that take the place of a machine's
// firmware, so that a core can be tested where nobody's ROMs are. One folder a core under tests/roms, with the ROMs,
// their source and test.json, which says how to run them and what must come out (tests/roms/README.md).
namespace vitrine::host {

struct TestRomCase {
  struct Press {
    std::uint64_t from = 0; // frames, counted from 0
    std::uint64_t to = 0;   // the first frame they are up again
    std::vector<std::string> controls;
  };
  // Text that must, or must not, stand in a memory domain at the end.
  struct Text {
    std::string domain;
    std::uint8_t mask = 0xFF; // on each byte first (the inverse video bit)
    std::uint8_t add = 0;     // to each byte then (a machine whose space is 0 has 32)
    std::vector<std::string> wanted;
    std::vector<std::string> unwanted;
  };
  // Over every frame, but for the memory: the main memory at the end.
  struct Digests {
    std::string video;
    std::string audio;
    std::string memory;
    std::uint64_t lag_frames = 0;

    friend bool operator==(const Digests&, const Digests&) = default;
  };

  std::string name;
  std::vector<std::pair<std::string, std::string>> sync;
  std::uint64_t frames = 0;
  std::vector<Press> presses;
  std::vector<std::pair<std::string, std::string>> media; // a slot's id and a file in the folder, in from power-on
  std::optional<Text> text;
  std::optional<Digests> digests; // absent until `vitrine-cli test-rom --update` has written them
};

struct TestRom {
  std::filesystem::path folder;
  std::string core;
  emu::FirmwareProvider firmware;
  std::vector<TestRomCase> cases;
};

struct TestRomResult {
  TestRomCase::Digests digests;
  std::vector<std::string> faults; // in words; empty when it passed
};

// Reads a folder's test.json and its ROMs. Throws std::runtime_error on a missing file or a mistake in it.
[[nodiscard]] TestRom load_test_rom(const std::filesystem::path& folder);

// The folders under `root` that hold a test.json, in order.
[[nodiscard]] std::vector<std::filesystem::path> find_test_roms(const std::filesystem::path& root);

// Runs one case from power-on. `picture` gets the last frame.
[[nodiscard]] TestRomResult run_test_rom(const emu::CoreFactory& factory, const TestRom& rom, const TestRomCase& c,
                                         const std::function<void(const emu::VideoView&)>& picture = {});

// Writes the digests into the folder's test.json, one for each case.
void update_test_rom(const std::filesystem::path& folder, const std::vector<TestRomCase::Digests>& digests);

} // namespace vitrine::host
