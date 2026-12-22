// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/input_generator.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <map>
#include <vector>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;
using Position = host::Timeline::Position;

namespace {

const emu::CoreFactory& testcore() { return *cores::find_core("testcore"); }

host::SessionOptions no_options() { return {}; }

struct Player {
  explicit Player(host::TimelineConfig config = {.checkpoint_frames = 40, .shortest_take = 10})
      : session(testcore(), emu::SettingsValues(testcore().sync_schema()),
                emu::SettingsValues(testcore().settings_schema()), no_options()) {
    session.enable_timeline(config);
  }

  // Plays with seeded input; each frame's digest is kept by the frame that follows it.
  void play(int frames, std::uint64_t seed) {
    const host::RandomInput gen(session.controller(), seed);
    auto in = session.make_input();
    for (int i = 0; i < frames; ++i) {
      gen.fill(in, session.core().counters().frame);
      session.run_frame(in);
      digests[key(session.timeline()->now())] = session.digest();
    }
  }
  static std::pair<std::size_t, std::uint64_t> key(Position p) { return {p.take, p.frame}; }

  // Goes to a moment and checks that the picture and sound state are those first seen there.
  void check_moment(Position p) {
    INFO("take " << p.take << ", frame " << p.frame);
    session.go_to(p);
    CHECK(session.timeline()->now() == p);
    CHECK(session.core().counters().frame == p.frame);
    CHECK(session.digest().video == digests.at(key(p)).video);
  }

  host::Session session;
  std::map<std::pair<std::size_t, std::uint64_t>, host::FrameDigest> digests;
};

std::vector<std::uint8_t> tape(std::uint8_t seed) {
  std::vector<std::uint8_t> t(300);
  for (std::size_t i = 0; i < t.size(); ++i) {
    t[i] = static_cast<std::uint8_t>(i * seed + 7);
  }
  return t;
}

// Every frame of a movie played on a fresh machine.
std::vector<host::FrameDigest> played(const host::Movie& movie,
                                      const std::vector<std::vector<std::uint8_t>>& tapes = {}) {
  host::Session s(testcore(), emu::SettingsValues(testcore().sync_schema()),
                  emu::SettingsValues(testcore().settings_schema()));
  s.start_playback(host::Movie::from_bytes(movie.to_bytes()),
                   [&](const host::MediaEvent& e) -> std::optional<std::vector<std::uint8_t>> {
                     return tapes.at(static_cast<std::size_t>(e.name.at(0) - '0'));
                   });
  std::vector<host::FrameDigest> out;
  const auto in = s.make_input();
  for (std::size_t i = 0; i < movie.frames.size(); ++i) {
    s.run_frame(in);
    out.push_back(s.digest());
  }
  return out;
}

} // namespace

TEST_CASE("The timeline goes back to any moment exactly", "[host][timeline]") {
  Player p;
  p.play(300, 1);
  REQUIRE(p.session.timeline()->takes().size() == 1);
  CHECK(p.session.timeline()->takes()[0].checkpoints.size() == 8);
  CHECK(p.session.timeline()->takes()[0].checkpoints[3].picture.width > 0);
  for (const std::uint64_t frame : {1, 39, 40, 41, 160, 299, 300, 77}) {
    p.check_moment({0, frame});
  }
  CHECK(p.session.timeline()->takes().size() == 1); // looking changes nothing
  CHECK_THROWS(p.session.go_to({0, 301}));
  CHECK_THROWS(p.session.go_to({1, 0}));
}

TEST_CASE("Playing on from an earlier moment keeps what came after it", "[host][timeline]") {
  Player p;
  p.play(200, 1);
  p.session.go_to({0, 90});
  p.play(120, 2);
  auto& timeline = *p.session.timeline();
  REQUIRE(timeline.takes().size() == 2);
  CHECK(timeline.takes()[0].end == 200);
  CHECK(timeline.takes()[1].parent == Position{0, 90});
  CHECK_FALSE(timeline.takes()[1].anchored);
  p.check_moment({0, 200});
  p.check_moment({1, 95}); // before the second take has a state of its own
  p.check_moment({1, 210});
  p.check_moment({0, 91});
  // and a take from a take
  p.session.go_to({1, 150});
  p.play(60, 3);
  REQUIRE(timeline.takes().size() == 3);
  p.check_moment({2, 200});
  const auto path = timeline.path_to({2, 200});
  REQUIRE(path.size() == 3);
  CHECK(path[0].to == 90);
  CHECK(path[1].from == 90);
  CHECK(path[1].to == 150);
  CHECK(path[2].to == 200);
}

TEST_CASE("Rewinding makes one take, not one for each step", "[host][timeline]") {
  Player p;
  p.session.enable_rewind({.fixed_interval = 1});
  p.play(150, 1);
  const auto in = p.session.make_input();
  for (int i = 0; i < 40; ++i) {
    REQUIRE(p.session.rewind_step());
    p.session.run_frame(in);
  }
  const auto from = p.session.core().counters().frame;
  p.play(100, 2);
  auto& timeline = *p.session.timeline();
  REQUIRE(timeline.takes().size() == 2);
  CHECK(timeline.takes()[0].end == 150);
  CHECK(timeline.takes()[1].start == from - 1);
  p.check_moment({1, from + 100});
  p.check_moment({0, 150});
}

TEST_CASE("A state saved in this session is a place on the timeline; another is a new start", "[host][timeline]") {
  Player p;
  p.play(60, 1);
  const auto state = p.session.save_state();
  p.play(60, 1);
  p.session.load_state(state);
  CHECK(p.session.timeline()->now() == Position{0, 60});
  p.play(30, 2);
  REQUIRE(p.session.timeline()->takes().size() == 2);
  CHECK(p.session.timeline()->takes()[1].parent == Position{0, 60});

  Player other;
  other.play(20, 9);
  p.session.load_state(other.session.save_state());
  p.play(30, 3);
  REQUIRE(p.session.timeline()->takes().size() == 3);
  CHECK(p.session.timeline()->takes()[2].anchored);
  CHECK_FALSE(p.session.timeline()->takes()[2].parent);
  p.check_moment({2, 45});
  p.check_moment({1, 75});
}

TEST_CASE("Media changes are part of the timeline", "[host][timeline]") {
  Player p;
  p.play(30, 1);
  p.session.insert_media(0, tape(3), "0.tap");
  p.play(70, 1);
  const auto state = p.session.save_state();
  p.session.insert_media(0, tape(5), "1.tap"); // at the same moment as the state, but not in it
  p.play(50, 1);
  p.session.remove_media(0, 0);
  p.play(50, 1);
  for (const std::uint64_t frame : {10, 31, 90, 101, 140, 151, 199, 60}) {
    p.check_moment({0, frame});
  }
  p.session.load_state(state);
  p.play(20, 2);
  CHECK(p.session.timeline()->takes().back().anchored);

  p.session.go_to({0, 200});
  const std::vector<std::vector<std::uint8_t>> tapes{tape(3), tape(5)};
  const auto movie = p.session.timeline_movie({0, 200}, std::nullopt, "me");
  CHECK_FALSE(movie.anchor_state);
  REQUIRE(movie.frames.size() == 200);
  const auto seen = played(movie, tapes);
  for (const std::uint64_t frame : {1, 31, 101, 151, 200}) {
    CHECK(seen[frame - 1] == p.digests.at({0, frame}));
  }
  // testcore's picture shows the low byte of its frame counter, which starts again in a clip: so one from frame 256
  p.play(120, 1);
  const auto clip = p.session.timeline_movie({0, 320}, Position{0, 256}, "me");
  CHECK(clip.anchor_state);
  REQUIRE(clip.frames.size() == 64);
  const auto part = played(clip, tapes);
  CHECK(part.front().video == p.digests.at({0, 257}).video);
  CHECK(part.back().video == p.digests.at({0, 320}).video);
}

TEST_CASE("A movie can be made across takes", "[host][timeline]") {
  Player p;
  p.play(100, 1);
  p.session.go_to({0, 50});
  p.play(100, 2);
  const auto movie = p.session.timeline_movie({1, 150}, std::nullopt, "me");
  REQUIRE(movie.frames.size() == 150);
  const auto seen = played(movie);
  CHECK(seen[49] == p.digests.at({0, 50}));
  CHECK(seen[50] == p.digests.at({1, 51}));
  CHECK(seen[149] == p.digests.at({1, 150}));
  CHECK_THROWS(p.session.timeline_movie({1, 150}, Position{0, 80}, "me")); // not on the way there
}

TEST_CASE("What a debugger writes begins a take of its own", "[host][timeline]") {
  Player p;
  p.play(100, 1);
  auto* domains = p.session.core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  const auto poke = [&](std::uint8_t value) {
    auto all = domains->domains();
    const auto it = std::ranges::find_if(all, [](const auto* d) { return d->writable(); });
    REQUIRE(it != all.end());
    (*it)->poke(5, value);
    p.session.machine_changed();
  };
  poke(0x5A);
  p.play(100, 1);
  auto& timeline = *p.session.timeline();
  REQUIRE(timeline.takes().size() == 2);
  CHECK(timeline.takes()[1].anchored);
  CHECK(timeline.takes()[1].parent == Position{0, 100});
  p.check_moment({1, 170});
  CHECK(p.session.timeline_movie({1, 200}, std::nullopt, "me").frames.size() == 100);
  CHECK_THROWS(p.session.timeline_movie({1, 200}, Position{0, 50}, "me"));

  // written every frame: only the states are to be trusted
  p.session.go_to({1, 200});
  for (int i = 0; i < 100; ++i) {
    poke(static_cast<std::uint8_t>(i));
    p.play(1, 1);
  }
  const auto held = timeline.now().take;
  CHECK(timeline.takes().size() < 5);
  CHECK_FALSE(timeline.takes()[held].exact);
  CHECK_THROWS_WITH(p.session.timeline_movie({held, timeline.takes()[held].end}, std::nullopt, "me"),
                    ContainsSubstring("exactly"));
  p.session.go_to({held, timeline.takes()[held].end - 5});
  const auto now = timeline.now();
  CHECK(std::ranges::any_of(timeline.takes()[held].checkpoints, [&](const auto& c) { return c.frame == now.frame; }));
}

TEST_CASE("States are let go to keep to the memory allowed, and every moment stays in reach", "[host][timeline]") {
  Player roomy;
  roomy.play(1000, 1);
  const auto all = roomy.session.timeline()->state_bytes();
  Player p({.checkpoint_frames = 40, .state_bytes = all / 4, .shortest_take = 10});
  p.play(1000, 1);
  CHECK(p.session.timeline()->state_bytes() <= all / 4 + all / 20);
  CHECK(p.session.timeline()->takes()[0].checkpoints.size() == 25); // the pictures stay
  for (const std::uint64_t frame : {500, 3, 999}) {
    p.check_moment({0, frame});
  }
}

TEST_CASE("The timeline stays out of a movie's way", "[host][timeline]") {
  Player p;
  p.play(50, 1);
  p.session.start_recording("me");
  p.play(50, 2);
  CHECK_THROWS_WITH(p.session.go_to({0, 10}), ContainsSubstring("movie"));
  p.session.stop_movie();
  auto& timeline = *p.session.timeline();
  REQUIRE(timeline.takes().size() == 2); // its counters began again
  p.check_moment({1, 30});
  p.check_moment({0, 45});
}
