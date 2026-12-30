// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

// A ROM-saved block: flag, payload, XOR checksum.
std::vector<std::uint8_t> rom_block(std::uint8_t flag, const std::vector<std::uint8_t>& payload) {
  std::vector<std::uint8_t> b{flag};
  b.insert(b.end(), payload.begin(), payload.end());
  std::uint8_t x = 0;
  for (const auto v : b) {
    x ^= v;
  }
  b.push_back(x);
  return b;
}

std::vector<std::uint8_t> make_tap(const std::vector<std::vector<std::uint8_t>>& blocks) {
  std::vector<std::uint8_t> tap;
  for (const auto& b : blocks) {
    tap.push_back(static_cast<std::uint8_t>(b.size()));
    tap.push_back(static_cast<std::uint8_t>(b.size() >> 8));
    tap.insert(tap.end(), b.begin(), b.end());
  }
  return tap;
}

std::vector<std::uint8_t> tzx_header() { return {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1A, 1, 20}; }

void put16(std::vector<std::uint8_t>& v, int x) {
  v.push_back(static_cast<std::uint8_t>(x));
  v.push_back(static_cast<std::uint8_t>(x >> 8));
}

void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
  put16(v, static_cast<int>(x & 0xFFFF));
  put16(v, static_cast<int>(x >> 16));
}

// A machine whose only job is a cycle counter.
class FakeHost final : public TapeHost {
public:
  std::int64_t cycles = 0;
  int stops = 0;
  [[nodiscard]] std::int64_t total_cycles() const override { return cycles; }
  void notify_stopped_auto() override { ++stops; }
};

// Plays the tape through a deck, sampling the EAR line every 16 cycles like a loader polling the
// port, and decodes ROM-format bytes from the edge timings: a pilot, two syncs, then two equal
// half-periods per bit (855 for 0, 1710 for 1).
std::vector<std::vector<std::uint8_t>> load_like_the_rom(TapeDeck& deck, FakeHost& host, std::int64_t max_cycles) {
  std::vector<std::vector<std::uint8_t>> out;
  std::vector<int> halves;
  bool last = deck.ear_bit(host.cycles);
  std::int64_t last_edge = host.cycles;
  auto flush = [&] {
    // find the sync (a half period under 1000 after pilot pulses), then bits
    std::size_t i = 0;
    while (i < halves.size() && halves[i] > 1500) {
      ++i;
    }
    i += 2;  // two sync pulses
    std::vector<std::uint8_t> bytes;
    int bitn = 0;
    std::uint8_t cur = 0;
    for (; i + 1 < halves.size(); i += 2) {
      const int h = halves[i];
      if (h > 2500) {
        break;
      }
      cur = static_cast<std::uint8_t>((cur << 1) | (h > 1280 ? 1 : 0));
      if (++bitn == 8) {
        bytes.push_back(cur);
        bitn = 0;
        cur = 0;
      }
    }
    if (!bytes.empty()) {
      out.push_back(bytes);
    }
    halves.clear();
  };
  while (host.cycles < max_cycles && deck.playing()) {
    host.cycles += 16;
    const bool now = deck.ear_bit(host.cycles);
    if (now != last) {
      const int h = static_cast<int>(host.cycles - last_edge);
      last_edge = host.cycles;
      last = now;
      if (h > 100000) {
        flush();  // a pause: the block is over
      } else {
        halves.push_back(h);
      }
    }
  }
  flush();
  return out;
}

} // namespace

TEST_CASE("TAP blocks become ROM-timed pulses", "[tape]") {
  const auto header = rom_block(0x00, {0x03, 'h', 'e', 'l', 'l', 'o', ' ', ' ', ' ', ' ', ' ', 0x10, 0x00, 0x00, 0x80, 0x00, 0x80});
  const auto data = rom_block(0xFF, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16});
  const auto blocks = read_tap(make_tap({header, data}));
  REQUIRE(blocks.size() == 2);
  // pilot, 2 syncs, 16 pulses per byte, then the pause (2)
  CHECK(blocks[0].periods.size() == 8063 + 2 + header.size() * 16 + 2);
  CHECK(blocks[1].periods.size() == 3223 + 2 + data.size() * 16 + 2);
  CHECK(blocks[0].periods[0] == 2168);
  CHECK(blocks[0].periods[8063] == 667);
  CHECK(blocks[0].periods[8064] == 735);
  CHECK(blocks[1].data == data);
}

TEST_CASE("A TZX standard block matches the TAP encoding", "[tape]") {
  const auto data = rom_block(0xFF, {0xAA, 0x55, 0x00, 0xFF});
  auto tzx = tzx_header();
  tzx.push_back(0x10);
  put16(tzx, 1000);
  put16(tzx, static_cast<int>(data.size()));
  tzx.insert(tzx.end(), data.begin(), data.end());
  const auto from_tzx = read_tzx(tzx);
  const auto from_tap = read_tap(make_tap({data}));
  REQUIRE(from_tzx.size() == 2);  // the block plus the closing pause
  // Same pilot, sync and data pulses (the pause is encoded differently).
  const std::size_t body = 3223 + 2 + data.size() * 16;
  REQUIRE(from_tzx[0].periods.size() >= body);
  CHECK(std::equal(from_tap[0].periods.begin(), from_tap[0].periods.begin() + static_cast<std::ptrdiff_t>(body),
                   from_tzx[0].periods.begin()));
  CHECK(from_tzx[0].block_id == 0x10);
  CHECK(from_tzx.back().type == TapeBlockType::PauseOrStop);
}

TEST_CASE("TZX loops and jumps are expanded into a linear tape", "[tape]") {
  auto tzx = tzx_header();
  // loop 3 { pure tone 10 x 500 } ; jump +2 (skips the next) ; tone 7 x 600 ; tone 5 x 700
  tzx.push_back(0x24);
  put16(tzx, 3);
  tzx.push_back(0x12);
  put16(tzx, 500);
  put16(tzx, 10);
  tzx.push_back(0x25);
  tzx.push_back(0x23);
  put16(tzx, 2);
  tzx.push_back(0x12);
  put16(tzx, 600);
  put16(tzx, 7);
  tzx.push_back(0x12);
  put16(tzx, 700);
  put16(tzx, 5);
  const auto blocks = read_tzx(tzx);
  std::vector<int> tones;
  for (const auto& b : blocks) {
    if (b.type == TapeBlockType::PureTone) {
      tones.push_back(b.periods.front());
    }
  }
  CHECK(tones == std::vector<int>{500, 500, 500, 700});
}

TEST_CASE("TZX generalized data block emits its symbols", "[tape]") {
  auto tzx = tzx_header();
  // pilot: 1 symbol (one 1000-pulse) x 4; data: 2 symbols (0: 2x300, 1: 2x600), 8 symbols from 0xA5
  std::vector<std::uint8_t> body;
  put16(body, 0);         // pause
  put32(body, 1);         // TOTP
  body.push_back(1);      // NPP
  body.push_back(1);      // ASP
  put32(body, 8);         // TOTD
  body.push_back(2);      // NPD
  body.push_back(2);      // ASD
  body.push_back(0);      // pilot symdef: flags
  put16(body, 1000);
  body.push_back(0);      // PRLE: symbol 0
  put16(body, 4);         // x4
  body.push_back(0);      // data symdef 0
  put16(body, 300);
  put16(body, 300);
  body.push_back(0);      // data symdef 1
  put16(body, 600);
  put16(body, 600);
  body.push_back(0xA5);   // the data stream
  tzx.push_back(0x19);
  put32(tzx, static_cast<std::uint32_t>(body.size()));
  tzx.insert(tzx.end(), body.begin(), body.end());
  const auto blocks = read_tzx(tzx);
  REQUIRE(blocks.size() == 2);
  // 0xA5 = 1010 0101
  const std::vector<int> want{1000, 1000, 1000, 1000, 600, 600, 300, 300, 600, 600, 300, 300,
                              300,  300,  600,  600,  300, 300, 600, 600};
  CHECK(blocks[0].periods == want);
}

TEST_CASE("The deck plays a tape back to the bytes it holds", "[tape]") {
  const auto header = rom_block(0x00, {0x03, 'v', 'i', 't', 'r', 'i', 'n', 'e', ' ', ' ', ' ', 0x04, 0x00, 0x00, 0x80, 0x00, 0x80});
  const auto data = rom_block(0xFF, {0xDE, 0xAD, 0xBE, 0xEF});
  FakeHost host;
  TapeDeck deck(host, 1.0);
  deck.load(read_tap(make_tap({header, data})));
  deck.play();
  const auto got = load_like_the_rom(deck, host, 3'500'000LL * 30);
  REQUIRE(got.size() == 2);
  CHECK(got[0] == header);
  CHECK(got[1] == data);
  // Played to the end, the deck rewinds and stops.
  CHECK_FALSE(deck.playing());
  CHECK(deck.current_block() == 0);
}

TEST_CASE("A deck resumes from where its motor stopped", "[tape]") {
  const auto data = rom_block(0xFF, {1, 2, 3});
  FakeHost host;
  TapeDeck deck(host, 1.0);
  deck.load(read_tap(make_tap({data})));
  deck.play();
  host.cycles += 2168 * 1000;
  deck.ear_bit(host.cycles);
  const int pos = deck.position();
  CHECK(pos > 900);
  deck.stop(false);
  host.cycles += 1'000'000;  // the motor is off: time passes, the tape doesn't move
  deck.play();
  CHECK(deck.position() == pos);
}

TEST_CASE("A deck state round-trips", "[tape]") {
  const auto data = rom_block(0xFF, {9, 8, 7});
  FakeHost host;
  TapeDeck deck(host, 1.0);
  deck.load(read_tap(make_tap({data})));
  deck.play();
  host.cycles += 123456;
  deck.ear_bit(host.cycles);
  std::vector<std::byte> state;
  auto w = vitrine::emu::StateArchive::writer(state);
  deck.sync_state(w);
  TapeDeck other(host, 1.0);
  other.load(read_tap(make_tap({data})));
  auto r = vitrine::emu::StateArchive::reader(state);
  other.sync_state(r);
  CHECK(other.playing());
  CHECK(other.position() == deck.position());
  host.cycles += 50000;
  CHECK(other.ear_bit(host.cycles) == deck.ear_bit(host.cycles));
  CHECK(other.position() == deck.position());
}

TEST_CASE("CSW v2 reads every pulse when long pulses make the stream longer than the count", "[tape]") {
  // A pulse over 255 samples is five bytes (zero, then its length): TOSEC's Acorn Atom CSWs have silences, and
  // sizing the stream by the pulse count failed to inflate them (Z-RLE) or cut them short (RLE).
  const std::vector<int> pulses{10, 20, 10000, 18, 9, 70000, 9, 18};
  std::vector<std::uint8_t> rle;
  for (const int p : pulses) {
    if (p < 256) {
      rle.push_back(static_cast<std::uint8_t>(p));
    } else {
      rle.push_back(0);
      put32(rle, static_cast<std::uint32_t>(p));
    }
  }
  for (const int compression : {1, 2}) {
    std::vector<std::uint8_t> csw{'C', 'o', 'm', 'p', 'r', 'e', 's', 's', 'e', 'd', ' ', 'S', 'q', 'u', 'a', 'r', 'e',
                                  ' ', 'W', 'a', 'v', 'e', 0x1A, 2, 1};
    put32(csw, 44100);
    put32(csw, static_cast<std::uint32_t>(pulses.size()));
    csw.push_back(static_cast<std::uint8_t>(compression));
    csw.push_back(0);  // flags
    csw.push_back(0);  // header extension length
    csw.resize(0x34, 0);  // the encoding application's name
    const auto stream = compression == 1 ? rle : *vitrine::zlib_deflate(rle);
    csw.insert(csw.end(), stream.begin(), stream.end());
    INFO("compression " << compression);
    const auto c = read_csw(csw);
    REQUIRE(c.size() == 1);
    REQUIRE(c[0].periods.size() == pulses.size() + 1);  // (and the closing period)
    // exact: from the running total of samples at 3.5 MHz T-states
    std::int64_t total = 0;
    std::int64_t emitted = 0;
    for (std::size_t i = 0; i < pulses.size(); ++i) {
      total += pulses[i];
      const std::int64_t at = total * 3'500'000 / 44100;
      CHECK(c[0].periods[i] == at - emitted);
      emitted = at;
    }
  }
}

TEST_CASE("CSW v1 and a WAV of the same signal decode to the same pulses", "[tape]") {
  // 44.1 kHz; pulses of 10, 20, 10, 40 samples.
  const std::vector<int> pulses{10, 20, 10, 40, 20, 20, 10, 30};
  std::vector<std::uint8_t> csw{'C', 'o', 'm', 'p', 'r', 'e', 's', 's', 'e', 'd', ' ', 'S', 'q', 'u', 'a', 'r', 'e', ' ', 'W', 'a', 'v', 'e', 0x1A, 1, 1};
  put16(csw, 44100);
  csw.push_back(1);  // RLE
  csw.push_back(0);  // flags
  csw.insert(csw.end(), {0, 0, 0});
  for (const int p : pulses) {
    csw.push_back(static_cast<std::uint8_t>(p));
  }
  const auto c = read_csw(csw);
  REQUIRE(c.size() == 1);
  REQUIRE(c[0].periods.size() == pulses.size() + 1);
  CHECK(c[0].periods[0] == 10 * 3'500'000 / 44100); // 793, as a WAV's

  // The same pulses as a 16-bit mono WAV (with leading silence-free square wave).
  std::vector<std::uint8_t> wav{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
  put32(wav, 16);
  put16(wav, 1);
  put16(wav, 1);
  put32(wav, 44100);
  put32(wav, 44100 * 2);
  put16(wav, 2);
  put16(wav, 16);
  std::vector<std::int16_t> samples;
  bool high = false;
  for (int rep = 0; rep < 50; ++rep) {
    for (const int p : pulses) {
      high = !high;
      samples.insert(samples.end(), static_cast<std::size_t>(p), static_cast<std::int16_t>(high ? 20000 : -20000));
    }
  }
  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  put32(wav, static_cast<std::uint32_t>(samples.size() * 2));
  for (const auto s : samples) {
    put16(wav, s);
  }
  const auto w = read_wav(wav);
  REQUIRE(w.size() == 1);
  // After the trackers settle, every pulse is one of the lengths in T-states (within a sample), and
  // any run of eight is the whole pattern.
  const double sample = 3'500'000.0 / 44100.0;
  const auto& per = w[0].periods;
  REQUIRE(per.size() > 300);
  for (std::size_t i = 100; i < 300; ++i) {
    const double n = per[i] / sample;
    CHECK(std::abs(n - std::round(n / 10) * 10) < 1.01);
    double run = 0;
    for (std::size_t k = 0; k < pulses.size(); ++k) {
      run += per[i + k];
    }
    CHECK(std::abs(run / sample - 160) < 1.01);
  }
}

TEST_CASE("WAV: a stereo tape with something else on the second track", "[tape]") {
  const auto recording = [](int channels, const auto& right) {
    constexpr int kRate = 11025;
    constexpr std::size_t kSamples = 20000;
    std::vector<std::uint8_t> wav{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    put32(wav, 16);
    put16(wav, 1);
    put16(wav, channels);
    put32(wav, kRate);
    put32(wav, kRate * static_cast<std::uint32_t>(channels));
    put16(wav, channels);
    put16(wav, 8);
    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    put32(wav, static_cast<std::uint32_t>(kSamples * static_cast<std::size_t>(channels)));
    for (std::size_t at = 0; at < kSamples; ++at) {
      const int left = (at / 5) % 2 == 0 ? 50 : -50;
      wav.push_back(static_cast<std::uint8_t>(128 + left));
      if (channels == 2) {
        wav.push_back(static_cast<std::uint8_t>(128 + right(at, left)));
      }
    }
    return read_wav(wav).front().periods;
  };
  const auto same = [](std::size_t, int left) { return left; };
  const auto silent = [](std::size_t, int) { return 0; };
  const auto other = [](std::size_t at, int) { return (at / 17) % 2 == 0 ? 45 : -45; };
  const auto one_track = recording(1, same);
  CHECK(one_track.size() > 3900);
  CHECK(recording(2, same) == one_track);
  CHECK(recording(2, silent) == one_track);
  CHECK(recording(2, other) == one_track);
}

TEST_CASE("WAV: edges are placed between the samples", "[tape]") {
  constexpr int kRate = 22050;
  constexpr double kTone = 2350; // a half wave of 4.7 samples
  std::vector<std::uint8_t> wav{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
  put32(wav, 16);
  put16(wav, 1);
  put16(wav, 1);
  put32(wav, kRate);
  put32(wav, kRate);
  put16(wav, 1);
  put16(wav, 8);
  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  put32(wav, kRate);
  for (int at = 0; at < kRate; ++at) {
    wav.push_back(
        static_cast<std::uint8_t>(std::lround(128 + 100 * std::sin(2 * std::numbers::pi * kTone * at / kRate))));
  }
  const auto periods = read_wav(wav).front().periods;
  constexpr double kHalfWave = 3'500'000 / (2 * kTone);
  constexpr double kSample = 3'500'000.0 / kRate;
  REQUIRE(periods.size() > 4000);
  double worst = 0;
  for (std::size_t i = 100; i + 100 < periods.size(); ++i) {
    worst = std::max(worst, std::abs(periods[i] - kHalfWave));
  }
  CHECK(worst < 0.1 * kSample);
}

TEST_CASE("Real tapes in tests/data/local parse", "[tape][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/tapes";
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    SKIP("no local tapes");
  }
  int n = 0;
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    auto ext = e.path().extension().string();
    for (auto& ch : ext) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (ext != ".tzx" && ext != ".tap" && ext != ".pzx" && ext != ".csw" && ext != ".cdt") {
      continue;
    }
    std::ifstream in(e.path(), std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    INFO(e.path().string());
    std::vector<TapeBlock> blocks;
    CHECK_NOTHROW(blocks = read_tape(bytes));
    CHECK_FALSE(blocks.empty());
    ++n;
  }
  INFO(n << " tapes");
  CHECK(n >= 0);
}

TEST_CASE("The tape position moves through a long pause while the motor runs", "[tape]") {
  FakeHost host;
  TapeDeck deck(host, 1.0);
  TapeBlock tone;
  tone.periods.assign(10, 1000);  // 10,000 T-states of pulses
  TapeBlock pause;
  pause.periods = {3'500'000};  // one second of silence: a single period
  deck.load({tone, pause});
  CHECK(deck.length_tstates() == 3'510'000);
  CHECK(deck.elapsed_tstates() == 0);

  deck.play();
  // into the pause: the tone is done, then half a second of silence
  for (host.cycles = 0; host.cycles < 10'000 + 1'750'000; host.cycles += 100) {
    (void)deck.ear_bit(host.cycles);
  }
  const auto mid = deck.elapsed_tstates();
  CHECK(mid > 1'700'000);
  CHECK(mid <= 1'760'000);

  // no EAR activity in a pause, but the position still advances with the clock
  host.cycles += 500'000;
  CHECK(deck.elapsed_tstates() > mid + 400'000);

  // stopped: it stays put
  deck.stop(false);
  const auto stopped = deck.elapsed_tstates();
  host.cycles += 500'000;
  CHECK(deck.elapsed_tstates() == stopped);
}

TEST_CASE("Tape recording: a state saved during a recording finishes it as a recorded block", "[tape]") {
  FakeHost host;
  TapeDeck deck(host, 1.0);
  deck.record();
  bool level = false;
  const auto write = [&](int changes) {
    for (int i = 0; i < changes; ++i) {
      host.cycles += 855;
      level = !level;
      deck.record_level(level, host.cycles);
    }
  };
  write(50);
  std::vector<std::byte> state;
  {
    auto w = vitrine::emu::StateArchive::writer(state);
    deck.sync_state(w);
  }
  const auto saved_at = host.cycles;
  const bool saved_level = level;
  write(50);
  host.cycles += 2000;
  deck.stop();
  REQUIRE(deck.has_recordings());
  const auto first = deck.blocks()[0];

  // back to the state (after the recording was finished, as a reloaded game would be) and on the same way again
  host.cycles = saved_at;
  level = saved_level;
  {
    auto r = vitrine::emu::StateArchive::reader(state);
    deck.sync_state(r);
  }
  REQUIRE(deck.recording());
  write(50);
  host.cycles += 2000;
  deck.stop();
  REQUIRE(deck.blocks().size() == 1);
  CHECK(deck.blocks()[0].recorded);
  CHECK(deck.has_recordings());
  CHECK(deck.blocks()[0].type == first.type);
  CHECK(deck.blocks()[0].initial_level == first.initial_level);
  CHECK(deck.blocks()[0].periods == first.periods);
  CHECK(deck.blocks()[0].levels == first.levels);
}

TEST_CASE("Tape recording: what the machine writes becomes a block at the head, kept in states (decision 20)",
          "[tape]") {
  FakeHost host;
  TapeDeck deck(host, 1.0);
  deck.load(read_tape(make_tap({rom_block(0x00, std::vector<std::uint8_t>(17, 1))})));
  REQUIRE(deck.blocks().size() == 1);
  deck.set_current_block(0);
  // record at the start of the tape: the recording goes in before the program
  deck.record();
  REQUIRE(deck.recording());
  bool level = false;
  for (int i = 0; i < 100; ++i) {
    host.cycles += 855 + (i % 3) * 100;
    level = !level;
    deck.record_level(level, host.cycles);
  }
  host.cycles += 2000;
  deck.stop();
  CHECK_FALSE(deck.recording());
  REQUIRE(deck.blocks().size() == 2);
  CHECK(deck.blocks()[0].recorded);
  CHECK(deck.has_recordings());
  CHECK(deck.blocks()[0].periods.size() == 101);  // 100 changes and the last run, to the stop
  CHECK(deck.blocks()[0].periods[1] == 955);
  CHECK(deck.current_block() == 1);  // the head after the recording

  // a state keeps it; loading the state over the tape without it puts it back
  std::vector<std::byte> state;
  {
    auto w = vitrine::emu::StateArchive::writer(state);
    deck.sync_state(w);
  }
  const auto recorded = deck.blocks()[0].periods;
  deck.load(read_tape(make_tap({rom_block(0x00, std::vector<std::uint8_t>(17, 1))})));
  CHECK_FALSE(deck.has_recordings());
  {
    auto r = vitrine::emu::StateArchive::reader(state);
    deck.sync_state(r);
  }
  REQUIRE(deck.blocks().size() == 2);
  CHECK(deck.blocks()[0].recorded);
  CHECK(deck.blocks()[0].periods == recorded);

  // written out as a CSW, the signal reads back the same (to a sample at 44.1 kHz)
  const auto csw = write_csw(deck.blocks());
  REQUIRE(is_csw(csw));
  const auto back = tape_signal(read_csw(csw));
  const auto want = tape_signal(deck.blocks());
  REQUIRE(back.size() == want.size() + 1);  // (read_csw adds a closing tenth of a second)
  for (std::size_t i = 0; i < want.size(); ++i) {
    INFO(i);
    CHECK(back[i].level == want[i].level);
    // (a sample, and read_csw's whole 79 T-states a sample: 0.3% short on a long pause)
    CHECK(std::abs(back[i].tstates - want[i].tstates) <= 3494400 / 44100 + 1 + want[i].tstates / 250);
  }
}

// TZX 1.21's block &4B (Kansas City Standard; the MSX's TSX files): a pilot, then each byte with its leading and
// trailing bits, each bit as its number of pulses of its own length.
TEST_CASE("A TZX block 4B (TSX) gives its pilot and each byte's framed bits", "[tape]") {
  std::vector<std::uint8_t> tzx = {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1A, 1, 21, 0x4B};
  const std::vector<std::uint8_t> data = {0x01, 0x80};
  const std::uint32_t length = 12 + static_cast<std::uint32_t>(data.size());
  for (int i = 0; i < 4; ++i) {
    tzx.push_back(static_cast<std::uint8_t>(length >> (8 * i)));
  }
  const auto word = [&](int v) {
    tzx.push_back(static_cast<std::uint8_t>(v));
    tzx.push_back(static_cast<std::uint8_t>(v >> 8));
  };
  word(0);       // no pause
  word(729);     // pilot pulse (2400 Hz)
  word(10);      // pilot pulses
  word(1458);    // a 0's pulse (1200 Hz)
  word(729);     // a 1's pulse
  tzx.push_back(0x24);  // a 0 is 2 pulses, a 1 is 4
  tzx.push_back(0x54);  // one leading 0, two trailing 1s, LSB first
  tzx.insert(tzx.end(), data.begin(), data.end());
  const auto blocks = read_tzx(tzx);
  REQUIRE(!blocks.empty());
  const auto& b = blocks[0];
  CHECK(b.data == data);
  // the pilot, then per byte: a start 0 (2 pulses), 8 bits, two stop 1s (8 pulses)
  REQUIRE(b.periods.size() == 10 + 2 * (2 + 7 * 2 + 1 * 4 + 8));
  CHECK(b.periods[0] == 729);
  CHECK(b.periods[10] == 1458);  // the start bit
  CHECK(b.periods[12] == 729);   // 0x01's first bit, LSB first: a 1
  CHECK(b.periods[16] == 1458);  // then a 0
}

// The MSX's CAS: one block per header marker, each played as the BIOS writes it (a header of 2400 Hz, then each
// byte as a 0 start bit, eight bits and two 1 stop bits, at 1200 baud), the file's first block named from its bytes.
TEST_CASE("An MSX CAS becomes the BIOS's FSK blocks", "[tape]") {
  const std::vector<std::uint8_t> marker = {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};
  std::vector<std::uint8_t> cas = marker;
  for (int i = 0; i < 10; ++i) {
    cas.push_back(0xD0);  // a BLOAD file's header block
  }
  for (const char c : std::string("GAME  ")) {
    cas.push_back(static_cast<std::uint8_t>(c));
  }
  cas.insert(cas.end(), marker.begin(), marker.end());
  cas.insert(cas.end(), {0x00, 0x80, 0x01, 0x80, 0x00, 0x80, 0xAA, 0x55});
  REQUIRE(is_msx_cas(cas));
  const auto blocks = read_msx_cas(cas);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data.size() == 16);
  CHECK(blocks[1].data.size() == 8);
  bool named = false;
  for (const auto& [k, v] : blocks[0].info) {
    named = named || (k == TapeInfo::Title && v.find("GAME") != std::string::npos);
  }
  CHECK(named);
  // the second block: a pause, the short header (4000 cycles: 8000 halves), then 8 bytes of 11 bits
  int halves = 0;
  for (const auto& b : {0x00, 0x80, 0x01, 0x80, 0x00, 0x80, 0xAA, 0x55}) {
    int ones = 2;  // (the stop bits)
    for (int i = 0; i < 8; ++i) {
      ones += (b >> i) & 1;
    }
    halves += (11 - ones) * 2 + ones * 4;
  }
  CHECK(blocks[1].periods.size() == static_cast<std::size_t>(1 + 8000 + halves));
  CHECK(!is_msx_cas(std::vector<std::uint8_t>{0x55, 0x55, 0x3C}));
}
