// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Amstrad NC100, NC150 and NC200: the tone channels, the memory cards, the computer that sends a file by XMODEM,
// the disk station with one drive, and the machines themselves starting each version of their ROM.

#include "cores/nc100/memory_card.h"
#include "cores/nc100/tones.h"
#include "cores/nc100/xmodem_sender.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::nc100::MemoryCard;
using cores::nc100::Tones;
using cores::nc100::XmodemSender;
using cores::testing::TestMachine;

std::vector<std::uint8_t> everything_from(XmodemSender& sender) {
  std::vector<std::uint8_t> out;
  while (const auto byte = sender.next()) {
    out.push_back(*byte);
  }
  return out;
}

struct Version {
  const char* model;
  const char* rom;
};
constexpr Version kVersions[] = {{"NC100", "1.06"}, {"NC100", "1.00"}, {"NC100", "de"},
                                 {"NC100", "dk"},   {"NC100", "sv"},   {"NC150", "fr"},
                                 {"NC150", "it"},   {"NC200", "2.02"}, {"NC200", "2.01"}};

} // namespace

TEST_CASE("NC100: a tone's period counts 1/614400 s to each half of its wave", "[nc100]") {
  constexpr int kClockHz = 4'608'000;
  constexpr int kFrame = kClockHz / 50;
  constexpr int kSampleRate = 48'000;
  devices::StereoSynth synth;
  synth.set_rates(kClockHz, kSampleRate);
  Tones tones(kClockHz);
  tones.set_volume(50);
  // 698 is 440 Hz: 44 whole waves in a tenth of a second, so 88 edges
  tones.write(0, 698 & 0xFF, 0);
  tones.write(1, 698 >> 8, 0);
  int changes = 0;
  bool high = false;
  int extreme = 0; // the furthest the wave went on this side
  constexpr int kFrames = 5;
  for (int frame = 0; frame < kFrames; ++frame) {
    const std::int64_t start = static_cast<std::int64_t>(frame) * kFrame;
    tones.run_to(synth, start + kFrame, start);
    const auto samples = synth.end_frame(kFrame);
    for (std::size_t at = 0; at < samples.size(); at += 2) {
      constexpr int kEdge = 1000; // more than the ripple beside an edge
      const int sample = samples[at];
      if (high ? sample < extreme - kEdge : sample > extreme + kEdge) {
        high = !high;
        ++changes;
        extreme = sample;
      }
      extreme = high ? std::max(extreme, sample) : std::min(extreme, sample);
    }
  }
  CHECK(changes >= 84);
  CHECK(changes <= 92);

  // bit 15 of the period silences it
  tones.write(1, 0x82, static_cast<std::int64_t>(kFrames) * kFrame);
  tones.run_to(synth, static_cast<std::int64_t>(kFrames + 1) * kFrame, static_cast<std::int64_t>(kFrames) * kFrame);
  synth.end_frame(kFrame);
}

TEST_CASE("NC100: a memory card takes an image on the smallest card that holds it", "[nc100]") {
  const std::vector<std::uint8_t> program(20 * 1024, 0x5A);
  const MemoryCard card(program, "a.rom");
  CHECK(card.size() == 32 * 1024);
  CHECK(card.bytes()[20 * 1024 - 1] == 0x5A);
  CHECK(card.bytes()[20 * 1024] == 0);
  CHECK_FALSE(card.changed);
  CHECK_THROWS_AS(MemoryCard(std::span<const std::uint8_t>{}, "empty.rom"), std::runtime_error);
  const std::vector<std::uint8_t> big(MemoryCard::kLargest + 1, 0);
  CHECK_THROWS_AS(MemoryCard(big, "big.rom"), std::runtime_error);
}

TEST_CASE("NC100: XMODEM sends blocks with a sum or a CRC, repeats a bad one and ends", "[nc100]") {
  constexpr std::uint8_t kAcknowledge = 0x06;
  constexpr std::uint8_t kAgain = 0x15;
  std::vector<std::uint8_t> file(130, 1);
  XmodemSender sender;
  sender.insert(file);
  CHECK_FALSE(sender.next().has_value()); // it waits to be asked

  sender.heard(kAgain);
  const auto first = everything_from(sender);
  REQUIRE(first.size() == 3 + 128 + 1);
  CHECK(first[0] == 0x01);
  CHECK(first[1] == 1);
  CHECK(first[2] == 0xFE);
  CHECK(first.back() == 128); // the sum of 128 ones
  sender.heard(kAgain);
  CHECK(everything_from(sender) == first);

  sender.heard(kAcknowledge);
  const auto second = everything_from(sender);
  REQUIRE(second.size() == 3 + 128 + 1);
  CHECK(second[1] == 2);
  CHECK(second[3 + 1] == 1);
  CHECK(second[3 + 2] == 0x1A); // padding
  sender.heard(kAcknowledge);
  CHECK(everything_from(sender) == std::vector<std::uint8_t>{0x04});
  sender.heard(kAcknowledge);
  CHECK(everything_from(sender).empty());

  // it can be taken again, now with a CRC
  sender.heard('C');
  CHECK(everything_from(sender).size() == 3 + 128 + 2);
}

TEST_CASE("Shared: a disk station can have one drive", "[nc100][disk_station]") {
  const devices::DiskGeometry geometry{80, 2, 9, 512, 1, 80};
  const cores::DiskMechanism one{devices::FloppyDriveProfile::kFloppy35, "3.5inch", false, 0, 1};
  cores::Upd765Station single(geometry, {"img"}, 4'000'000, one);
  CHECK(single.disk_drives() == 1);
  CHECK(single.drives().size() == 1);
  CHECK(single.controller().drives[0] != nullptr);
  CHECK(single.controller().drives[1] == nullptr);
  cores::Upd765Station pair(geometry, {"img"}, 4'000'000);
  CHECK(pair.disk_drives() == 2);
  CHECK(pair.drives().size() == 2);
  CHECK(pair.controller().drives[1] != nullptr);
}

TEST_CASE("NC100: every ROM starts, draws its display and reads the keyboard", "[nc100][local]") {
  for (const Version& version : kVersions) {
    DYNAMIC_SECTION(version.model << " " << version.rom) {
      TestMachine machine("nc100", version.model, {{"rom", std::string(version.rom)}});
      machine.run(300);
      CHECK(machine.lit_pixels() > 500);
      CHECK_FALSE(machine.session().core().counters().is_lag);
    }
  }
}

TEST_CASE("NC100: with low batteries the Notepad says so", "[nc100][local]") {
  for (const char* model : {"NC100", "NC200"}) {
    DYNAMIC_SECTION(model) {
      TestMachine full("nc100", model);
      TestMachine low("nc100", model, {{"battery", std::string("low")}});
      full.run(300);
      low.run(300);
      CHECK(low.rows_changed(full.picture()) > 4);
    }
  }
}

TEST_CASE("NC100: the On/Off button turns it off and on", "[nc100][local]") {
  for (const char* model : {"NC100", "NC200"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("nc100", model);
      machine.run(300);
      REQUIRE(machine.lit_pixels() > 500);
      machine.press({"On/Off"}, 6, 100);
      CHECK(machine.lit_pixels() == 0);
      machine.press({"On/Off"}, 6, 200);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("NC100: a run repeats from a saved state", "[nc100][local]") {
  for (const char* model : {"NC100", "NC150", "NC200"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("nc100", model);
      cores::testing::check_controls(machine);
      cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
        if (frame % 40 < 5) {
          return {"Key Function", "Key Left"};
        }
        return frame % 10 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
      });
    }
  }
}
