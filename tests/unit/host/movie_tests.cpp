// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/sha1.h"
#include "cores/registry.h"
#include "host/avdump/av_dump.h"
#include "host/avdump/movie_video.h"
#include "host/input_generator.h"
#include "host/movie/chapters.h"
#include "host/movie/input_log.h"
#include "host/movie/movie.h"
#include "host/session.h"
#include "host/state/savestate_file.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;

namespace {

const emu::CoreFactory& testcore() { return *cores::find_core("testcore"); }

host::Session make_session() {
  return host::Session(testcore(), emu::SettingsValues(testcore().sync_schema()),
                       emu::SettingsValues(testcore().settings_schema()));
}

// Plays `frames` frames with seeded input, collecting digests.
std::vector<host::FrameDigest> play(host::Session& s, int frames, std::uint64_t seed = 5) {
  std::vector<host::FrameDigest> out;
  const host::RandomInput gen(s.controller(), seed);
  auto in = s.make_input();
  for (int i = 0; i < frames; ++i) {
    gen.fill(in, s.core().counters().frame);
    s.run_frame(in);
    out.push_back(s.digest());
  }
  return out;
}

// Plays back: the user's input is ignored (neutral), the movie drives the core.
std::vector<host::FrameDigest> replay(host::Session& s, int frames) {
  std::vector<host::FrameDigest> out;
  auto in = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
    out.push_back(s.digest());
  }
  return out;
}

std::vector<std::uint8_t> tape(std::uint8_t seed) {
  std::vector<std::uint8_t> t(300);
  for (std::size_t i = 0; i < t.size(); ++i) {
    t[i] = static_cast<std::uint8_t>(i * seed + 7);
  }
  return t;
}

} // namespace

TEST_CASE("Mnemonics follow BizHawk's tables", "[host][movie]") {
  CHECK(host::mnemonic("P1 Up", "TestCore") == 'U');
  CHECK(host::mnemonic("P2 Fire", "TestCore") == 'F');
  CHECK(host::mnemonic("Reset", "TestCore") == 'r');
  CHECK(host::mnemonic("Key A", "TestCore") == 'A');
  CHECK(host::mnemonic("Key Caps Shift", "ZXSpectrum") == '^');
  CHECK(host::mnemonic("Key Symbol Shift", "ZXSpectrum") == 'v');
  CHECK(host::mnemonic("Play Tape", "ZXSpectrum") == 'P');
  CHECK(host::mnemonic("Something Long", "TestCore") == '!');
}

TEST_CASE("The input log codec writes BizHawk's line format and reads it back", "[host][movie]") {
  emu::ControllerDefinition def("Test");
  const auto up = def.add_button("P1 Up");
  const auto fire = def.add_button("P1 Fire");
  const auto reset = def.add_button("Reset");
  const auto paddle = def.add_axis("P1 Paddle", {0, 255, 128});

  const host::InputLogCodec codec(def, "TestCore");
  CHECK(codec.log_key() == "#Reset|#P1 Paddle|P1 Up|P1 Fire|");

  emu::InputFrame in(def);
  in.set_pressed(up, true);
  in.set_pressed(reset, true);
  in.set_axis(paddle, 42);
  const auto line = codec.encode(in);
  CHECK(line == "|r|   42,U.|");

  emu::InputFrame out(def);
  codec.decode(line, out);
  CHECK(out == in);
  CHECK_FALSE(out.pressed(fire));
}

TEST_CASE("A movie's own LogKey decides the column order on playback", "[host][movie]") {
  emu::ControllerDefinition def("Test");
  const auto up = def.add_button("P1 Up");
  const auto fire = def.add_button("P1 Fire");
  // Columns swapped, plus one the core does not have.
  const host::InputLogCodec codec(def, "TestCore", "#P1 Fire|P1 Gone|P1 Up|");
  emu::InputFrame out(def);
  codec.decode("|F.U|", out);
  CHECK(out.pressed(fire));
  CHECK(out.pressed(up));
  CHECK_THROWS(codec.decode("|F|", out));
}

TEST_CASE("A recorded movie replays frame-for-frame in a fresh session", "[host][movie]") {
  auto rec = make_session();
  rec.start_recording("tester");
  const auto original = play(rec, 300);
  REQUIRE(rec.movie()->movie().frames.size() == 300);

  // Through bytes, as on disk.
  const auto movie = host::Movie::from_bytes(rec.movie()->movie().to_bytes());
  CHECK(movie.header("MovieVersion") == "Vitrine v1");
  CHECK(movie.header("Core") == "Vitrine.testcore");
  CHECK(movie.header("Platform") == "TestCore");
  CHECK(movie.header("Author") == "tester");
  CHECK_FALSE(movie.anchor_state.has_value());

  auto pb = make_session();
  pb.start_playback(movie, {});
  CHECK(replay(pb, 300) == original);
  CHECK(pb.take_movie_ended());
  CHECK(pb.movie()->mode() == host::MovieMode::Finished);
}

TEST_CASE("A movie recorded from a savestate replays from its anchor", "[host][movie]") {
  auto rec = make_session();
  play(rec, 77, 9);  // some play before recording starts
  rec.start_recording("tester");
  CHECK(rec.core().counters().frame == 0);
  const auto original = play(rec, 120);

  const auto movie = host::Movie::from_bytes(rec.movie()->movie().to_bytes());
  REQUIRE(movie.anchor_state.has_value());
  CHECK(movie.header("StartsFromSavestate") == "True");

  auto pb = make_session();
  pb.start_playback(movie, {});
  CHECK(replay(pb, 120) == original);
}

TEST_CASE("Media changes are recorded and replayed from verified files", "[host][movie]") {
  auto rec = make_session();
  rec.insert_media(0, tape(3), "first.tap", "C:/games/first.tap");
  rec.start_recording("tester");
  auto original = play(rec, 40);
  rec.insert_media(0, tape(5), "second.tap", "C:/games/second.tap");  // mid-movie swap
  const auto more = play(rec, 40);
  original.insert(original.end(), more.begin(), more.end());

  const auto movie = host::Movie::from_bytes(rec.movie()->movie().to_bytes());
  REQUIRE(movie.media.size() == 2);
  CHECK(movie.media[0].frame == 0);
  CHECK(movie.media[1].frame == 40);
  CHECK(movie.media[1].name == "second.tap");

  const std::map<std::string, std::vector<std::uint8_t>> files = {{"C:/games/first.tap", tape(3)},
                                                                  {"C:/games/second.tap", tape(5)}};
  const host::MediaResolver resolver = [&](const host::MediaEvent& e) -> std::optional<std::vector<std::uint8_t>> {
    const auto it = files.find(e.path);
    return it != files.end() ? std::optional(it->second) : std::nullopt;
  };
  auto pb = make_session();
  pb.start_playback(movie, resolver);
  CHECK(replay(pb, 80) == original);

  SECTION("a missing file is reported before playback starts") {
    auto other = make_session();
    CHECK_THROWS_WITH(other.start_playback(movie, {}), ContainsSubstring("first.tap"));
  }
  SECTION("a different file with the same name is rejected") {
    auto other = make_session();
    const host::MediaResolver wrong = [](const host::MediaEvent&) { return std::optional(tape(9)); };
    CHECK_THROWS_WITH(other.start_playback(movie, wrong), ContainsSubstring("not the same file"));
  }
}

TEST_CASE("Loading a state while recording carries on from that point", "[host][movie]") {
  auto rec = make_session();
  rec.start_recording("tester");
  play(rec, 50);
  const auto state = host::write_savestate(rec);
  play(rec, 50, 99);  // a mistake...
  REQUIRE(rec.movie()->movie().frames.size() == 100);

  host::read_savestate(rec, state);  // ...undone (read-write)
  CHECK(rec.movie()->movie().frames.size() == 50);
  CHECK(rec.movie()->movie().rerecords() == 1);
  CHECK(rec.movie()->mode() == host::MovieMode::Record);
  const auto redo = play(rec, 30, 7);

  // The movie now holds the original 50 frames plus the redo, and replays to the same picture.
  auto pb = make_session();
  pb.start_playback(host::Movie::from_bytes(rec.movie()->movie().to_bytes()), {});
  const auto replayed = replay(pb, 80);
  CHECK(std::vector<host::FrameDigest>(replayed.begin() + 50, replayed.end()) == redo);
}

TEST_CASE("Read-only playback rejects a state from another timeline", "[host][movie]") {
  auto rec = make_session();
  rec.start_recording("tester");
  play(rec, 60);
  const auto movie = host::Movie::from_bytes(rec.movie()->movie().to_bytes());

  // A state from a different recording of the same machine.
  auto other = make_session();
  other.start_recording("someone else");
  play(other, 30, 42);
  const auto foreign_state = host::write_savestate(other);

  auto pb = make_session();
  pb.start_playback(movie, {});
  replay(pb, 10);
  const auto own_state = host::write_savestate(pb);
  CHECK_THROWS_WITH(host::read_savestate(pb, foreign_state), ContainsSubstring("different timeline"));
  replay(pb, 20);
  CHECK_NOTHROW(host::read_savestate(pb, own_state));
  CHECK(pb.core().counters().frame == 10);
  CHECK(pb.movie()->mode() == host::MovieMode::Play);

  SECTION("a state without a movie log is refused during a movie") {
    auto plain = make_session();
    play(plain, 5);
    CHECK_THROWS_WITH(host::read_savestate(pb, host::write_savestate(plain)),
                      ContainsSubstring("not made during this movie"));
  }
}

TEST_CASE("Playback refuses a movie for other sync settings", "[host][movie]") {
  auto rec = make_session();
  rec.start_recording("tester");
  play(rec, 5);
  const auto movie = rec.movie()->movie();

  emu::SettingsValues sync(testcore().sync_schema());
  sync.set_assignment("seed=77");
  host::Session other(testcore(), sync, emu::SettingsValues(testcore().settings_schema()));
  CHECK_THROWS_WITH(other.start_playback(movie, {}), ContainsSubstring("different machine settings"));
}

namespace {
struct CountedFrames final : host::AvWriter {
  explicit CountedFrames(std::vector<std::uint64_t>& to) : numbers(to) {}
  void begin(const host::AvFormat&) override {}
  void set_frame(std::uint64_t number) override { numbers.push_back(number); }
  void frame(std::span<const std::uint32_t>) override {}
  void audio(std::span<const std::int16_t>) override {}
  void finish() override {}
  std::vector<std::uint64_t>& numbers;
};
} // namespace

TEST_CASE("A video is made of a stretch of a movie", "[host][movie][movievideo]") {
  auto s = make_session();
  s.start_recording("tester");
  auto input = s.make_input();
  for (int i = 0; i < 40; ++i) {
    s.run_frame(input);
  }
  const auto made = [&](std::uint64_t from, std::uint64_t to) {
    std::vector<std::uint64_t> numbers;
    host::MovieVideo video(testcore(), emu::SettingsValues(testcore().settings_schema()), {}, s.movie()->movie(), {},
                           std::make_unique<host::AvDumper>(std::make_unique<CountedFrames>(numbers)));
    video.set_range(from, to);
    while (!video.run(std::chrono::milliseconds(1))) {
    }
    return numbers;
  };
  const auto whole = made(0, 0);
  REQUIRE(whole.size() == 40);
  const auto part = made(10, 25);
  REQUIRE(part.size() == 15);
  CHECK(part.front() == whole[10]);
  CHECK(part.back() == whole[24]);
  CHECK(made(30, 0).size() == 10);
  CHECK(made(0, 1000).size() == 40);
}

TEST_CASE("A movie's chapters are in order, and its videos have those of their stretch", "[host][movie][chapters]") {
  constexpr Rational kRate{50, 1};
  std::vector<host::Chapter> chapters;
  CHECK(host::add_chapter(chapters, 500, "The cave") == 0);
  CHECK(host::add_chapter(chapters, 100) == 0);
  CHECK(chapters[0].title == "Chapter 2");
  host::add_chapter(chapters, 100, "Level\t1");
  REQUIRE(chapters.size() == 2);
  CHECK(chapters[0].title == "Level 1");
  CHECK(host::parse_chapters_text(host::chapters_text(chapters)) == chapters);

  using Chapters = std::vector<host::VideoChapter>;
  CHECK(host::video_chapters(chapters, 0, 1000, kRate) ==
        Chapters{{0, 2000, "Start"}, {2000, 10000, "Level 1"}, {10000, 20000, "The cave"}});
  CHECK(host::video_chapters(chapters, 200, 400, kRate) == Chapters{{0, 4000, "Level 1"}});
  CHECK(host::video_chapters(chapters, 500, 550, kRate) == Chapters{{0, 1000, "The cave"}});
  CHECK(host::video_chapters({}, 0, 1000, kRate).empty());
  CHECK(host::chapter_list(Chapters{{0, 65'000, "Start"}, {65'000, 3'700'000, "A"}, {3'700'000, 0, "B"}}) ==
        "0:00 Start\n1:05 A\n1:01:40 B\n");
  CHECK(host::ffmpeg_metadata(Chapters{{0, 10, "gone"}, {10, 30, "a=b"}}, 15) ==
        ";FFMETADATA1\n[CHAPTER]\nTIMEBASE=1/1000\nSTART=0\nEND=15\ntitle=a\\=b\n");

  CHECK(host::chapter_frame("123", kRate) == 123);
  CHECK(host::chapter_frame("1:02", kRate) == 3100);
  CHECK(host::chapter_frame("1:00:01", kRate) == 180'050);
  for (const char* wrong : {"", "x", "1:60", "1:", ":1", "1:2:3:4", "-1"}) {
    CHECK_FALSE(host::chapter_frame(wrong, kRate).has_value());
  }
}

TEST_CASE("Chapters are marked while a movie is recorded, and winding back takes them away", "[host][movie][chapters]") {
  auto s = make_session();
  CHECK_FALSE(s.mark_chapter().has_value());
  s.start_recording("tester");
  play(s, 20);
  CHECK(s.mark_chapter() == "Chapter 1");
  const auto state = host::write_savestate(s);
  play(s, 20);
  CHECK(s.mark_chapter() == "Chapter 2");
  play(s, 5);
  const auto kept = host::Movie::from_bytes(s.movie()->movie().to_bytes());
  CHECK(kept.chapters == std::vector<host::Chapter>{{20, "Chapter 1"}, {40, "Chapter 2"}});

  host::read_savestate(s, state);
  play(s, 5);
  CHECK(s.movie()->movie().chapters == std::vector<host::Chapter>{{20, "Chapter 1"}});

  auto playing = make_session();
  playing.start_playback(kept, {});
  play(playing, 3);
  CHECK_FALSE(playing.mark_chapter().has_value());
}
