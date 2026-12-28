// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"
#include "emu/types.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::host {

// A Roland MT-32 or CM-32L on a machine's MIDI OUT, played by Munt (libmt32emu). It isn't part of the machine: like the
// real module, it stays as it was set up when a state is loaded, and nothing of it is in states or movies. The same
// bytes at the same times give the same sound, so a movie dumped from power-on always sounds the same.
class RolandModule {
public:
  // Null if the ROMs aren't a module's. `display` is given what a program writes on the module's display.
  static std::unique_ptr<RolandModule> open(std::span<const std::uint8_t> control, std::span<const std::uint8_t> pcm,
                                            emu::MessageSink display = {});
  ~RolandModule();
  RolandModule(const RolandModule&) = delete;
  RolandModule& operator=(const RolandModule&) = delete;

  void set_volume(int percent);
  // A frame's bytes and its sound: plays the module over `machine`, for as long as that lasts (`frames` when the
  // machine made no sound of its own). The sound is a frame late, so that notes keep the times the machine sent them
  // at.
  emu::AudioView play(std::span<const emu::MidiOut::Byte> sent, emu::AudioView machine, std::size_t frames);
  // Ends every note, as when the machine jumps to another moment.
  void silence();

private:
  struct Synth;
  explicit RolandModule(std::unique_ptr<Synth> synth);

  std::unique_ptr<Synth> synth_;
  bool timed_ = false;      // whether offset_ holds
  std::int64_t offset_ = 0; // from the machine's time to the module's, in the module's samples
  unsigned played_ = 0;     // frames
  std::vector<std::int16_t> mix_;
};

} // namespace vitrine::host
