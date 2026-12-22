// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/types.h"
#include "host/movie/movie.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::host {

struct TimelineConfig {
  // Checkpoints (a state and a small picture) are this many frames apart.
  std::uint32_t checkpoint_frames = 500;
  // The states kept may take this much memory, compressed. Past it the closest together go first: their moments can
  // still be reached, by running on from an earlier state. Pictures and input are not counted: they are small.
  std::size_t state_bytes = 256u * 1024 * 1024;
  // A take shorter than this is forgotten when the user goes back again (stepping back frame by frame leaves many).
  std::uint32_t shortest_take = 50;
};

// A small picture of a moment, for the strip.
struct TimelinePicture {
  static constexpr int kMaxWidth = 160;
  static constexpr int kMaxHeight = 120;
  int width = 0;
  int height = 0;
  std::vector<std::uint16_t> pixels; // RGB565
};
[[nodiscard]] TimelinePicture make_timeline_picture(const emu::VideoView& video);

// Everything a session has played (docs/session-timeline.md): each frame's input, each media change, and a state every
// few seconds. Nothing in it is ever overwritten: going back and playing on starts a new take beside the old one.
//
// Holds data only. Session feeds it, and carries out a Route to go somewhere.
class Timeline {
public:
  // A moment: before `frame` (the core's frame counter) runs, with that frame's media changes made.
  struct Position {
    std::size_t take = 0;
    std::uint64_t frame = 0;
    friend bool operator==(const Position&, const Position&) = default;
  };

  struct Checkpoint {
    std::uint64_t frame = 0;
    std::vector<std::byte> state; // zstd; empty once it was let go to save memory
    TimelinePicture picture;
  };

  // A stretch of play without a break.
  struct Take {
    std::optional<Position> parent; // where it left off from; none: the session's start, or a state from elsewhere
    std::uint64_t start = 0;        // its first frame
    std::uint64_t end = 0;          // one past its last
    // It can be played from its own first state. Otherwise it runs on from its parent.
    bool anchored = false;
    // Something other than its input changed the machine often (a frozen memory value): only its checkpoints are to be
    // trusted, not the frames replayed between them.
    bool exact = true;
    bool power_on = false;                // anchored at a machine just made, with nothing of the user's in it
    std::vector<MediaEvent> media_before; // anchored: the media changes that fill the machine's slots as they were
    std::vector<MediaEvent> events;       // media changes during it, at their frames
    std::vector<Checkpoint> checkpoints;  // an anchored take's first is at its start and is never let go
  };

  // How to reach a position: load a state, then run these stretches.
  struct Route {
    struct Leg {
      std::size_t take = 0;
      std::uint64_t from = 0;
      std::uint64_t to = 0;
      bool events_at_from_done = false; // they are in the state
    };
    Position state_at;
    const std::vector<std::byte>* state = nullptr; // zstd
    std::vector<MediaEvent> media;                 // what the slots held at the state
    std::vector<Leg> legs;
    Position target; // where it leads: the checkpoint itself in a take that isn't exact
  };

  explicit Timeline(TimelineConfig config = {});
  ~Timeline();
  Timeline(const Timeline&) = delete;
  Timeline& operator=(const Timeline&) = delete;

  // ---- being recorded (called by Session) ----
  struct Machine {
    std::uint64_t frame = 0;
    bool power_on = false;
    // Writes the machine's state into the buffer.
    std::function<void(std::vector<std::byte>&)> save;
    // The media changes that fill the slots as they are now.
    std::function<const std::vector<MediaEvent>&()> media;
  };
  void before_frame(const Machine& machine);
  void after_frame(const emu::InputFrame& input, const emu::VideoView& video);
  // A media change, about to be made before the next frame runs.
  void media_changed(const Machine& machine, MediaEvent event);
  // Rewound: the machine is now at this earlier frame of what it was playing.
  void moved_back(std::uint64_t frame);
  void moved_to(Position position);
  // Something other than input changed the machine (a debugger's write): play goes on from a state of its own.
  void disturbed() { disturbed_ = true; }
  // The machine is in a state the timeline doesn't know (a state file from another day).
  void state_from_elsewhere();
  // A state the user has just saved, and one being loaded: its place, if it was saved in this session.
  void state_saved(std::uint64_t hash);
  [[nodiscard]] std::optional<Position> find_state(std::uint64_t hash) const;

  // ---- being looked at ----
  [[nodiscard]] const std::vector<Take>& takes() const { return takes_; }
  [[nodiscard]] bool empty() const { return takes_.empty(); }
  [[nodiscard]] Position now() const { return cursor_; }
  // The stretches that lead to a position, first to last: what the strip shows.
  [[nodiscard]] std::vector<Route::Leg> path_to(Position position) const;
  // The first position of the unbroken run a position is in: a movie can start there.
  [[nodiscard]] std::size_t anchor_of(std::size_t take) const;
  [[nodiscard]] emu::InputFrame input_at(Position position, const emu::ControllerDefinition& def) const;
  // Nothing if the position is not on the timeline. Prefers to run at least one frame, so that there is a picture.
  [[nodiscard]] std::optional<Route> route_to(Position position);
  [[nodiscard]] std::size_t state_bytes() const { return state_bytes_; }

private:
  // Input, one record for each stretch of frames it stayed the same: button bits, then axes.
  struct Input {
    std::vector<std::uint64_t> starts;
    std::vector<std::uint32_t> words;
  };
  struct Compressor;

  void begin_take(Take take);
  void anchor(const Machine& machine, std::optional<Position> parent);
  void checkpoint(const Machine& machine);
  void leave_for(Position position);
  void drop_last_take();
  void compress_some(std::size_t bytes);
  void finish_compressing();
  void thin_out();
  [[nodiscard]] bool has_children(std::size_t take) const;
  [[nodiscard]] std::vector<MediaEvent> media_at(Position position) const;

  TimelineConfig config_;
  std::vector<Take> takes_;
  std::vector<Input> inputs_; // per take
  std::optional<emu::InputFrame> last_input_;
  Position cursor_;
  bool disturbed_ = false;
  bool disturbed_since_checkpoint_ = false;
  bool elsewhere_ = true; // the next frame starts from a state with no past
  bool picture_due_ = false;
  std::unique_ptr<Compressor> compressor_;
  std::size_t state_bytes_ = 0;
  struct Saved {
    std::uint64_t hash = 0;
    Position position;
    std::size_t events = 0; // the take's media changes up to then
  };
  std::vector<Saved> saved_;
};

} // namespace vitrine::host
