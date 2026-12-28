// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"
#include "cores/pet/media.h"
#include "cores/pet/pet.h"
#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/core.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/input_chain.h"
#include "host/media/drives.h"
#include "host/media/media_files.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <string>

namespace {

using namespace vitrine;

host::SessionOptions options() {
  static const auto root = std::filesystem::path(VITRINE_SOURCE_DIR);
  static host::FirmwareManager firmware(root / "tests/data/local/firmware", root / "firmware");
  const auto& factory = cores::pet_factory();
  host::SessionOptions result;
  result.firmware = firmware.provider(factory.firmware());
  return result;
}

emu::SettingsValues settings(std::string_view model, std::string video = "auto", std::string keyboard = "auto") {
  emu::SettingsValues sync(cores::pet_factory().sync_schema());
  sync.set("model", std::string(model));
  sync.set("video", std::move(video));
  sync.set("keyboard", std::move(keyboard));
  return sync;
}

std::unique_ptr<host::Session> session(const emu::SettingsValues& sync) {
  const auto& factory = cores::pet_factory();
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
  } catch (const std::runtime_error& error) {
    if (std::string_view(error.what()).starts_with("Missing or wrong-sized PET firmware:")) {
      SKIP(error.what());
    }
    throw;
  }
}

void run(host::Session& session, int count, const emu::InputFrame* input = nullptr) {
  const auto idle = session.make_input();
  while (count-- > 0)
    session.run_frame(input ? *input : idle, {false, false});
}

void type(host::Session& session, std::initializer_list<const char*> keys) {
  for (const auto* key : keys) {
    auto input = session.make_input();
    const auto index = session.controller().find_button(std::string("Key ") + key);
    REQUIRE(index);
    input.set_pressed(*index, true);
    run(session, 3, &input);
    run(session, 3);
  }
}

void press_tape_control(host::Session& session, std::string_view name) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  run(session, 3, &input);
  input.clear();
  run(session, 3, &input);
}

std::string screen(host::Session& session, int columns) {
  const auto* memory = session.core().service<emu::MemoryDomains>()->find("Screen RAM");
  std::string result;
  for (int row = 0; row < 25; ++row) {
    for (int col = 0; col < columns; ++col) {
      const auto code = memory->peek(row * columns + col) & 0x7f;
      result.push_back(static_cast<char>(code < 0x20 ? code + 0x40 : code));
    }
    result.push_back('\n');
  }
  return result;
}

} // namespace

TEST_CASE("PET models boot to BASIC and answer the keyboard (local)", "[pet]") {
  struct Case {
    const char* model;
    const char* video;
    const char* keyboard;
    int columns;
  };
  for (const Case test : {Case{"2001", "auto", "auto", 40},
                          {"2001n", "auto", "auto", 40},
                          {"3032", "auto", "business", 40},
                          {"4032", "50", "auto", 40},
                          {"4032", "60", "business", 40},
                          {"8032", "50", "auto", 80},
                          {"8032", "60", "auto", 80},
                          {"8096", "auto", "auto", 80}}) {
    DYNAMIC_SECTION(test.model << " " << test.video << " " << test.keyboard) {
      auto core = session(settings(test.model, test.video, test.keyboard));
      run(*core, 150);
      const auto before = screen(*core, test.columns);
      INFO(before);
      REQUIRE(before.find("BYTES FREE") != std::string::npos);
      REQUIRE(before.find("READY.") != std::string::npos);
      type(*core, {"P", "R", "I", "N", "T", "Space", "4", "2", "Return"});
      const auto after = screen(*core, test.columns);
      INFO(after);
      CHECK(after.find("PRINT 42") != std::string::npos);
      CHECK(after.find("\n 42") != std::string::npos);
    }
  }
}

TEST_CASE("PET state replay is deterministic (local)", "[pet]") {
  for (const auto model : {"2001", "8032", "8096"}) {
    DYNAMIC_SECTION(model) {
      const auto sync = settings(model);
      auto core = session(sync);
      const auto report = host::verify_determinism(cores::pet_factory(), sync, 90, 7, options());
      INFO(report.check << " at " << report.frame << ": " << report.detail);
      CHECK(report.passed);
    }
  }
}
namespace {

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

std::filesystem::path archive(std::string_view prefix) {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/pet/tosec";
  if (std::filesystem::exists(dir)) {
    for (const auto& path : std::filesystem::recursive_directory_iterator(dir)) {
      if (path.path().filename().string().starts_with(prefix) && path.path().extension() == ".zip")
        return path.path();
    }
  }
  SKIP("The PET TOSEC sample is missing");
}

void type_host(host::Session& session, std::initializer_list<const char*> keys) {
  host::InputChain chain(session.controller());
  chain.set_bindings(session.factory().default_bindings());
  for (const auto* key : keys) {
    host::HostInput input;
    input.pressed.insert(key);
    const auto frame = chain.latch(input);
    run(session, 3, &frame);
    run(session, 3);
  }
}

} // namespace

TEST_CASE("PET fits early RAM sizes and types through host bindings (local)", "[pet]") {
  for (const auto& [kb, bytes] : {std::pair{"4", "3071"}, {"8", "7167"}, {"16", "15359"}, {"32", "31743"}}) {
    DYNAMIC_SECTION(kb) {
      auto sync = settings("2001n");
      sync.set("ram", std::string(kb));
      auto core = session(sync);
      run(*core, 145);
      const auto before = screen(*core, 40);
      INFO(before);
      CHECK(before.find(std::string(bytes) + " BYTES FREE") != std::string::npos);
      type_host(*core, {"P", "R", "I", "N", "T", "Space", "4", "2", "Return"});
      CHECK(screen(*core, 40).find("\n 42") != std::string::npos);
    }
  }
}

TEST_CASE("PET video's clean raster and green monitor show the prompt (local)", "[pet]") {
  for (const auto model : {"2001", "4032", "8032"}) {
    DYNAMIC_SECTION(model) {
      auto core = session(settings(model));
      run(*core, 145);
      const auto idle = core->make_input();
      for (const auto display : {"Clean", "CRT"}) {
        CAPTURE(display);
        emu::SettingsValues display_settings(core->factory().settings_schema());
        display_settings.set("display", std::string(display));
        core->core().put_settings(display_settings);
        for (int i = 0; i < 5; ++i)
          core->run_frame(idle, {true, false});
        const auto view = core->core().video();
        const auto pixels = std::span(view.pixels, static_cast<std::size_t>(view.pitch * view.height));
        CHECK(std::ranges::count_if(pixels, [](std::uint32_t p) { return (p & 0x0000ff00) != 0; }) > 300);
        CHECK(std::abs(view.virtual_width * 3 - view.virtual_height * 4) < 4);
      }
    }
  }
}

TEST_CASE("PET VIA shift register drives sustained CB2 audio (local)", "[pet]") {
  auto core = session(settings("8032"));
  run(*core, 70);
  // T2 low latch, free-running SR output mode, pattern, then an idle loop.
  constexpr std::array<std::uint8_t, 18> music{0xa9, 80,   0x8d, 0x48, 0xe8, 0xa9, 16,   0x8d, 0x4b,
                                               0xe8, 0xa9, 0x55, 0x8d, 0x4a, 0xe8, 0x4c, 0x0f, 0x10};
  for (std::size_t i = 0; i < music.size(); ++i)
    bus(*core).poke(0x1000 + i, music[i]);
  auto* debug = core->core().service<emu::Debuggable>();
  REQUIRE(debug->set_register("PC", 0x1000));
  for (int i = 0; i < 3; ++i)
    core->run_frame(core->make_input(), {false, true});
  const auto samples = core->core().audio().samples;
  REQUIRE(samples.size() > 1400);
  const auto [min, max] = std::ranges::minmax_element(samples);
  CHECK(*max - *min > 1000);
}

TEST_CASE("PET quick loads a TOSEC PRG and updates BASIC pointers (local)", "[pet]") {
  auto core = session(settings("2001n"));
  auto* bay = core->core().service<emu::MediaBay>();
  auto files = host::read_media_files(archive("Microchess 2.0 (1978)(Jennings, Peter)[a]"), *bay, 2);
  REQUIRE(files.size() == 1);
  const auto bytes = files[0].data;
  const auto start = bytes[0] | bytes[1] << 8;
  core->insert_media(2, std::move(files[0].data), files[0].name, files[0].path);
  run(*core, 145);
  std::vector<std::uint8_t> loaded;
  for (std::size_t i = 2; i < bytes.size(); ++i)
    loaded.push_back(bus(*core).peek(start + i - 2));
  CHECK(std::ranges::equal(loaded, std::span(bytes).subspan(2)));
  if (start == 0x0401) {
    CHECK((bus(*core).peek(0x2a) | bus(*core).peek(0x2b) << 8) == start + bytes.size() - 2);
  }
}

TEST_CASE("PET ROM LOAD transfers a TOSEC program from IEEE-488 device 8 (local)", "[pet]") {
  // the quick drive unit, then the 4040 that runs its own ROMs
  const bool quick = GENERATE(true, false);
  CAPTURE(quick);
  auto options = settings("2001n");
  options.set("drive", std::string(quick ? "Quick" : "Automatic"));
  auto core = session(options);
  auto* bay = core->core().service<emu::MediaBay>();
  auto files = host::read_media_files(archive("PET Games Disk 01 "), *bay, 1);
  REQUIRE(files.size() == 1);
  const auto disk = cores::pet::read_disk(files[0].data, files[0].name);
  REQUIRE_FALSE(disk.files.empty());
  const auto& bytes = disk.files.front().bytes;
  REQUIRE(bytes.size() > 2);
  REQUIRE((bytes[0] | bytes[1] << 8) == 0x0401);
  core->insert_media(1, std::move(files[0].data), files[0].name, files[0].path);
  run(*core, 145);
  type(*core, {"L", "O", "A", "D", "\"", "*", "\"", ",", "8", "Return"});
  run(*core, quick ? 120 : 1500);
  const auto after = screen(*core, 40);
  INFO(after);
  CHECK(after.find("LOADING") != std::string::npos);
  std::vector<std::uint8_t> loaded;
  for (std::size_t i = 2; i < bytes.size(); ++i)
    loaded.push_back(bus(*core).peek(0x0401 + i - 2));
  CHECK(fnv1a64(std::as_bytes(std::span(loaded))) == fnv1a64(std::as_bytes(std::span(bytes).subspan(2))));
}

TEST_CASE("PET datasette loads the same TAP normally and with a shortened leader (local)", "[pet]") {
  constexpr std::array<std::uint8_t, 11> payload{0x0a, 4, 10, 0, 0x99, 0x20, 0x34, 0x32, 0, 0, 0};
  const auto pulses = cores::pet::tape_program("PET", 0x0401, payload);
  auto tap = devices::write_c64_tap(devices::c64_tape_blocks(pulses, 1'000'000), 1'000'000);
  tap[13] = 3;
  std::array<int, 2> complete{};
  for (const bool fast : {false, true}) {
    CAPTURE(fast);
    auto sync = settings("2001n");
    sync.set("accelerate_loaders", fast);
    auto core = session(sync);
    core->insert_media(0, tap, "pet.tap");
    run(*core, 145);
    type(*core, {"L", "O", "A", "D", "Return"});
    auto pressed = core->make_input();
    pressed.set_pressed(*core->controller().find_button("Play Tape"), true);
    run(*core, 1, &pressed);
    int frames = 0;
    for (; frames < 1250; ++frames) {
      run(*core, 1);
      const auto text = screen(*core, 40);
      if (text.find("FOUND PET") != std::string::npos && text.rfind("READY.") > text.find("FOUND PET") &&
          bus(*core).peek(0x0408) == 0x32)
        break;
    }
    complete[fast] = frames;
    CAPTURE(frames);
    INFO(screen(*core, 40));
    CHECK(frames < 1250);
    for (std::size_t i = 0; i < payload.size(); ++i)
      CHECK(bus(*core).peek(0x0401 + i) == payload[i]);
  }
  CHECK(complete[1] < complete[0]);
}

TEST_CASE("PET reads the last tracks in D80 and D82 images", "[pet]") {
  for (const int sides : {1, 2}) {
    CAPTURE(sides);
    std::vector<std::uint8_t> image(static_cast<std::size_t>(2083 * sides * 256), 0);
    auto* dir = image.data() + (38 * 29 + 1) * 256;
    const int last_track = 77 * sides;
    auto* final_sector = image.data() + (2083 * sides - 1) * 256;
    dir[2] = 0x82;
    dir[3] = static_cast<std::uint8_t>(last_track);
    dir[4] = 22;
    std::fill_n(dir + 5, 16, std::uint8_t{0xa0});
    std::copy_n("TEST", 4, dir + 5);
    dir[30] = 1;
    final_sector[1] = 4;
    final_sector[2] = 1;
    final_sector[3] = 4;
    final_sector[4] = 42;
    const auto disk = cores::pet::read_disk(image, sides == 1 ? "sample.d80" : "sample.d82");
    REQUIRE(disk.files.size() == 1);
    CHECK(disk.files.front().bytes == std::vector<std::uint8_t>{1, 4, 42});
    CHECK(disk.directory.size() > 32);
  }
}

TEST_CASE("PET 8096 maps expansion banks and honours write protection (local)", "[pet]") {
  auto core = session(settings("8096"));
  run(*core, 65);
  auto* debug = core->core().service<emu::Debuggable>();
  const auto program = [&](std::uint8_t control, std::uint16_t address, std::uint8_t value) {
    const std::array<std::uint8_t, 13> code{0x78,
                                            0xa9,
                                            control,
                                            0x8d,
                                            0xf0,
                                            0xff,
                                            0xa9,
                                            value,
                                            0x8d,
                                            static_cast<std::uint8_t>(address),
                                            static_cast<std::uint8_t>(address >> 8),
                                            0xd0,
                                            0xfe};
    for (std::size_t i = 0; i < code.size(); ++i)
      bus(*core).poke(0x1000 + i, code[i]);
    REQUIRE(debug->set_register("PC", 0x1000));
    run(*core, 1);
  };
  program(0x80, 0x8000, 0x31);
  CHECK(bus(*core).peek(0x8000) == 0x31);
  program(0x84, 0x8000, 0x32);
  CHECK(bus(*core).peek(0x8000) == 0x32);
  program(0x81, 0x8000, 0x33);
  CHECK(bus(*core).peek(0x8000) == 0x31);
  program(0x80, 0xc000, 0x41);
  CHECK(bus(*core).peek(0xc000) == 0x41);
  program(0x88, 0xc000, 0x42);
  CHECK(bus(*core).peek(0xc000) == 0x42);
  program(0x82, 0xc000, 0x43);
  CHECK(bus(*core).peek(0xc000) == 0x41);
}
TEST_CASE("PET T64 reproduces a BASIC tape and retains a mounted head position (local)", "[pet]") {
  constexpr std::array<std::uint8_t, 11> payload{0x0a, 4, 10, 0, 0x99, 0x20, 0x34, 0x32, 0, 0, 0};
  std::vector<std::uint8_t> t64(96, 0);
  std::copy_n("C64 tape image file", 19, t64.begin());
  t64[32] = 1;
  t64[34] = 1;
  t64[36] = 1;
  t64[64] = 1;
  t64[65] = 0x82;
  t64[66] = 1;
  t64[67] = 4;
  t64[68] = static_cast<std::uint8_t>(1 + payload.size());
  t64[69] = 4;
  t64[72] = 96;
  std::fill_n(t64.begin() + 80, 16, std::uint8_t{' '});
  std::copy_n("PET", 3, t64.begin() + 80);
  t64.insert(t64.end(), payload.begin(), payload.end());

  auto core = session(settings("2001n"));
  core->insert_media(0, std::move(t64), "basic.t64");
  run(*core, 145);
  type(*core, {"L", "O", "A", "D", "Return"});
  auto pressed = core->make_input();
  pressed.set_pressed(*core->controller().find_button("Play Tape"), true);
  run(*core, 1, &pressed);
  run(*core, 100);
  const auto state = core->save_state();
  const auto* deck = core->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck->position_seconds() > 0);
  run(*core, 15);
  const auto after = core->save_state();
  core->load_state(state);
  run(*core, 15);
  CHECK(core->save_state() == after);
  run(*core, 650);
  INFO(screen(*core, 40));
  for (std::size_t i = 0; i < payload.size(); ++i)
    CHECK(bus(*core).peek(0x0401 + i) == payload[i]);
}
namespace {

// A blank 35-track D64, as the DOS formats one: the BAM at 18/0 (every sector free but 18/0 and 18/1), the
// directory's first block at 18/1.
std::vector<std::uint8_t> blank_d64() {
  std::vector<std::uint8_t> d(174848, 0);
  const auto sectors = [](int t) { return t <= 17 ? 21 : t <= 24 ? 19 : t <= 30 ? 18 : 17; };
  const auto offset = [&](int t, int s) {
    std::size_t index = 0;
    for (int k = 1; k < t; ++k)
      index += static_cast<std::size_t>(sectors(k));
    return (index + static_cast<std::size_t>(s)) * 256;
  };
  auto* bam = d.data() + offset(18, 0);
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 0x41;
  for (int t = 1; t <= 35; ++t) {
    const int n = sectors(t);
    std::uint32_t bits = (1u << n) - 1;
    if (t == 18)
      bits &= ~3u;  // the BAM and the directory
    auto* e = bam + 4 * t;
    e[0] = static_cast<std::uint8_t>(t == 18 ? n - 2 : n);
    e[1] = static_cast<std::uint8_t>(bits);
    e[2] = static_cast<std::uint8_t>(bits >> 8);
    e[3] = static_cast<std::uint8_t>(bits >> 16);
  }
  std::fill_n(bam + 0x90, 16, std::uint8_t{0xA0});
  std::copy_n("BLANK", 5, bam + 0x90);
  // an identity: a 4040 that has just been switched on takes a disk whose identity is 0, 0 for one it knows
  std::copy_n("42", 2, bam + 0xA2);
  d[offset(18, 1) + 1] = 0xFF;
  return d;
}

} // namespace

TEST_CASE("PET records a BASIC SAVE and loads it again (local)", "[pet]") {
  auto source = session(settings("4032", "50"));
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.tap");

  run(*source, 150);
  type(*source, {"1", "0", "Space", "P", "R", "I", "N", "T", "Space", "6", "*", "7", "Return"});
  press_tape_control(*source, "Record Tape");
  REQUIRE(deck->tape_recording());
  type(*source, {"S", "A", "V", "E", "Space", "\"", "T", "Return"});

  run(*source, 300);
  const auto halfway = source->save_state();
  run(*source, 1700);
  press_tape_control(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(deck->media_slot(), 0);
  REQUIRE(recorded.has_value());
  CHECK(recorded->extension == "tap");
  REQUIRE(recorded->image.size() >= 20);
  CHECK(std::memcmp(recorded->image.data(), "C64-TAPE-RAW", 12) == 0);
  CHECK(recorded->image[12] == 1);
  CHECK(recorded->image[13] == 3);
  CHECK(recorded->image[14] == 0);

  const auto tape = cores::pet::read_tape(recorded->image, "recorded.tap", false);
  CHECK_FALSE(tape.blocks.empty());

  source->load_state(halfway);
  run(*source, 1700);
  press_tape_control(*source, "Stop Tape");
  const auto reloaded = bay->written(deck->media_slot(), 0);
  REQUIRE(reloaded.has_value());
  CHECK(reloaded->image == recorded->image);

  auto destination = session(settings("4032", "50"));
  destination->insert_media(0, recorded->image, "recorded.tap");
  run(*destination, 150);
  type(*destination, {"L", "O", "A", "D", "Space", "\"", "T", "Return"});
  auto pressed = destination->make_input();
  pressed.set_pressed(*destination->controller().find_button("Play Tape"), true);
  run(*destination, 1, &pressed);
  run(*destination, 2500);
  press_tape_control(*destination, "Stop Tape");
  type(*destination, {"R", "U", "N", "Return"});
  run(*destination, 20);
  const auto after = screen(*destination, 40);
  INFO(after);
  CHECK(after.find("42") != std::string::npos);
}

TEST_CASE("PET saves a program to a D64 and loads it back (local)", "[pet]") {
  const bool quick = GENERATE(true, false);
  CAPTURE(quick);
  auto options = settings("4032", "50");
  options.set("drive", std::string(quick ? "Quick" : "4040"));
  auto core = session(options);
  const int disk_time = quick ? 200 : 700;
  core->insert_media(1, blank_d64(), "blank.d64", {});
  host::DriveReports reports;
  const auto drives = host::machine_drives(core->core());
  const auto drive = std::ranges::find(drives, std::optional<std::size_t>(1), &host::Drive::slot);
  REQUIRE(drive != drives.end());
  const auto empty = reports.report(*core, *drive, true).report;
  REQUIRE(empty.has_value());
  CHECK(empty->files.empty());
  run(*core, 150);
  type(*core, {"1", "0", "Space", "P", "R", "I", "N", "T", "Space", "4", "2", "Return"});
  type(*core, {"S", "A", "V", "E", "\"", "T", "E", "S", "T", "\"", ",", "8", "Return"});
  run(*core, disk_time);
  // the disk panel shows the disk as it now is
  const auto saved = reports.report(*core, *drive, true).report;
  REQUIRE(saved.has_value());
  CHECK(saved->name == "blank.d64");
  REQUIRE(saved->files.size() == 1);
  CHECK(saved->files[0].name.starts_with("TEST"));
  auto* bay = core->core().service<emu::MediaBay>();
  const auto written = bay->written(1, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "d64");
  const auto disk = cores::pet::read_disk(written->image, "saved.d64");
  REQUIRE(disk.files.size() == 1);
  CHECK(std::string(disk.files[0].name.begin(), disk.files[0].name.begin() + 4) == "TEST");
  // gone from memory, then back from the disk
  type(*core, {"N", "E", "W", "Return"});
  type(*core, {"L", "O", "A", "D", "\"", "T", "E", "S", "T", "\"", ",", "8", "Return"});
  run(*core, disk_time);
  type(*core, {"R", "U", "N", "Return"});
  run(*core, 20);
  const auto after = screen(*core, 40);
  INFO(after);
  CHECK(after.find("\n 42") != std::string::npos);
  // a second save of the same name is refused (63, FILE EXISTS); "@0:" replaces it
  type(*core, {"S", "A", "V", "E", "\"", "T", "E", "S", "T", "\"", ",", "8", "Return"});
  run(*core, disk_time);
  CHECK(cores::pet::read_disk(bay->written(1, 0)->image, "saved.d64").files.size() == 1);
}
