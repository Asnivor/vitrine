// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sega AI Computer: its cards, the tape's data and its drive by themselves, on tapes made here; then the machine,
// with the local cards and tapes.

#include "cores/segaai/card.h"
#include "cores/segaai/tape_drive.h"
#include "cores/segaai/tape_layout.h"
#include "cores/segaai/tape_receiver.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/io/i8251/i8251.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::segaai::Card;
using cores::segaai::TapeDrive;
using cores::segaai::TapeLayout;
using cores::segaai::TapeReceiver;
using cores::testing::TestMachine;

constexpr int kRate = 44'100;
constexpr int kClock = 5'000'000;
constexpr int kFrame = kClock / 50;

// ---- a tape made here ----
enum class Parity : std::uint8_t { None, Odd };

void add_character(std::vector<bool>& bits, int value, Parity parity) {
  bits.push_back(false);
  for (int bit = 0; bit < 8; ++bit) {
    bits.push_back((value >> bit & 1) != 0);
  }
  if (parity == Parity::Odd) {
    bits.push_back(std::popcount(static_cast<unsigned>(value)) % 2 == 0);
  }
  bits.push_back(true);
}

// The data track for some bits: an edge between two that are alike, and one inside each, in its middle or, where it
// differs from the one before, a quarter of the way in.
std::vector<int> data_track(const std::vector<bool>& bits, double half_cell_seconds) {
  constexpr int kParts = 32; // of a sample
  constexpr int kLoudness = 10'000;
  const double half_cell = half_cell_seconds * kRate * kParts;
  std::vector<double> edges;
  for (std::size_t index = 0; index < bits.size(); ++index) {
    const double start = static_cast<double>(index) * 2 * half_cell;
    const bool changed = index != 0 && bits[index] != bits[index - 1];
    if (!changed) {
      edges.push_back(start);
    }
    edges.push_back(start + (changed ? 0.5 : 1.0) * half_cell);
  }
  std::vector<int> track(static_cast<std::size_t>(static_cast<double>(bits.size()) * 2 * half_cell / kParts));
  std::size_t next = 0;
  int level = -kLoudness;
  for (std::size_t sample = 0; sample < track.size(); ++sample) {
    std::int64_t sum = 0;
    for (int part = 0; part < kParts; ++part) {
      while (next < edges.size() && edges[next] <= static_cast<double>(sample) * kParts + part) {
        level = -level;
        ++next;
      }
      sum += level;
    }
    track[sample] = static_cast<int>(sum / kParts);
  }
  // A tape rounds the edges.
  constexpr std::size_t kRounded = 4; // samples
  std::vector<int> rounded(track.size());
  for (std::size_t sample = 0; sample < track.size(); ++sample) {
    const std::size_t from = sample >= kRounded - 1 ? sample - (kRounded - 1) : 0;
    rounded[sample] = std::accumulate(track.begin() + static_cast<std::ptrdiff_t>(from),
                                      track.begin() + static_cast<std::ptrdiff_t>(sample) + 1, 0) /
                      static_cast<int>(kRounded);
  }
  return rounded;
}

// A WAV with the track on the right and a steady level on the left.
std::vector<std::uint8_t> wav(const std::vector<int>& right, int left) {
  std::vector<std::uint8_t> file;
  const auto text = [&](std::string_view letters) { file.insert(file.end(), letters.begin(), letters.end()); };
  const auto number = [&](std::uint32_t value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      file.push_back(static_cast<std::uint8_t>(value >> (8 * byte) & 0xFF));
    }
  };
  text("RIFF");
  number(0, 4);
  text("WAVEfmt ");
  number(16, 4);
  number(1, 2);
  number(2, 2);
  number(kRate, 4);
  number(kRate * 4, 4);
  number(4, 2);
  number(16, 2);
  text("data");
  number(static_cast<std::uint32_t>(right.size() * 4), 4);
  for (const int sample : right) {
    number(static_cast<std::uint32_t>(left) & 0xFFFF, 2);
    number(static_cast<std::uint32_t>(sample) & 0xFFFF, 2);
  }
  return file;
}

constexpr double kKumonHalfCell = 70.4e-6;
constexpr double kEnglishHalfCell = 104e-6;
constexpr std::size_t kLeader = 3000;

std::vector<int> kumon_track(std::string_view text) {
  std::vector<bool> bits(kLeader, true);
  for (const int value : {0xFF, 0xFF, 0xCA, 0x35}) {
    add_character(bits, value, Parity::None);
  }
  for (const char letter : text) {
    add_character(bits, static_cast<std::uint8_t>(letter), Parity::None);
  }
  bits.insert(bits.end(), 100, true);
  return data_track(bits, kKumonHalfCell);
}

TEST_CASE("The Sega AI's tape receiver gives the bits back, to an 8251", "[segaai]") {
  const std::string text = "DIRECTORY and all that follows it: 0123456789";
  devices::I8251 serial;
  serial.reset();
  serial.write_control(0x4D);
  serial.write_control(0x04);
  TapeReceiver receiver(kRate);
  std::string read;
  for (const int sample : kumon_track(text)) {
    if (const auto bit = receiver.feed(sample)) {
      serial.receive_clock(*bit);
      if (serial.receive_ready()) {
        read += static_cast<char>(serial.read_data());
        if (read.ends_with("\xCA\x35")) {
          serial.write_control(0x14);  // the errors are of the leader, before it was in step
        }
      }
    }
  }
  INFO(read);
  CHECK(read.ends_with("\xFF\xCA\x35" + text));
  CHECK((serial.status() & devices::I8251::kFramingError) == 0);
}

TEST_CASE("A Sega AI tape says where its reel's counts are", "[segaai]") {
  constexpr std::int64_t kNear = kRate / 50;
  SECTION("Kumon's, by the directory") {
    devices::TapeRecording recording(wav(kumon_track("DIRECTORY"), 0));
    const TapeLayout layout = cores::segaai::find_layout(recording);
    CHECK(layout.certain);
    CHECK(layout.stretch == 106);
    // The record starts after the leader and an FF, 1.38 seconds after count 66.
    const auto record = static_cast<std::int64_t>((kLeader + 10) * 2 * kKumonHalfCell * kRate);
    const std::int64_t expected = record - kRate * 138 / 100;
    INFO(layout.sample_at(66, kRate) << " and " << expected);
    CHECK(std::abs(layout.sample_at(66, kRate) - expected) < kNear);
  }
  SECTION("an English one's, by any of its frames") {
    constexpr int kId = 0x31;
    constexpr int kFile = 0x08;
    constexpr int kCount = 100;
    std::vector<bool> bits(kLeader, true);
    const int sum = ~(kId + kFile + kCount) & 0xFF;
    const auto turn = [](int value, int by) { return std::rotl(static_cast<std::uint8_t>(value), by); };
    const int turned = ~(kId + turn(kFile, 1) + turn(kCount, 2) + turn(sum, 3)) & 0xFF;
    for (const int value : {0, 0, 0, 0, 0, kId, kFile, kCount, sum, turned}) {
      add_character(bits, value, Parity::Odd);
    }
    bits.insert(bits.end(), 100, true);
    devices::TapeRecording recording(wav(data_track(bits, kEnglishHalfCell), 0));
    const TapeLayout layout = cores::segaai::find_layout(recording);
    CHECK(layout.certain);
    CHECK(layout.stretch == 100);
    const auto frame = static_cast<std::int64_t>((kLeader + 110) * 2 * kEnglishHalfCell * kRate);
    INFO("the frame at " << frame << ", the count from " << layout.sample_at(kCount, kRate));
    CHECK(layout.sample_at(kCount, kRate) < frame);
    CHECK(layout.sample_at(kCount + 1, kRate) > frame);
  }
}

struct DriveBench {
  devices::I8251 serial;
  TapeDrive drive{serial, kClock};
  devices::StereoSynth synth;

  DriveBench() {
    synth.set_rates(kClock, 48'000);
    serial.reset();
    drive.power_on();
  }
  // In fiftieths of a second; the loudest sound in it.
  int run(int frames) {
    int loudest = 0;
    for (int frame = 0; frame < frames; ++frame) {
      drive.end_frame(kFrame, synth);
      for (const std::int16_t sample : synth.end_frame(kFrame)) {
        loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
      }
    }
    return loudest;
  }
  void play() {
    drive.set_control(0x01);
    run(16);
    drive.set_control(0x03);
    run(5);
    drive.set_control(0x01);
  }
  void stop() {
    drive.set_control(0x02);
    run(5);
    drive.set_control(0x00);
  }
};

TEST_CASE("The Sega AI's drive plays, winds and rewinds as the ROM works it", "[segaai]") {
  DriveBench bench;
  CHECK_FALSE(bench.drive.loaded());
  // A minute of silent data and a steady left track; nothing says where its counts are.
  bench.drive.add(wav(std::vector<int>(std::size_t{60} * kRate, 0), 8000), "a.wav");
  REQUIRE(bench.drive.loaded());
  CHECK_FALSE(bench.drive.layout_certain());
  CHECK_FALSE(bench.drive.head_engaged());
  CHECK(bench.drive.count() == 0);
  CHECK(bench.run(10) == 0);

  bench.drive.set_narration(true);
  bench.play();
  CHECK(bench.drive.head_engaged());
  CHECK(bench.drive.light_on());
  CHECK(bench.run(10) > 1000);
  bench.run(490); // ten seconds
  const int played = bench.drive.count();
  CHECK(played == 10); // 0.985 seconds each, and slowing

  // The motor alone stops and starts it.
  bench.drive.set_control(0x00);
  bench.run(100);
  CHECK(bench.drive.count() == played);
  CHECK(bench.drive.head_engaged());
  bench.stop();
  CHECK_FALSE(bench.drive.head_engaged());

  // Wind: the second solenoid as the first lets go.
  bench.play();
  bench.drive.set_control(0x03);
  bench.run(5);
  bench.drive.set_control(0x05);
  bench.run(11);
  bench.drive.set_control(0x01);
  bench.run(50);
  const int wound = bench.drive.count();
  CHECK(wound > played + 15);
  bench.stop();

  // Rewind: the first solenoid for longer.
  bench.drive.set_control(0x01);
  bench.run(16);
  bench.drive.set_control(0x03);
  bench.run(11);
  bench.drive.set_control(0x01);
  bench.run(30);
  CHECK(bench.drive.count() < wound);
  bench.run(300);
  CHECK(bench.drive.count() == 0);
}

TEST_CASE("A Sega AI Card of 256K has two banks", "[segaai]") {
  std::vector<std::uint8_t> image(0x40000);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at / 0x4000);
  }
  CHECK_FALSE(Card::is_card(image));
  image[2] = 0x55;
  image[3] = 0xAA;
  CHECK(Card::is_card(image));
  Card card;
  card.insert(image);
  CHECK(card.read(0x3FFF) == 0);
  CHECK(card.read(0x4000) == 0);
  card.write(0xFFFE, 5);
  card.write(0x1FFFF, 0x1C); // the same registers, 64K on
  CHECK(card.read(0x4000) == 5);
  CHECK(card.read(0x8000) == 12);
  CHECK(card.read(0x14000) == 5);
  CHECK(card.read(0xC000) == 0xFF);
  image.resize(0x18000);
  card.insert(image);
  CHECK(card.read(0x17FFF) == 5);
  CHECK(card.read(0x18000) == 0xFF);
  card.insert({});
  CHECK(card.read(0) == 0xFF);
}

// ---- the machine ----
const std::filesystem::path kSoftware = cores::testing::kLocalData / "epsonsega";

TEST_CASE("The Sega AI starts without a card", "[segaai][local]") {
  TestMachine machine("segaai", "segaai");
  machine.run(300);
  INFO("lit " << machine.lit_pixels());
  CHECK(machine.lit_pixels() > 500);
}

TEST_CASE("The Sega AI starts its cards", "[segaai][local]") {
  for (const char* name :
       {"okeiko_aiueo.bin", "pinpon_numbers.bin", "runrun_music.bin", "eigo_de_game_1_-_popo_no_yume.bin"}) {
    TestMachine machine("segaai", "segaai");
    machine.insert_file("card", kSoftware / "segacards" / name);
    machine.run(600);
    INFO(name << " lit " << machine.lit_pixels());
    CHECK(machine.lit_pixels() > 500);
  }
}

TEST_CASE("The Sega AI replays exactly from a state", "[segaai][local]") {
  TestMachine machine("segaai", "segaai");
  machine.insert_file("card", kSoftware / "segacards/okeiko_aiueo.bin");
  machine.run(200);
  check_replay(machine, 400, [](int frame) {
    return frame % 60 < 5 ? std::vector<std::string>{"P1 PR"} : std::vector<std::string>{};
  });
}

TEST_CASE("Every Kumon tape's directory agrees with its sum", "[segaai][local]") {
  constexpr std::size_t kDirectorySize = 0x11FE;
  for (const char* name :
       {"alice world (1986)", "andersen dream (1987)", "arabian night (1987)", "cinderella labyrinth (1986)",
        "columbus map (1987)", "cosmic train (1987)", "gulliver pocket (1986)", "mozart academy (1986)",
        "ocean fantasy (1987)", "robinson land (1987)"}) {
    const auto path = kSoftware / "segatapes" / (std::string(name) + ".flac");
    if (!std::filesystem::exists(path)) {
      SKIP("no local Sega AI tapes");
    }
    devices::TapeRecording recording(cores::testing::read_file(path));
    const std::int64_t rate = recording.rate();
    devices::I8251 serial;
    serial.reset();
    serial.write_control(0x4D);
    serial.write_control(0x04);
    TapeReceiver receiver(static_cast<int>(rate));
    std::string read;
    // The directory is between a minute and 85 seconds in.
    for (std::int64_t sample = 59 * rate; sample < 85 * rate; ++sample) {
      const auto bit = receiver.feed(recording.at(sample).right);
      if (!bit.has_value()) {
        continue;
      }
      serial.receive_clock(*bit);
      if (serial.receive_ready()) {
        read += static_cast<char>(serial.read_data());
      }
    }
    const std::size_t start = read.find("DIRECTORY");
    INFO(name << ": " << read.size() << " characters, the directory at " << start);
    REQUIRE(start != std::string::npos);
    REQUIRE(read.size() >= start + kDirectorySize + 2);
    const auto byte = [&](std::size_t at) { return static_cast<int>(static_cast<std::uint8_t>(read[start + at])); };
    int sum = 0;
    for (std::size_t at = 0; at < kDirectorySize; ++at) {
      sum += byte(at);
    }
    CHECK((sum & 0xFFFF) == byte(kDirectorySize) + byte(kDirectorySize + 1) * 0x100);
  }
}

TEST_CASE("The Sega AI finds and plays a Kumon tape by itself, with no card", "[segaai][local]") {
  TestMachine machine("segaai", "segaai");
  machine.insert_file("tape", kSoftware / "segatapes/alice world (1986).flac");
  auto* light = machine.session().core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  CHECK(machine.run_until([&] { return light->light_on(); }, 1200));
}

TEST_CASE("The Sega AI's controls have keys", "[segaai][local]") {
  TestMachine machine("segaai", "segaai");
  for (const auto& [control, binding] : machine.session().factory().default_bindings()) {
    INFO(control << " = " << binding);
    CHECK_FALSE(host::Binding::parse(binding).empty());
    CHECK(machine.session().controller().find_button(control).has_value());
  }
}

} // namespace
