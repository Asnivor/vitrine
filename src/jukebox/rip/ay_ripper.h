// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/jukebox/ay_file.h"
#include "host/session.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::jukebox {

// The Z80 at an instruction boundary: what a beeper tune's .ay restores to carry on where the game was.
struct CpuState {
  std::uint16_t af = 0, bc = 0, de = 0, hl = 0, af_ = 0, bc_ = 0, de_ = 0, hl_ = 0, ix = 0, iy = 0, sp = 0, pc = 0;
  std::uint8_t i = 0, im = 0;
  bool iff1 = false;
};

// A tune found by watching a Spectrum play (docs/jukebox.md §5.2, Method B).
struct RippedTune {
  std::string source;  // which medium it came from (a tape's side), when a set was scanned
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
  bool all_ram = false;       // it plays with the +3's all-RAM paging (&1FFD bit 0): RAM at &0000
  // Played from the main program once a frame (HALT, CALL the player), not from the interrupt: the
  // path is then the program's own calls, and the routine nearest the writes that plays back wins.
  bool main_loop = false;
  // Beeper music: the speaker toggled by a busy loop, not the AY. Taken as the whole machine at an
  // instruction boundary early in the tune (memory and `cpu`); its .ay restores the registers and goes
  // on from there. `beeps`: the speaker's changes of level per frame from then, to check against.
  bool beeper = false;
  CpuState cpu;
  std::vector<std::uint16_t> beeps;
  // How long the game's interrupt handler ran, on average, while the tune played (T-states): the .ay's
  // own handler at &0038 takes as long, so a loop that runs with interrupts on keeps its tempo.
  std::uint32_t interrupt_tstates = 0;
  // A second start: the memory and registers as the first audible frame began. A game may start its
  // interrupt's player (writing silence) before it sets the tune going; verify() keeps whichever
  // start plays back better. `audible_offset`: that frame's place in `registers`.
  std::vector<std::uint8_t> audible_memory;
  std::array<std::uint8_t, 16> audible_registers{};
  std::size_t audible_offset = 0;
  bool calls_rom = false;     // PLAY runs code below &4000: in an .ay that's RETs and RST 38s
  // after verify(): the share of frames whose registers the .ay version reproduces, and the PLAY
  // that did best among the routines on the path
  double match = 0;
  bool verified = false;
  // after verify(): how long the .ay plays before it loops (its intro and one time round), in frames,
  // found by playing it until its AY registers repeat; 0 if it didn't within the time tried (and for
  // beeper tunes). A tune that falls silent ends there.
  std::uint32_t length_frames = 0;
  // after verify(): the 256-byte pages of &4000-&FFFF its .ay version read while it played that long (a whole
  // time round, or 12 minutes): only those go into the .ay, so a game's tunes fit one file. Empty: all of them.
  std::vector<bool> pages_read;
  // after verify(): its .ay's AY registers a frame (a hash of each), as far as it was played to find its length
  std::vector<std::uint64_t> played;
  // A stretch of an earlier tune's music (that tune's index), not a tune of its own: a demo or game that starts
  // its player part-way through one song (each part of a demo looping its own section) is caught again at each
  // start. Set by remove_duplicates(); -1 if it is a tune of its own.
  int part_of = -1;
};

// The frame at which a register log (a hash a frame) has played its intro and one time round its
// loop: the shortest period p (at least `min_period`) with which the whole of the log's end repeats,
// one full period seen twice; the length is where that repetition begins. A log that ends in a
// steady state (silence) ends where it begins. 0 if neither.
// `period`, if given, is set to the loop's length (0 for a steady end, or none).
[[nodiscard]] std::uint32_t loop_length(const std::vector<std::uint64_t>& frames, std::size_t min_period = 250,
                                        std::size_t* period = nullptr);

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
    std::uint64_t music_frames = 0;  // frames with music heard: the AY played, or the beeper busy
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
  std::vector<std::uint16_t> frame_main_path_;  // and of its writes from the main program
  bool frame_main_wrote_ = false;
  std::uint16_t frame_main_sp_ = 0;
  bool current_main_ = false;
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
  // beeper music
  void capture_cpu();
  std::uint8_t last_fe_ = 0;
  std::uint32_t frame_beeps_ = 0;
  std::uint32_t beeper_run_ = 0;      // frames in a row with the speaker busy
  std::uint32_t beeper_quiet_ = 0;
  bool beeper_capture_pending_ = false;
  bool beeper_following_ = false;
  std::uint32_t beeper_cooldown_ = 0;  // quiet frames needed before another beeper tune is taken
  std::uint64_t irq_start_ = 0;        // the cycle count as the latest interrupt's handler began
  std::uint64_t irq_total_ = 0, irq_count_ = 0;  // handler time while a beeper tune is followed
  RippedTune beeper_tune_;
  std::uint8_t last_1ffd_ = 0;
  bool frame_all_ram_ = false, current_all_ram_ = false;
  bool audible_taken_ = false;
  std::vector<std::uint8_t> audible_memory_;
  std::array<std::uint8_t, 16> audible_registers_{};
  std::size_t audible_offset_ = 0;
  std::array<std::uint8_t, 16> previous_registers_{};
  std::array<std::uint8_t, 16> start_registers_{};
  std::uint16_t frame_irq_sp_ = 0;
  std::vector<RippedTune> tunes_;
  Counts counts_;
};

// Whether a tune is kept as an .ay: one bank, and its .ay plays back as the game did (AY music: 90% of
// frames the same registers; beeper music, compared by the speaker's changes per frame, which drift
// with its timing inside a frame: 70%).
[[nodiscard]] inline bool can_export(const RippedTune& t) {
  return !t.pages_memory && t.match >= (t.beeper ? 0.7 : 0.9);
}

// Whether two tunes are the same music: the same AY registers frame for frame (or, for beeper music,
// the same speaker changes) over the frames both logged, at least four seconds of them. A game's
// side B often repeats side A's music (a 128K version beside the 48K, levels with the title tune).
[[nodiscard]] bool same_music(const RippedTune& a, const RippedTune& b);
// Drops the tunes that are the same music as one before them, keeping the first.
void remove_duplicates(std::vector<RippedTune>& tunes);

// Checks a tune's .ay version against the game: for each routine on its path, plays the .ay in the
// AY music core and compares the registers frame by frame; keeps the best (tune.play, tune.match).
void verify(RippedTune& tune);

// The .ay song for a tune, and a file of tunes (named after the game). Throws if a tune can't be an
// .ay (it pages 128K memory).
[[nodiscard]] cores::ay::Song to_song(const RippedTune& tune, std::string name);
[[nodiscard]] cores::ay::File to_file(const std::vector<RippedTune>& tunes, const std::string& game,
                                      const std::string& author = {});

} // namespace vitrine::jukebox
