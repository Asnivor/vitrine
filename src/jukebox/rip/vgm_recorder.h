// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/jukebox/vgm.h"
#include "emu/services.h"
#include "host/session.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::jukebox {

// Records what a machine plays on its sound chips as a VGM log (docs/jukebox.md §7a), from the core's
// SoundChipLog: every register write at its exact sample. Construct it with the machine running; call
// frame_done() after each frame. Logging comes off when it goes. The machine is never changed.
//
// whole() is everything recorded; rip() is the music: from its first audible frame, ending one time
// round its loop with the loop point set, found where the chips' registers repeat (as the .ay ripper
// finds a tune's length).
class VgmRecorder {
public:
  explicit VgmRecorder(host::Session& session);  // throws if the core can't log its chips
  ~VgmRecorder();
  VgmRecorder(const VgmRecorder&) = delete;
  VgmRecorder& operator=(const VgmRecorder&) = delete;

  void frame_done();
  [[nodiscard]] std::size_t frames() const { return frames_.size(); }
  // whether a channel was sounding as the last frame ended
  [[nodiscard]] bool audible() const { return !frames_.empty() && frames_.back().audible; }

  [[nodiscard]] std::vector<std::uint8_t> whole(const cores::vgm::Tag& tag) const;

  struct Rip {
    std::vector<std::uint8_t> file;
    std::size_t start_frame = 0;  // the first audible frame recorded
    std::size_t loop_frame = 0;   // where it loops (frames from the start); 0 with no loop found
    std::size_t length_frames = 0;
    bool looped = false;
  };
  // nullopt if nothing audible was played. The music is looked for from frame `from` (past a machine's own
  // power-on sound: the BBC's beep).
  [[nodiscard]] std::optional<Rip> rip(const cores::vgm::Tag& tag, std::size_t min_loop_frames = 250,
                                       std::size_t from = 0) const;

private:
  struct Frame {
    // where it starts: `start_cycle` cycles of `hz` after `base_sample` (a core may change its clock:
    // the jukebox does, from a Spectrum song to a CPC one)
    std::uint64_t base_sample = 0;
    std::uint64_t start_cycle = 0;
    std::uint32_t hz = 0;
    std::array<std::uint8_t, 16> ay_start{};
    std::array<std::uint8_t, 32> saa_start{};
    std::array<std::uint8_t, 12> sn_start{};
    std::vector<emu::SoundChipLog::Write> writes;
    std::uint64_t end_hash = 0;  // the registers at its end
    bool audible = false;        // at its end, a channel was sounding
  };

  [[nodiscard]] std::vector<std::uint8_t> render(std::size_t from, std::size_t to, std::optional<std::size_t> loop,
                                                 const cores::vgm::Tag& tag) const;
  [[nodiscard]] static std::uint64_t sample_of(const Frame& f, std::uint64_t cycle);
  [[nodiscard]] std::uint64_t end_sample(std::size_t to) const;

  emu::SoundChipLog* log_;
  std::vector<emu::SoundChipLog::Chip> chips_;
  std::uint32_t hz_ = 0;
  std::uint64_t base_sample_ = 0;
  std::uint64_t cycle_ = 0;  // since base_sample_, at hz_
  std::array<std::uint8_t, 16> ay_{};
  std::array<std::uint8_t, 32> saa_{};
  // the SN76489's latches, followed from its bytes (it has no registers to read back): the tones'
  // periods (low and high byte each), the noise control, the four attenuations, the latched register
  std::array<std::uint8_t, 12> sn_{};
  std::vector<Frame> frames_;
};

} // namespace vitrine::jukebox
