// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/concept/concept_kbd.cpp (BSD-3-Clause, AJR), for which key is where in the matrix
// Modifications: written anew as a part of Vitrine's

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

// (The namespace is the maker's: `concept` is a word of the language.)
namespace vitrine::cores::corvus {

// The Corvus Concept's keyboard of 91 keys, a Key Tronic one with a processor of its own (an 8048) that sends a byte
// on a serial line, at about 600 baud, each time a key goes down or comes up: the key's place in the matrix of twelve
// rows of eight, with the top bit set as it goes down. The shifts, Ctrl and Caps Lock are keys like any other: the
// computer keeps their state.
//
// What the processor does is modelled, not its program: the matrix is the one in MAME's concept_kbd.cpp (BSD-3-Clause,
// AJR), and the codes are the places in the boot ROM's own tables (&109F0: the row times eight plus the column).
class Keyboard {
public:
  static constexpr std::uint8_t kDown = 0x80;

  [[nodiscard]] static const std::vector<MatrixRow>& rows();
  [[nodiscard]] static std::map<std::string, std::string> bindings() { return MatrixKeyboard::bindings(rows()); }

  explicit Keyboard(emu::ControllerDefinition& controller) : keys_(controller, rows()) {}

  void reset();
  // Once a frame: the keys that moved since the last one, into the queue.
  void sample(const emu::InputFrame& input);
  // The next byte for the serial line.
  std::optional<std::uint8_t> take();
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 12;
  static constexpr std::size_t kQueueSize = 32;

  MatrixKeyboard keys_;
  std::array<std::uint8_t, kLines> down_{}; // as they were in the last frame
  std::array<std::uint8_t, kQueueSize> queue_{};
  std::uint32_t first_ = 0;
  std::uint32_t queued_ = 0;
};

} // namespace vitrine::cores::corvus
