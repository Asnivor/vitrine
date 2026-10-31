// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The .ay reader and writer, the player's memory, and the AY music core on small songs assembled
// here: one that counts its interrupts into memory and plays a tone, a second song, and a CPC one.

#include "cores/jukebox/ay_file.h"
#include "cores/jukebox/jukebox.h"
#include "cores/jukebox/tracker.h"
#include "common/hash.h"
#include "emu/services.h"
#include "emu/state_archive.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

using namespace vitrine;
namespace ay = vitrine::cores::ay;

namespace {

// INIT at &8000: mixer (reg 7) = &3E (tone A only), volume A (reg 8) = 15.
// INTERRUPT at &8100: INC (&9000), then tone A's fine period (reg 0) = that count.
// Song 2's INIT at &8200: (&9001) = &55, then the same INIT.
std::vector<std::uint8_t> code() {
  std::vector<std::uint8_t> c(0x300, 0);
  const std::vector<std::uint8_t> init = {0x01, 0xFD, 0xFF, 0x3E, 0x07, 0xED, 0x79, 0x06, 0xBF, 0x3E, 0x3E,
                                          0xED, 0x79, 0x06, 0xFF, 0x3E, 0x08, 0xED, 0x79, 0x06, 0xBF, 0x3E,
                                          0x0F, 0xED, 0x79, 0xC9};
  const std::vector<std::uint8_t> interrupt = {0x21, 0x00, 0x90, 0x34, 0x01, 0xFD, 0xFF, 0xAF, 0xED,
                                               0x79, 0x06, 0xBF, 0x7E, 0xED, 0x79, 0xC9};
  const std::vector<std::uint8_t> init2 = {0x3E, 0x55, 0x32, 0x01, 0x90, 0xC3, 0x00, 0x80};
  std::copy(init.begin(), init.end(), c.begin());
  std::copy(interrupt.begin(), interrupt.end(), c.begin() + 0x100);
  std::copy(init2.begin(), init2.end(), c.begin() + 0x200);
  return c;
}

ay::File two_songs() {
  ay::File f;
  f.author = "Vitrine";
  f.misc = "A test";
  ay::Song a;
  a.name = "Counter";
  a.length_frames = 500;
  a.fade_frames = 50;
  a.stack = 0xF000;
  a.init = 0x8000;
  a.interrupt = 0x8100;
  a.blocks.push_back({0x8000, code()});
  ay::Song b = a;
  b.name = "Marker";
  b.init = 0x8200;
  f.songs = {a, b};
  return f;
}

std::vector<std::uint8_t> bytes_of(const ay::File& f) {
  std::string error;
  auto out = ay::write(f, &error);
  INFO(error);
  REQUIRE(out.has_value());
  return *out;
}

std::unique_ptr<host::Session> player(const std::string& system = "Auto") {
  const auto& f = cores::jukebox_factory();
  emu::SettingsValues sync(f.sync_schema());
  sync.set("system", system);
  return std::make_unique<host::Session>(f, sync, emu::SettingsValues(f.settings_schema()));
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

std::uint8_t peek(host::Session& s, std::uint16_t a) {
  return static_cast<std::uint8_t>(s.core().service<emu::MemoryDomains>()->find("RAM")->peek(a));
}

} // namespace

TEST_CASE("AY files: what is written reads back the same", "[jukebox][ayfile]") {
  const auto f = two_songs();
  const auto bytes = bytes_of(f);
  CHECK(std::string(bytes.begin(), bytes.begin() + 8) == "ZXAYEMUL");
  const auto g = ay::parse(bytes);
  REQUIRE(g.has_value());
  CHECK(g->author == "Vitrine");
  CHECK(g->misc == "A test");
  REQUIRE(g->songs.size() == 2);
  for (std::size_t i = 0; i < 2; ++i) {
    CHECK(g->songs[i].name == f.songs[i].name);
    CHECK(g->songs[i].length_frames == 500);
    CHECK(g->songs[i].fade_frames == 50);
    CHECK(g->songs[i].stack == 0xF000);
    CHECK(g->songs[i].init == f.songs[i].init);
    CHECK(g->songs[i].interrupt == 0x8100);
    REQUIRE(g->songs[i].blocks.size() == 1);
    CHECK(g->songs[i].blocks[0].address == 0x8000);
    CHECK(g->songs[i].blocks[0].data == code());
  }
  // the block both songs use is in the file once
  CHECK(bytes.size() < 0x300 + 200);
}

TEST_CASE("AY files: damaged files are refused or trimmed, as aylet does", "[jukebox][ayfile]") {
  std::string error;
  CHECK_FALSE(ay::parse(std::vector<std::uint8_t>(40, 0), &error).has_value());
  CHECK(error.find("ZXAYEMUL") != std::string::npos);

  // a block too big to go before the tables goes last; the file is cut short in it
  auto f = two_songs();
  f.songs[0].blocks = {{0x4000, std::vector<std::uint8_t>(33000, 7)}};
  f.songs[1].blocks = f.songs[0].blocks;
  auto bytes = bytes_of(f);
  bytes.resize(bytes.size() - 0x100);
  const auto g = ay::parse(bytes);
  REQUIRE(g.has_value());
  REQUIRE(g->songs[0].blocks.size() == 1);
  CHECK(g->songs[0].blocks[0].data.size() < 33000);
  CHECK(g->songs[0].blocks[0].data.size() > 32000);
}

TEST_CASE("AY files: 48K of blocks lays out, and too much is refused", "[jukebox][ayfile]") {
  // a ripped 48K: memory in blocks on both sides of the tables
  ay::File f = two_songs();
  f.songs[0].blocks = {{0x0100, std::vector<std::uint8_t>(200, 3)},
                       {0x4000, std::vector<std::uint8_t>(0x1B00, 1)},
                       {0x6000, std::vector<std::uint8_t>(0x6000, 2)},
                       {0xC000, std::vector<std::uint8_t>(0x4000, 4)}};
  f.songs[1].blocks = f.songs[0].blocks;
  const auto bytes = bytes_of(f);
  const auto g = ay::parse(bytes);
  REQUIRE(g.has_value());
  for (const auto& s : g->songs) {
    REQUIRE(s.blocks.size() == 4);
    for (std::size_t i = 0; i < 4; ++i) {
      CHECK(s.blocks[i].address == f.songs[0].blocks[i].address);
      CHECK(s.blocks[i].data == f.songs[0].blocks[i].data);
    }
  }
  CHECK(bytes.size() < 0x1B00 + 0x6000 + 0x4000 + 400);  // shared, not written twice

  ay::File too_big = two_songs();
  too_big.songs.resize(1);
  for (const int a : {0x4000, 0x6000, 0x8000, 0xA000}) {  // 120K: more than the pointers reach
    too_big.songs[0].blocks.push_back(
        {static_cast<std::uint16_t>(a), std::vector<std::uint8_t>(30000, static_cast<std::uint8_t>(a >> 8))});
  }
  std::string error;
  CHECK_FALSE(ay::write(too_big, &error).has_value());
  CHECK(error.find("32K") != std::string::npos);
}

TEST_CASE("AY files: songs that differ in a few places share the rest of their memory", "[jukebox][ayfile]") {
  // four tunes of one game, each 40K of memory taken at another moment: alike but for a few bytes each, 160K
  // in all, which only fits when the pages they hold alike are written once
  ay::File f = two_songs();
  f.songs.resize(4, f.songs[0]);
  std::vector<std::uint8_t> base(40000);
  for (std::size_t i = 0; i < base.size(); ++i) {
    base[i] = static_cast<std::uint8_t>(i * 7 + (i >> 8));
  }
  for (std::size_t s = 0; s < 4; ++s) {
    auto mem = base;
    mem[100 + s * 9000] ^= 0xFF;   // a variable or two set differently
    mem[39000 - s * 50] ^= 0x55;
    f.songs[s].init = 0;          // (each still starts at its first block)
    f.songs[s].blocks = {{0x4000, mem}};
  }
  const auto bytes = bytes_of(f);
  const auto g = ay::parse(bytes);
  REQUIRE(g.has_value());
  CHECK(bytes.size() < 48000);
  for (std::size_t s = 0; s < 4; ++s) {
    INFO(s);
    std::vector<std::uint8_t> want(0x10000), got(0x10000);
    ay::prepare_memory(f.songs[s], want);
    ay::prepare_memory(g->songs[s], got);
    CHECK(want == got);
  }
}

TEST_CASE("AY files: the player's memory and start-up stub", "[jukebox][ayfile]") {
  std::vector<std::uint8_t> mem(0x10000, 0xAA);
  const auto f = two_songs();
  ay::prepare_memory(f.songs[0], mem);
  // DI; CALL &8000; IM 1; EI; HALT; CALL &8100; JR loop
  const std::vector<std::uint8_t> stub = {0xF3, 0xCD, 0x00, 0x80, 0xED, 0x56, 0xFB, 0x76, 0xCD, 0x00, 0x81, 0x18, 0xF7};
  CHECK(std::vector<std::uint8_t>(mem.begin(), mem.begin() + 13) == stub);
  CHECK(mem[0x38] == 0xFB);
  CHECK(mem[0x80] == 0xC9);
  CHECK(mem[0x1000] == 0xFF);
  CHECK(mem[0x5000] == 0x00);
  CHECK(mem[0x8000] == 0x01);

  ay::Song no_interrupt = f.songs[0];
  no_interrupt.interrupt = 0;
  no_interrupt.init = 0;  // the first block's address
  ay::prepare_memory(no_interrupt, mem);
  const std::vector<std::uint8_t> stub2 = {0xF3, 0xCD, 0x00, 0x80, 0xED, 0x5E, 0xFB, 0x76, 0x18, 0xFA};
  CHECK(std::vector<std::uint8_t>(mem.begin(), mem.begin() + 10) == stub2);
}

TEST_CASE("AY music: a song runs INIT once and INTERRUPT every frame, and sounds", "[jukebox]") {
  auto s = player();
  s->insert_media(0, bytes_of(two_songs()), "test.ay");
  run(*s, 50);
  const int count = peek(*s, 0x9000);
  CHECK(count >= 48);
  CHECK(count <= 50);
  CHECK(peek(*s, 0x9001) == 0);  // song 1 doesn't set the marker
  // a tone on channel A: the samples move
  const auto audio = s->core().audio().samples;
  REQUIRE(!audio.empty());
  const auto [lo, hi] = std::minmax_element(audio.begin(), audio.end());
  CHECK(*hi - *lo > 1000);
}

TEST_CASE("AY music: songs are the slot's positions, and Next Track moves on", "[jukebox]") {
  auto s = player();
  s->insert_media(0, bytes_of(two_songs()), "test.ay");
  run(*s, 5);
  s->seek_media(0, 1);
  run(*s, 5);
  CHECK(peek(*s, 0x9001) == 0x55);
  CHECK(peek(*s, 0x9000) <= 5);  // the count started again with the song

  auto t = player();
  t->insert_media(0, bytes_of(two_songs()), "test.ay");
  run(*t, 5);
  auto next = t->make_input();
  const auto& buttons = t->controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == "Next Track") {
      next.set_pressed(i, true);
    }
  }
  run(*t, 3, &next);  // held: one step only
  run(*t, 2);
  CHECK(peek(*t, 0x9001) == 0x55);
}

TEST_CASE("AY music: a CPC song is found by its ports and runs on the CPC's clock", "[jukebox]") {
  ay::File f = two_songs();
  // INIT: LD BC,&F407 : OUT (C),C (data 7 on port A) : LD BC,&F6C0 : OUT (C),C (select) : RET
  std::vector<std::uint8_t> cpc(0x300, 0);
  const std::vector<std::uint8_t> init = {0x01, 0x07, 0xF4, 0xED, 0x49, 0x01, 0xC0, 0xF6, 0xED, 0x49, 0xC9};
  std::copy(init.begin(), init.end(), cpc.begin());
  cpc[0x100] = 0xC9;  // INTERRUPT: RET
  f.songs.resize(1);
  f.songs[0].blocks = {{0x8000, cpc}};
  auto s = player();
  s->insert_media(0, bytes_of(f), "cpc.ay");
  const auto idle = s->make_input();
  s->run_frame(idle);
  CHECK(s->run_frame(idle).cycles == 80'000);

  auto spectrum = player();
  spectrum->insert_media(0, bytes_of(two_songs()), "test.ay");
  run(*spectrum, 2);
  CHECK(spectrum->run_frame(idle).cycles == 69'888);
}

TEST_CASE("AY music: a state reloaded plays on the same", "[jukebox][determinism]") {
  auto s = player();
  const auto bytes = bytes_of(two_songs());
  s->insert_media(0, bytes, "test.ay");
  run(*s, 30);
  const auto state = s->save_state();
  auto hash_run = [&] {
    std::uint64_t h = 0;
    const auto idle = s->make_input();
    for (int i = 0; i < 40; ++i) {
      s->run_frame(idle);
      const auto a = s->core().audio().samples;
      h ^= fnv1a64(std::as_bytes(a)) + static_cast<std::uint64_t>(i);
    }
    return h;
  };
  const auto first = hash_run();
  s->load_state(state);
  CHECK(hash_run() == first);
}

// Project AY's archive (about 1,200 files), kept local in tests/data/local/ay; hidden, as it takes
// minutes (vitrine_tests "[.jukebox-archive]"). Every file parses, its
// first song plays 5 seconds without trouble, and nearly all make a sound by then. A file that
// doesn't is listed; a few are known to start with silence or need the full archive's companions.
TEST_CASE("AY music: Project AY's files parse and play", "[.jukebox-archive][local]") {
  const auto root = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/ay";
  if (!std::filesystem::exists(root)) {
    SKIP("Project AY's files are not in tests/data/local/ay");
  }
  int files = 0, silent = 0, refused = 0, spectrum = 0, cpc = 0;
  std::string quiet;
  for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
    if (!e.is_regular_file()) {
      continue;
    }
    std::ifstream in(e.path(), std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ++files;
    if (!ay::parse(bytes).has_value()) {
      ++refused;
      quiet += "  refused: " + e.path().filename().string() + "\n";
      continue;
    }
    auto s = player();
    s->insert_media(0, bytes, e.path().filename().string());
    const auto idle = s->make_input();
    int peak = 0;
    std::uint64_t cycles = 0;
    for (int i = 0; i < 250; ++i) {
      cycles = s->run_frame(idle).cycles;
      for (const auto v : s->core().audio().samples) {
        peak = std::max(peak, std::abs(static_cast<int>(v)));
      }
    }
    (cycles == 80'000 ? cpc : spectrum) += 1;
    if (peak < 500) {
      ++silent;
      quiet += "  silent: " + e.path().filename().string() + "\n";
    }
  }
  INFO(files << " files, " << spectrum << " Spectrum, " << cpc << " CPC, " << refused << " refused, " << silent
             << " silent after 5 s\n"
             << quiet);
  CHECK(files > 1000);
  CHECK(refused == 0);
  CHECK(silent * 50 < files);  // under 2%
  CHECK(cpc > 50);
  WARN(files << " files, " << spectrum << " Spectrum, " << cpc << " CPC, " << silent << " silent after 5 s");
}

TEST_CASE("AY music: a channel's level and mute change what is heard, not the chip", "[jukebox]") {
  auto loudness = [](int gain_a, bool mute_a) {
    const auto& f = cores::jukebox_factory();
    emu::SettingsValues settings(f.settings_schema());
    settings.set("gain_a", static_cast<std::int64_t>(gain_a));
    settings.set("mute_a", mute_a);
    host::Session s(f, emu::SettingsValues(f.sync_schema()), settings);
    s.insert_media(0, bytes_of(two_songs()), "test.ay");
    int peak = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 30; ++i) {
      s.run_frame(idle);
      for (const auto v : s.core().audio().samples) {
        peak = std::max(peak, std::abs(static_cast<int>(v)));
      }
    }
    return std::make_pair(peak, static_cast<int>(s.core().service<emu::MemoryDomains>()->find("AY registers")->peek(8)));
  };
  const auto full = loudness(100, false), half = loudness(50, false), muted = loudness(100, true);
  CHECK(full.first > 1000);
  CHECK(half.first < full.first * 3 / 4);
  CHECK(half.first > full.first / 4);
  CHECK(muted.first < 50);
  CHECK(muted.second == full.second);  // the chip played the same: volume A is 15 either way
}

// The tracker players (PT3, PT2, STC) against ZXTune's own register dumps of four modules (its regression files,
// kept local in tests/data/local/pt3: <module>.pt3 and <module>.pt3.debugay). A dump line is a frame:
// each register's new value as two hex digits, or spaces if unchanged; "=" when none changed. R13 is
// listed only when written (which restarts the envelope).
TEST_CASE("AY music: the tracker players play as ZXTune does", "[jukebox][pt3][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/pt3";
  int files = 0;
  for (const char* name : {"hypergy.pt3", ";-).pt3", "13.pt2", "Agent-X_-_Film_Music_002.stc"}) {
    const auto module_path = dir / name;
    auto dump_path = module_path;
    dump_path += ".debugay";
    if (!std::filesystem::exists(module_path) || !std::filesystem::exists(dump_path)) {
      continue;
    }
    ++files;
    std::ifstream in(module_path, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto module = ay::parse_tracker_module(bytes, module_path.extension().string());
    REQUIRE(module != nullptr);
    auto player_ptr = module->player();
    auto& player = *player_ptr;
    std::ifstream dump(dump_path);
    std::string line;
    std::getline(dump, line);  // the header
    std::array<int, 14> want{};
    int frames = 0, wrong = 0, first_wrong = -1;
    std::string first_detail;
    while (std::getline(dump, line)) {
      if (!line.empty() && line.back() == '\r') {
        line.pop_back();
      }
      bool env_written = false;
      if (line != "=") {
        for (std::size_t r = 0; r < 14 && r * 2 + 1 < line.size(); ++r) {
          const auto hex = line.substr(r * 2, 2);
          if (hex != "  ") {
            want[r] = std::stoi(hex, nullptr, 16);
            env_written = env_written || r == 13;
          }
        }
      }
      const auto got = player.next_frame();
      bool same = got.write_envelope_shape == env_written;
      for (std::size_t r = 0; r < 13; ++r) {
        same = same && got.registers[r] == want[r];
      }
      same = same && (!env_written || got.registers[13] == want[13]);
      if (!same) {
        ++wrong;
        if (first_wrong < 0) {
          first_wrong = frames;
          for (std::size_t r = 0; r < 14; ++r) {
            first_detail += "R" + std::to_string(r) + " " + std::to_string(got.registers[r]) + "/" + std::to_string(want[r]) + "  ";
          }
        }
      }
      ++frames;
    }
    INFO(name << ": " << wrong << " of " << frames << " frames differ; first at " << first_wrong << ": " << first_detail);
    CHECK(frames > 100);
    CHECK(wrong == 0);
  }
  if (files == 0) {
    SKIP("ZXTune's PT3 regression files are not in tests/data/local/pt3");
  }
}

// A TurboSound module: two PT3 modules (local ones), then the 16-byte footer. It reads as one module whose player
// gives both AYs' registers each frame, the first module's on the first chip, the second's on the second: each the
// same as that module played alone. In the jukebox both chips sound, so the file is louder than its first module.
TEST_CASE("AY music: a TurboSound module plays on two AYs", "[jukebox][pt3][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/pt3";
  const auto read = [](const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  };
  const auto a = read(dir / "hypergy.pt3"), b = read(dir / ";-).pt3");
  if (a.empty() || b.empty()) {
    SKIP("the PT3 modules are local only");
  }
  std::vector<std::uint8_t> ts = a;
  ts.insert(ts.end(), b.begin(), b.end());
  const auto put = [&](const char* id, std::size_t size) {
    ts.insert(ts.end(), id, id + 4);
    ts.push_back(static_cast<std::uint8_t>(size & 0xFF));
    ts.push_back(static_cast<std::uint8_t>(size >> 8));
  };
  put("PT3!", a.size());
  put("PT3!", b.size());
  ts.insert(ts.end(), {'0', '2', 'T', 'S'});
  const auto module = ay::parse_tracker_module(ts, ".pt3");
  REQUIRE(module != nullptr);
  CHECK(module->turbosound);
  const auto alone_a = ay::parse_tracker_module(a, ".pt3"), alone_b = ay::parse_tracker_module(b, ".pt3");
  auto both = module->player();
  auto pa = alone_a->player(), pb = alone_b->player();
  bool same = true;
  for (int i = 0; i < 500 && same; ++i) {
    const auto f = both->next_frame(), fa = pa->next_frame(), fb = pb->next_frame();
    same = f.second && f.registers == fa.registers && f.registers2 == fb.registers;
  }
  CHECK(same);
  // in the jukebox: louder with the second chip
  const auto energy = [](const std::vector<std::uint8_t>& file) {
    auto s = player();
    s->insert_media(0, file, "module.pt3");
    long total = 0;
    const auto idle = s->make_input();
    for (int i = 0; i < 200; ++i) {
      s->run_frame(idle);
      for (const auto v : s->core().audio().samples) {
        total += std::abs(v);
      }
    }
    return total;
  };
  const auto one = energy(a), two = energy(ts);
  INFO("one module " << one << ", TurboSound " << two);
  CHECK(two > one * 11 / 10);
}
