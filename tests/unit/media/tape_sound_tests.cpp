// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A tape as sound: how long it is, what its pulses say, its wave, and what is played.

#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/tape_edit.h"
#include "media/sound/tape_sound.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace vitrine::media;
using Catch::Approx;

namespace {

TapeEdit tape() {
  TapeEdit edit(open_medium(make_blank(*find_blank("tap"), {}), "tape.tap"));
  (void)edit.add_file(0, {"GAME", std::vector<std::uint8_t>(500, 0x3C), "CODE 32768", {}});
  return edit;
}

} // namespace

TEST_CASE("Tape sound: a Spectrum tape's blocks are found in its own sound", "[media][tape-sound]") {
  const auto edit = tape();
  const TapeSound sound(edit.medium());
  CHECK_FALSE(sound.recorded());
  // the ROM's header tone alone is 8063 pulses of 2168 T-states
  CHECK(sound.seconds() > 8063 * 2168 / 3.5e6);
  REQUIRE(sound.parts().size() == 2);
  CHECK(sound.parts()[0].name == "Header: GAME");
  CHECK(sound.parts()[0].bytes == 19);
  CHECK(sound.parts()[1].bytes == 502);
  CHECK(sound.parts()[1].good);
  CHECK(sound.parts()[0].end <= sound.parts()[1].start);
  const TapeSound block("tap", edit.tape_of(1));
  CHECK(block.parts().size() == 1);
  CHECK(block.seconds() < sound.seconds());
  // a long stretch goes both ways everywhere the tone is; a moment within one pulse only one way
  const auto wide = sound.peaks(0, 4, 40);
  REQUIRE(wide.size() == 40);
  CHECK(std::ranges::all_of(wide, [](const auto& p) { return p.low == -1.0F && p.high == 1.0F; }));
  const double pulse = 2168 / 3.5e6;
  const auto close = sound.peaks(10.2 * pulse, 10.8 * pulse, 4);
  CHECK(std::ranges::all_of(close, [](const auto& p) { return p.low == p.high; }));
  CHECK(sound.peaks(5, 5, 10).size() == 10);
  CHECK(sound.peaks(-3, 1e9, 10).size() == 10);
}

TEST_CASE("Tape sound: what is played is as long as it is shown, and swings at the tone's pitch",
          "[media][tape-sound]") {
  const TapeSound sound(tape().medium());
  const auto samples = sound.samples(0.5, 1.5);
  REQUIRE(samples.size() == static_cast<std::size_t>(sound.rate()));
  int crossings = 0;
  for (std::size_t i = 1; i < samples.size(); ++i) {
    crossings += (samples[i] < 0) != (samples[i - 1] < 0) ? 1 : 0;
  }
  CHECK(crossings == Approx(3.5e6 / 2168).margin(4));
  CHECK(*std::ranges::max_element(samples) < 20'000); // not at full height
  CHECK(sound.samples(1e6, 2e6).empty());
}

TEST_CASE("Tape sound: a recording keeps its own wave", "[media][tape-sound]") {
  const auto edit = tape();
  const auto wav = convert(edit.medium(), *find_target("wav"));
  const TapeSound sound(open_medium(wav.image, "tape.wav"));
  CHECK(sound.recorded());
  CHECK(sound.parts().size() >= 2);
  CHECK(std::ranges::any_of(sound.parts(), [](const auto& p) { return p.name == "Header: GAME"; }));
  const auto quiet = sound.peaks(0, 0.2, 5); // before it begins
  CHECK(std::ranges::all_of(quiet, [](const auto& p) { return std::abs(p.high) < 0.05F; }));
  const auto tone = sound.peaks(1, 3, 20); // through the coarse table
  CHECK(std::ranges::all_of(tone, [](const auto& p) { return p.high > 0.5F && p.low < -0.5F; }));
  // cut anywhere, it is refused or shown as far as it goes
  for (const std::size_t size : {std::size_t{12}, std::size_t{30}, std::size_t{45}, wav.image.size() / 2}) {
    try {
      const TapeSound part("wav", std::span(wav.image).first(size));
      CHECK(part.seconds() <= sound.seconds());
    } catch (const std::runtime_error&) {
      SUCCEED();
    }
  }
}
