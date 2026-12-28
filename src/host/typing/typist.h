// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"

#include <cstddef>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::emu {
class Core;
class OnScreenKeyboard;
class TapeDeckStatus;
} // namespace vitrine::emu

namespace vitrine::host {

// Types on the machine's own keyboard, a key every few frames, as its user would: a movie records it as ordinary input.
//
// What to type is a script: characters stand for themselves, with these besides:
//   \n            the machine's Return
//   ~120          120 frames of nothing
//   {}            nothing at all: between a number of frames and a digit to type, as in ~30{}280R
//   {F1}          a control by its name, with or without "Key ": {Play Tape}
//   {Shift+P}     several together, the last pressed after the others
//   {Shift+Break+}  the same, but all except the last held for another second (a BBC's boot)
//   {Shift*200}   a control held for 200 frames
//   {Mouse X=-40*3}  an axis moved by that much in each of three frames, or with no star in one
//   {Play}        the tape deck's Play, unless it is playing already
//   {Tape}        nothing until the tape has run and then stood still for a second: the program is in
//   {Tape*400}    the same for 400 frames, for a machine that stops its tape for longer between two blocks
//   {Tape@95}     nothing until the tape has come to its 95th second, or has stopped
class Typist {
public:
  // `system` is the core's id, for the characters that aren't on the same key everywhere. The core must outlive this.
  Typist(emu::Core& core, std::string_view system);

  // Adds to what is still to be typed. A character that the keyboard lacks is left out.
  void type(std::string_view script);
  void clear() { steps_.clear(); }
  [[nodiscard]] bool busy() const { return !steps_.empty(); }

  // The buttons to hold in the next frame. Call it once a frame.
  [[nodiscard]] std::vector<std::size_t> next_frame();
  struct Axis {
    std::size_t index = 0;
    int value = 0;
  };
  // ...and the axes that move in it, after next_frame().
  [[nodiscard]] const std::vector<Axis>& moved() const { return moved_; }
  // Both into a frame's input; what it pressed in the frame before is let go.
  void fill(emu::InputFrame& input);

private:
  enum class Kind { Keys, Play, Tape, TapePlace };
  struct Step {
    int frames = 1;
    std::vector<std::size_t> held;
    Kind kind = Kind::Keys;
    int still = 0; // for how many frames the tape must have stood
    int place = 0; // the second it must have come to
    std::vector<Axis> axes = {};
  };

  [[nodiscard]] std::size_t find(std::string_view control) const; // npos: there is none
  [[nodiscard]] std::vector<std::size_t> keys_for(char c) const;
  [[nodiscard]] std::vector<std::size_t> chord(std::string_view names) const;
  [[nodiscard]] bool tape_done(int still);
  void press(const std::vector<std::size_t>& keys, bool keep_modifiers = false);

  std::vector<std::string> names_;
  struct Known {
    std::string name;
    int neutral = 0;
  };
  std::vector<Known> axes_;
  void learn_legends(const emu::OnScreenKeyboard* keyboard);
  void learn_shifted(const emu::OnScreenKeyboard* keyboard);

  std::string system_;
  std::map<char, std::vector<std::size_t>> legends_; // for a keyboard that says itself what is where
  std::map<char, std::vector<std::size_t>> printed_; // the shifted marks on its keys, for what nothing else says
  int hold_; // frames a key is down, and up after it
  bool prefix_shift_; // the PC-1500: SHIFT is a key of its own before the key, not held with it
  const emu::TapeDeckStatus* deck_ = nullptr;
  double tape_at_ = -1;    // where the tape was in the frame before
  bool tape_ran_ = false;
  int tape_still_ = 0;     // frames
  std::deque<Step> steps_;
  std::vector<std::size_t> pressed_; // by fill()
  std::vector<Axis> moved_;
};

} // namespace vitrine::host
