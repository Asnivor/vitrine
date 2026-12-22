// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "host/timeline/timeline.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The session's timeline (docs/session-timeline.md) along the foot of the window while paused: its pictures, a bar to
// drag along, the takes, and the stretch to save. It shows and asks; the app moves the machine.
class TimelineStrip {
public:
  using Position = host::Timeline::Position;
  struct Callbacks {
    std::function<void(Position)> go_to;
    std::function<void()> play;
    // Without a start: from as far back as it can be played from.
    std::function<void(std::optional<Position> from, Position to)> save_movie;
    std::function<void(std::optional<Position> from, Position to)> save_video;
    std::function<void()> close;
  };

  TimelineStrip(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~TimelineStrip();
  TimelineStrip(const TimelineStrip&) = delete;
  TimelineStrip& operator=(const TimelineStrip&) = delete;

  // Each loop while it is to be seen. Cheap when nothing moved.
  void show(const host::Timeline& timeline, Rational frame_rate);
  void hide();
  [[nodiscard]] bool visible() const;
  void raise();
  // The machine is another one: nothing of the last is kept.
  void reset();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
