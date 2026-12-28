// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/midi/roland_module.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace vitrine::host {
namespace {

using Bytes = std::vector<emu::MidiOut::Byte>;

constexpr std::size_t kFrames = 960; // 20 ms
constexpr std::uint64_t kFrameUs = 20'000;

std::vector<std::uint8_t> rom(const std::string& name) {
  std::ifstream in(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/midi" / name, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::unique_ptr<RolandModule> module(const std::string& model) {
  return RolandModule::open(rom(model + "_CONTROL.ROM"), rom(model + "_PCM.ROM"));
}

int loudest(emu::AudioView view) {
  int most = 0;
  for (const int sample : view.samples) {
    most = std::max(most, std::abs(sample));
  }
  return most;
}

// A note on the first part's channel (2), as a machine sends it.
Bytes note(std::uint64_t at) { return {{at, 0x91}, {at + 320, 60}, {at + 640, 100}}; }

} // namespace

TEST_CASE("MIDI module: no module without its ROMs", "[midi_module]") {
  CHECK(RolandModule::open({}, {}) == nullptr);
  CHECK(RolandModule::open(std::vector<std::uint8_t>(0x10000), std::vector<std::uint8_t>(0x80000)) == nullptr);
}

TEST_CASE("MIDI module: a note plays over the machine's sound until it is silenced", "[midi_module]") {
  for (const auto* model : {"MT32", "CM32L"}) {
    if (rom(std::string(model) + "_PCM.ROM").empty()) {
      SKIP("needs the modules' ROMs");
    }
    DYNAMIC_SECTION(model) {
      const auto roland = module(model);
      REQUIRE(roland);
      roland->set_volume(100);
      const std::vector<std::int16_t> tone(kFrames * emu::kAudioChannels, 100);
      const emu::AudioView machine{tone};

      // nothing sent: the machine's own sound, untouched
      CHECK(roland->play({}, machine, 0).samples.data() == tone.data());

      std::uint64_t at = 5'000'000;
      int most = 0;
      for (int frame = 0; frame < 25; ++frame, at += kFrameUs) {
        const auto heard = roland->play(frame == 0 ? note(at + 19'000) : Bytes{}, machine, 0);
        REQUIRE(heard.frames() == kFrames);
        if (frame == 0) {
          CHECK(loudest(heard) < 120); // a frame late
        }
        most = std::max(most, loudest(heard));
      }
      CHECK(most > 1000);

      roland->silence();
      for (int frame = 0; frame < 250; ++frame) {
        (void)roland->play({}, machine, 0);
      }
      CHECK(loudest(roland->play({}, machine, 0)) < 120);
    }
  }
}

TEST_CASE("MIDI module: what a program writes on its display is passed on", "[midi_module]") {
  const auto control = rom("MT32_CONTROL.ROM"), pcm = rom("MT32_PCM.ROM");
  if (control.empty() || pcm.empty()) {
    SKIP("needs the modules' ROMs");
  }
  std::string shown;
  const auto roland = RolandModule::open(control, pcm, [&](std::string_view text) { shown = text; });
  REQUIRE(roland);
  // Roland's "data set" to address 20 00 00: the text and the checksum
  std::vector<std::uint8_t> message{0xF0, 0x41, 0x10, 0x16, 0x12, 0x20, 0x00, 0x00};
  const std::string text = "  Good evening      ";
  message.insert(message.end(), text.begin(), text.end());
  int sum = 0x20;
  for (const char c : text) {
    sum += c;
  }
  message.push_back(static_cast<std::uint8_t>(-sum & 0x7F));
  message.push_back(0xF7);
  Bytes sent;
  for (const auto value : message) {
    sent.push_back({sent.size() * 320, value});
  }
  const std::vector<std::int16_t> quiet(kFrames * emu::kAudioChannels);
  (void)roland->play(sent, {quiet}, 0);
  (void)roland->play({}, {quiet}, 0);
  CHECK(shown == "Good evening");
}

TEST_CASE("MIDI module: the same bytes make the same sound", "[midi_module]") {
  if (rom("MT32_PCM.ROM").empty()) {
    SKIP("needs the modules' ROMs");
  }
  const auto run = [] {
    const auto roland = module("MT32");
    roland->set_volume(80);
    const std::vector<std::int16_t> quiet(kFrames * emu::kAudioChannels);
    std::vector<std::int16_t> all;
    for (std::uint64_t frame = 0; frame < 50; ++frame) {
      const auto heard = roland->play(frame % 10 == 0 ? note(frame * kFrameUs + 7'000) : Bytes{}, {quiet}, 0);
      all.insert(all.end(), heard.samples.begin(), heard.samples.end());
    }
    return all;
  };
  const bool same = run() == run();
  CHECK(same);
}

} // namespace vitrine::host
