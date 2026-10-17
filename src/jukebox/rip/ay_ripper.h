// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/aymusic/ay_file.h"
#include "host/session.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::jukebox {

// A tune found by watching a Spectrum play (docs/jukebox.md §5.2, Method B).
struct RippedTune {
  std::uint64_t first_frame = 0;      // the machine's frame its player first wrote the AY
  std::uint16_t play = 0;             // the routine the interrupt calls that plays it (INTERRUPT)
  std::vector<std::uint16_t> path;    // every routine from the interrupt's handler to the AY writes
  std::uint16_t stack = 0;            // where the game's stack was: free for the player's
  std::vector<std::uint8_t> memory;   // &4000-&FFFF as the frame began, before PLAY's first call
  std::array<std::uint8_t, 16> start_registers{};  // the AY's registers then (the .ay's INIT sets them)
  // the AY's registers at each frame's end from first_frame, as the game played it
  std::vector<std::array<std::uint8_t, 14>> registers;
  bool pages_memory = false;  // the music is in more than one 128K bank: an .ay can't hold it
  int bank = -1;              // the 128K bank at &C000 while it plays (its contents are in `memory`)
  bool calls_rom = false;     // PLAY runs code below &4000: in an .ay that's RETs and RST 38s
  // after verify(): the share of frames whose registers the .ay version reproduces, and the PLAY
  // that did best among the routines on the path
  double match = 0;
  bool verified = false;
};

// Watches a Session running a ZX Spectrum and collects the tunes its interrupt plays on the AY.
// Construct it once the machine is made; call frame_done() after each frame. The hooks come off when
// it goes. The machine's own state is never changed.
class AyRipper {
public:
  explicit AyRipper(host::Session& session);
  ~AyRipper();
  AyRipper(const AyRipper&) = delete;
  AyRipper& operator=(const AyRipper&) = delete;

  void frame_done();

  // Tunes that have played for long enough to be taken (`settle_frames` of steady interrupt-driven
  // writes). The last may still be growing its register log.
  [[nodiscard]] const std::vector<RippedTune>& tunes() const { return tunes_; }

  // What was seen: AY writes from interrupt code and from the rest, and interrupts taken.
  struct Counts {
    std::uint64_t interrupt_writes = 0, other_writes = 0, interrupts = 0;
  };
  [[nodiscard]] const Counts& counts() const { return counts_; }

  std::uint32_t settle_frames = 50 * 3;
  // A tune's register log is kept this long, to check the .ay against.
  std::uint32_t log_frames = 50 * 10;

private:
  struct Frame {
    std::uint16_t entry;
    std::uint16_t sp;
    bool interrupt;
  };
  void step(std::uint64_t pc, std::uint64_t sp, bool interrupt);
  void port_write(std::uint64_t port, std::uint8_t value);
  void snapshot();
  [[nodiscard]] std::optional<std::vector<std::uint16_t>> interrupt_path() const;

  host::Session& session_;
  emu::MemoryDomain* bus_ = nullptr;
  emu::MemoryDomain* ay_view_ = nullptr;
  std::vector<Frame> stack_;
  std::uint16_t prev_pc_ = 0, prev_sp_ = 0;
  bool prev_was_call_ = false;
  int selected_ = 0;
  std::array<std::uint8_t, 16> registers_{};

  // this frame
  std::vector<std::uint16_t> frame_path_;  // the common path of this frame's interrupt AY writes
  bool frame_wrote_ = false;
  std::uint8_t frame_banks_ = 0;  // the banks at &C000 during this frame's interrupt AY writes
  bool frame_rom_ = false;

  // the tune being followed
  std::vector<std::uint16_t> current_path_;
  std::uint64_t current_start_ = 0;
  std::uint32_t current_frames_ = 0;
  std::uint32_t quiet_frames_ = 0;
  std::uint16_t current_stack_ = 0;
  std::vector<std::uint8_t> start_memory_;
  std::vector<std::array<std::uint8_t, 14>> current_log_;
  std::uint8_t current_banks_ = 0;
  bool current_rom_ = false;
  bool current_taken_ = false;

  std::vector<std::uint8_t> previous_memory_;  // &4000-&FFFF as the frame now running began
  std::array<emu::MemoryDomain*, 8> bank_domains_{};  // a 128K's banks, if the machine has them
  std::vector<std::uint8_t> previous_banks_;           // their contents as the frame began
  std::vector<std::uint8_t> start_banks_;
  std::uint8_t last_7ffd_ = 0;
  std::array<std::uint8_t, 16> previous_registers_{};
  std::array<std::uint8_t, 16> start_registers_{};
  std::uint16_t frame_irq_sp_ = 0;
  std::vector<RippedTune> tunes_;
  Counts counts_;
};

// Checks a tune's .ay version against the game: for each routine on its path, plays the .ay in the
// AY music core and compares the registers frame by frame; keeps the best (tune.play, tune.match).
void verify(RippedTune& tune);

// The .ay song for a tune, and a file of tunes (named after the game). Throws if a tune can't be an
// .ay (it pages 128K memory).
[[nodiscard]] cores::ay::Song to_song(const RippedTune& tune, std::string name);
[[nodiscard]] cores::ay::File to_file(const std::vector<RippedTune>& tunes, const std::string& game,
                                      const std::string& author = {});

} // namespace vitrine::jukebox
