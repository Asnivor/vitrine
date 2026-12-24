// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/tests/test_machine.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::testing {

// What the tests of the machines with a CDP1869 share: typing with each one's shifts, reading the screen and listening.
class VisMachine : public TestMachine {
public:
  // `shifted` gives, for each character typed with the shift, the key under it.
  VisMachine(const std::string& core, const std::string& model, std::map<char, char> shifted, const Sync& sync = {})
      : TestMachine(core, model, sync), shifted_(std::move(shifted)) {}

  void type_text(std::string_view text) {
    for (const char character : text) {
      const auto under = shifted_.find(character);
      if (under != shifted_.end()) {
        press_shifted("Key Shift", std::string("Key ") + under->second, 5, 5);
      } else {
        type(std::string_view(&character, 1), 5, 5);
      }
    }
  }

  // The page memory as text, the codes' colour bit dropped.
  [[nodiscard]] std::string page_text() {
    auto* memory = session().core().service<emu::MemoryDomains>()->find("Page RAM");
    REQUIRE(memory != nullptr);
    std::string text;
    for (std::uint64_t address = 0; address < memory->size(); ++address) {
      text += static_cast<char>(memory->peek(address) & 0x7F);
    }
    return text;
  }
  [[nodiscard]] bool shows(std::string_view text) { return page_text().find(text) != std::string::npos; }

  // The colours in the picture, the border's included.
  [[nodiscard]] std::set<std::uint32_t> colours() {
    const auto video = session().core().video();
    std::set<std::uint32_t> found;
    for (int row = 0; row < video.height; ++row) {
      const auto* line = video.pixels + static_cast<std::ptrdiff_t>(row) * video.pitch;
      found.insert(line, line + video.width);
    }
    return found;
  }

  // How often the sound goes from one side to the other in some frames.
  [[nodiscard]] int crossings(int frames) {
    int count = 0;
    int last = 0;
    constexpr int kThreshold = 500;
    for (int frame = 0; frame < frames; ++frame) {
      run(1);
      const auto samples = session().core().audio().samples;
      for (std::size_t index = 0; index < samples.size(); index += 2) {
        const int sample = samples[index];
        if (std::abs(sample) > kThreshold) {
          count += last != 0 && (sample > 0) != (last > 0) ? 1 : 0;
          last = sample;
        }
      }
    }
    return count;
  }

  [[nodiscard]] bool tape_playing() { return session().core().service<emu::TapeDeckStatus>()->playing(); }

  // Runs until the text is on the screen, for at most `frames`.
  [[nodiscard]] bool wait_for(std::string_view text, int frames) {
    constexpr int kStep = 10;
    for (int frame = 0; frame < frames; frame += kStep) {
      if (shows(text)) {
        return true;
      }
      run(kStep);
    }
    return shows(text);
  }

private:
  std::map<char, char> shifted_;
};

} // namespace vitrine::cores::testing
