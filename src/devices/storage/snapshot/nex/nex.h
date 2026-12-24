// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A .nex program for the ZX Spectrum Next: a header of 512 bytes, perhaps a picture to show while it loads, and banks
// of 16K, as https://wiki.specnext.dev/NEX_file_format and its page of extensions (V1.3) describe it. The spans here
// are of the image that was read.
struct NexProgram {
  enum class Screen : std::uint8_t { None, Ula, LoRes, HiRes, HiColour, Layer2, Layer2Wide, Layer2Fine, Tilemap };

  struct Block {
    int bank = 0; // of 16K
    std::size_t offset = 0;
    std::span<const std::uint8_t> data;
  };

  std::string version; // "V1.2"
  bool needs_2mb = false;
  Screen screen = Screen::None;
  std::span<const std::uint8_t> palette; // of the screen's layer, 256 colours of two bytes, or empty
  std::vector<Block> blocks;             // the screen's first, in the order to load them
  std::span<const std::uint8_t> copper;  // a list to run while loading, or empty
  std::array<std::uint8_t, 4> tilemap{}; // registers &6B, &6C, &6E and &6F for a tilemap's screen
  std::uint8_t border = 0;
  std::uint8_t screen_colour = 0; // the HiRes colours as port &FF takes them, or a wide Layer 2's palette offset
  std::uint16_t stack_pointer = 0;
  std::uint16_t program_counter = 0; // 0: load it and don't start it
  std::uint8_t entry_bank = 0;       // at &C000 when it starts
  bool keeps_registers = false;      // the machine as it is, not as after a reset
  std::uint16_t file_handle = 0;     // it wants its own file left open
  int banks = 0;
  std::size_t appended = 0; // bytes after the last bank, for the program to read itself
};

[[nodiscard]] bool is_nex(std::span<const std::uint8_t> image);
// Throws std::runtime_error with a message for the user.
[[nodiscard]] NexProgram read_nex(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
