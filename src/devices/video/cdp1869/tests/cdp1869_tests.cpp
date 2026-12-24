// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CDP1869 and CDP1870: where the display is in the frame, the characters' sizes and colours, the way through to
// the two memories, and the sound.

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/cdp1869/cdp1869.h"
#include "devices/video/cdp1869/cdp1869_sound.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <vector>

namespace {

using vitrine::devices::Cdp1869Sound;
using vitrine::devices::Cdp1869Timing;
using vitrine::devices::kCdp1869Ntsc;
using vitrine::devices::kCdp1869Pal;
using vitrine::devices::StereoSynth;

// A machine whose character 1 is solid and 0 empty, all in one colour.
struct Memory {
  std::array<std::uint8_t, 2048> codes{};
  std::uint8_t colour_bits = 0; // CCB0 and CCB1
  bool pcb = false;
  std::uint8_t dots = 0x3F;

  std::uint8_t page(std::uint16_t address) { return codes[address % codes.size()]; }
  std::uint8_t character(std::uint16_t /*address*/, int /*line*/, std::uint8_t code) const {
    return static_cast<std::uint8_t>(colour_bits | (code != 0 ? dots : 0));
  }
  bool page_colour(std::uint16_t /*address*/, int /*line*/, std::uint8_t /*code*/) const { return pcb; }
};
using Chip = vitrine::devices::Cdp1869<Memory>;

constexpr std::uint8_t kFortyColumns = 0x80;
constexpr std::uint16_t kSingleLines = 0x80;
constexpr std::uint16_t kEightLines = 0x08;

struct Lit {
  int left = Chip::kVisibleDots, right = -1, top = 1000, bottom = -1;
  std::set<int> colours;
};
Lit lit(const Chip& chip) {
  Lit out;
  const auto pixels = chip.pixels();
  for (int y = 0; y < chip.visible_lines(); ++y) {
    for (int x = 0; x < Chip::kVisibleDots; ++x) {
      const int colour = pixels[static_cast<std::size_t>(y * Chip::kVisibleDots + x)];
      if (colour != 0) {
        out.left = std::min(out.left, x);
        out.right = std::max(out.right, x);
        out.top = std::min(out.top, y);
        out.bottom = std::max(out.bottom, y);
        out.colours.insert(colour);
      }
    }
  }
  return out;
}

void run_frame(Chip& chip, const Cdp1869Timing& timing) { chip.advance(timing.lines * Chip::kLineDots); }

} // namespace

TEST_CASE("CDP1869 predisplay runs from the line before the display to its end", "[cdp1869]") {
  for (const Cdp1869Timing& timing : {kCdp1869Pal, kCdp1869Ntsc}) {
    Memory memory;
    Chip chip(memory, timing);
    chip.restart();
    int first = -1;
    int last = -1;
    for (int line = 0; line < timing.lines; ++line) {
      if (chip.predisplay()) {
        first = first < 0 ? line : first;
        last = line;
      }
      // the first line of it is a warning: the memories are still the CPU's
      CHECK(chip.displaying() == (line > timing.predisplay_start && line < timing.display_end));
      chip.advance(Chip::kLineDots);
    }
    CHECK(first == timing.predisplay_start);
    CHECK(last == timing.display_end - 1);
    CHECK(chip.line() == 0);
  }
}

TEST_CASE("CDP1869 character sizes", "[cdp1869]") {
  Memory memory;
  memory.codes[41] = 1;
  memory.pcb = true;
  Chip chip(memory, kCdp1869Pal);
  chip.restart();
  const int left = kCdp1869Pal.first_cell * Chip::kCellDots - Chip::kFirstVisibleDot;
  const int top = kCdp1869Pal.predisplay_start + 1 - Chip::kFirstVisibleLine;

  SECTION("forty columns, nine lines") {
    chip.write(3, kFortyColumns, 0);
    chip.write(5, 0, kSingleLines);
    run_frame(chip, kCdp1869Pal);
    const auto found = lit(chip);
    CHECK(found.left == left + 6);
    CHECK(found.right == left + 11);
    CHECK(found.top == top + 9);
    CHECK(found.bottom == top + 17);
    CHECK(found.colours == std::set<int>{1});
  }
  SECTION("eight lines") {
    // 24 rows of these fill an NTSC display
    Chip ntsc(memory, kCdp1869Ntsc);
    ntsc.restart();
    ntsc.write(3, kFortyColumns, 0);
    ntsc.write(5, 0, kSingleLines | kEightLines);
    run_frame(ntsc, kCdp1869Ntsc);
    const int ntsc_top = kCdp1869Ntsc.predisplay_start + 1 - Chip::kFirstVisibleLine;
    CHECK(lit(ntsc).top == ntsc_top + 8);
    CHECK(lit(ntsc).bottom == ntsc_top + 15);
  }
  SECTION("eight lines on a PAL display, whose last three rows show the first three again") {
    chip.write(3, kFortyColumns, 0);
    chip.write(5, 0, kSingleLines | kEightLines);
    run_frame(chip, kCdp1869Pal);
    CHECK(lit(chip).top == top + 8);
    CHECK(lit(chip).bottom == top + 25 * 8 + 7);
  }
  SECTION("twenty columns, every line twice") {
    chip.write(3, 0, 0);
    chip.write(5, 0, 0);
    run_frame(chip, kCdp1869Pal);
    const auto found = lit(chip); // the third row's second
    CHECK(found.left == left + 12);
    CHECK(found.right == left + 23);
    CHECK(found.top == top + 36);
    CHECK(found.bottom == top + 53);
  }
  SECTION("half a character's dots in twenty columns") {
    memory.dots = 0x30;
    chip.write(3, 0, 0);
    chip.write(5, 0, 0);
    run_frame(chip, kCdp1869Pal);
    CHECK(lit(chip).right == left + 15);
  }
}

TEST_CASE("CDP1869 home address and wrap", "[cdp1869]") {
  Memory memory;
  memory.codes[0] = 1;
  memory.pcb = true;
  Chip chip(memory, kCdp1869Pal);
  chip.write(3, kFortyColumns, 0);
  chip.write(5, 0, kSingleLines);
  chip.write(7, 0, 920); // the last of the 24 rows first
  chip.restart();
  CHECK(chip.page_size() == 960);
  run_frame(chip, kCdp1869Pal);
  const int top = kCdp1869Pal.predisplay_start + 1 - Chip::kFirstVisibleLine;
  CHECK(lit(chip).top == top + 9);
  CHECK(lit(chip).bottom == top + 17);
}

TEST_CASE("CDP1869 colours", "[cdp1869]") {
  Memory memory;
  memory.codes.fill(1);
  memory.colour_bits = 0x40; // CCB0
  Chip chip(memory, kCdp1869Ntsc);
  const auto colours = [&](std::uint8_t control) {
    chip.write(3, static_cast<std::uint8_t>(kFortyColumns | control), 0);
    chip.write(5, 0, kSingleLines);
    chip.restart();
    run_frame(chip, kCdp1869Ntsc);
    return lit(chip).colours;
  };
  CHECK(colours(0x00) == std::set<int>{4}); // red
  CHECK(colours(0x20) == std::set<int>{4});
  CHECK(colours(0x40) == std::set<int>{2}); // blue
  CHECK(colours(0x03) == std::set<int>{3, 4});
  CHECK(colours(0x08 | 0x04) == std::set<int>{4, 8 + 4 * 8 + 4});
  // display off leaves the background only
  CHECK(colours(0x10 | 0x02) == std::set<int>{2});
  CHECK_FALSE(chip.predisplay());
  CHECK_FALSE(chip.displaying());
}

TEST_CASE("CDP1869 access to its memories", "[cdp1869]") {
  Memory memory;
  Chip chip(memory, kCdp1869Pal);
  chip.write(5, 0, 0);
  CHECK(chip.page_access(0x123) == 0x123);
  CHECK(chip.character_access(0x123) == 0x123);
  chip.write(5, 0, 0x01);
  chip.write(6, 0, 0x7C5);
  CHECK(chip.page_access(0x123) == 0x7C5);
  CHECK(chip.character_access(0x12B) == 0x3C5);
  CHECK(chip.character_access_line(0x12B) == 0xB);
  chip.write(5, 0, 0x41);
  chip.write(6, 0, 0x7C5);
  CHECK(chip.character_access(0x12B) == 0x7C5);
  CHECK(chip.character_access_line(0x12B) == 3);
}

TEST_CASE("CDP1869 states round-trip in mid-screen", "[cdp1869]") {
  Memory memory;
  for (std::size_t index = 0; index < memory.codes.size(); ++index) {
    memory.codes[index] = static_cast<std::uint8_t>(index & 1);
  }
  memory.pcb = true;
  Chip first(memory, kCdp1869Pal);
  first.write(3, kFortyColumns, 0);
  first.write(5, 0, kSingleLines);
  first.restart();
  first.advance(50'003);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);
  Chip second(memory, kCdp1869Pal);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();
  first.advance(70'000);
  second.advance(70'000);
  CHECK(std::vector(first.pixels().begin(), first.pixels().end()) ==
        std::vector(second.pixels().begin(), second.pixels().end()));
}

namespace {

constexpr int kCpuHz = 2'813'000;
constexpr int kFrameClocks = 56'160;
constexpr int kSecondFrames = 50;

// How often the sound crosses the middle in fifty frames.
int count_crossings(Cdp1869Sound& chip) {
  StereoSynth synth;
  synth.set_rates(kCpuHz, 48000.0);
  int crossings = 0;
  bool high = false;
  for (int frame = 0; frame < kSecondFrames; ++frame) {
    chip.end_frame(synth, kFrameClocks);
    const auto samples = synth.end_frame(kFrameClocks);
    for (std::size_t index = 0; index < samples.size(); index += 2) {
      constexpr int kThreshold = 1500;
      if (samples[index] > kThreshold && !high) {
        high = true;
        ++crossings;
      } else if (samples[index] < -kThreshold && high) {
        high = false;
        ++crossings;
      }
    }
  }
  return crossings;
}

} // namespace

TEST_CASE("CDP1869 tone", "[cdp1869]") {
  Cdp1869Sound chip;
  chip.set_amplitude(600);
  chip.write_tone(0x2A2F); // divider 42, octave 2, level 15
  // 2813000 / 512 * 4 / 43
  CHECK(std::abs(count_crossings(chip) / 2 - 510) <= 3);
  chip.write_tone(0x2A3F);
  CHECK(std::abs(count_crossings(chip) / 2 - 1020) <= 5);
  chip.write_tone(0x2AAF); // off
  count_crossings(chip);
  CHECK(count_crossings(chip) == 0);
}

TEST_CASE("CDP1869 tones above hearing are left out", "[cdp1869]") {
  Cdp1869Sound chip;
  chip.set_amplitude(600);
  chip.write_tone(0x007F); // 703 kHz
  count_crossings(chip);
  CHECK(count_crossings(chip) == 0);
}

TEST_CASE("CDP1869 noise", "[cdp1869]") {
  Cdp1869Sound chip;
  chip.set_amplitude(600);
  chip.write_noise(0x0F00); // the slowest, 1373 Hz
  const int slow = count_crossings(chip);
  CHECK(slow > 400);
  CHECK(slow < 1000);
  chip.write_noise(0x2F00);
  CHECK(count_crossings(chip) > 2 * slow);
  chip.write_noise(0xAF00); // off
  count_crossings(chip);
  CHECK(count_crossings(chip) == 0);
}

TEST_CASE("CDP1869 sound states round-trip", "[cdp1869]") {
  Cdp1869Sound first;
  first.set_amplitude(600);
  first.write_tone(0x112F);
  first.write_noise(0x3500);
  count_crossings(first);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);
  Cdp1869Sound second;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();
  CHECK(count_crossings(first) == count_crossings(second));
}
