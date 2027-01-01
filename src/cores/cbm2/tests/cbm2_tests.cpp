// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"
#include "cores/cbm2/cbm2.h"
#include "cores/cbm2/machine.h"
#include "cores/cbm2/media.h"
#include "cores/shared/tests/local_session.h"
#include "emu/core.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/input_chain.h"
#include "host/media/media_files.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

host::SessionOptions options() {
  static const auto root = std::filesystem::path(VITRINE_SOURCE_DIR);
  static host::FirmwareManager firmware(root / "tests/data/local/firmware", root / "firmware");
  const auto& factory = cores::cbm2_factory();
  host::SessionOptions result;
  result.firmware = firmware.provider(factory.firmware());
  return result;
}

emu::SettingsValues settings(std::string_view model) {
  emu::SettingsValues sync(cores::cbm2_factory().sync_schema());
  sync.set("model", std::string(model));
  return sync;
}

std::unique_ptr<host::Session> session(const emu::SettingsValues& sync) {
  const auto& factory = cores::cbm2_factory();
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
  } catch (const std::runtime_error& error) {
    if (std::string_view(error.what()).starts_with("Missing or wrong-sized CBM-II firmware:")) {
      SKIP(error.what());
    }
    throw;
  }
}

void run(host::Session& session, int count, const emu::InputFrame* input = nullptr, bool audio = false) {
  const auto idle = session.make_input();
  while (count-- > 0) {
    session.run_frame(input ? *input : idle, {false, audio});
  }
}

bool is_40_columns(std::string_view model) { return model == "P500" || model == "P500P"; }

int max_boot_frames(std::string_view model) {
  if (is_40_columns(model)) {
    return 700;
  }
  if (model == "B256" || model == "CBM620" || model == "CBM720") {
    return 500;
  }
  return 280;
}

std::string screen(host::Session& session, int columns) {
  const auto* memory = session.core().service<emu::MemoryDomains>()->find("Video RAM");
  REQUIRE(memory != nullptr);
  std::string result;
  for (int row = 0; row < 25; ++row) {
    for (int col = 0; col < columns; ++col) {
      const auto code = memory->peek(static_cast<std::uint64_t>(row * columns + col)) & 0x7f;
      result.push_back(static_cast<char>(code < 0x20 ? code + 0x40 : code));
    }
    result.push_back('\n');
  }
  return result;
}

bool wait_for(host::Session& session, int columns, std::string_view needle, int max_frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < max_frames; ++i) {
    session.run_frame(idle, {false, false});
    if ((i & 3) == 3 && screen(session, columns).find(needle) != std::string::npos) {
      return true;
    }
  }
  return screen(session, columns).find(needle) != std::string::npos;
}

void press(host::Session& session, const char* control) {
  auto input = session.make_input();
  const auto index = session.controller().find_button(std::string("Key ") + control);
  REQUIRE(index);
  input.set_pressed(*index, true);
  run(session, 3, &input);
  run(session, 3);
}

void shift_press(host::Session& session, const char* key) {
  const auto shift = session.controller().find_button("Key Left Shift");
  const auto other = session.controller().find_button(std::string("Key ") + key);
  REQUIRE(shift);
  REQUIRE(other);
  auto input = session.make_input();
  input.set_pressed(*shift, true);
  run(session, 2, &input);
  input.set_pressed(*other, true);
  run(session, 3, &input);
  input.set_pressed(*other, false);
  run(session, 2, &input);
  input.set_pressed(*shift, false);
  run(session, 2);
}

void type_text(host::Session& session, std::string_view text) {
  for (const char c : text) {
    if (c == ' ') {
      press(session, "Space");
      continue;
    }
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      const char name[2] = {c, 0};
      press(session, name);
      continue;
    }
    switch (c) {
    case '!': shift_press(session, "1"); break;
    case '@': shift_press(session, "2"); break;
    case '#': shift_press(session, "3"); break;
    case '$': shift_press(session, "4"); break;
    case '%': shift_press(session, "5"); break;
    case '^': shift_press(session, "6"); break;
    case '&': shift_press(session, "7"); break;
    case '*': shift_press(session, "8"); break;
    case '(': shift_press(session, "9"); break;
    case ')': shift_press(session, "0"); break;
    case '"': shift_press(session, "Apostrophe"); break;
    case '+': shift_press(session, "Equals"); break;
    case ':': shift_press(session, "Semicolon"); break;
    case '<': shift_press(session, "Comma"); break;
    case '>': shift_press(session, "Period"); break;
    case '?': shift_press(session, "Slash"); break;
    case '-': press(session, "Minus"); break;
    case '=': press(session, "Equals"); break;
    case ',': press(session, "Comma"); break;
    case '.': press(session, "Period"); break;
    case ';': press(session, "Semicolon"); break;
    case '\'': press(session, "Apostrophe"); break;
    case '/': press(session, "Slash"); break;
    case '[': press(session, "Left Bracket"); break;
    case ']': press(session, "Right Bracket"); break;
    default: FAIL("No key mapping for '" << c << "'");
    }
  }
}

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

// Boot to the BASIC prompt, returning the number of frames used.
int boot(host::Session& session, std::string_view model) {
  const int columns = is_40_columns(model) ? 40 : 80;
  const auto idle = session.make_input();
  for (int i = 0; i < max_boot_frames(model); ++i) {
    session.run_frame(idle, {false, false});
    if ((i & 3) == 3) {
      const auto text = screen(session, columns);
      if (text.find("READY.") != std::string::npos) {
        return i + 1;
      }
    }
  }
  const auto text = screen(session, columns);
  INFO(text);
  FAIL("The machine did not boot to BASIC");
  return 0;
}

std::vector<host::MediaFile> read_disk_files(std::string_view relative) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/cbm2/mame-sl" / relative;
  if (!std::filesystem::exists(path)) {
    SKIP("The local CBM-II media are missing");
  }
  auto core = session(settings("B128"));
  auto* bay = core->core().service<emu::MediaBay>();
  return host::read_media_files(path, *bay, 0);
}

std::vector<std::uint8_t> blank_double_density_disk(const char* extension) {
  const bool d82 = std::string_view(extension) == "d82";
  const int one_side = 77;
  const int tracks = d82 ? 154 : one_side;
  const auto sectors = [](int track) {
    const int side_track = track % 77;
    return side_track < 39 ? 29 : side_track < 53 ? 27 : side_track < 64 ? 25 : 23;
  };
  std::size_t size = 0;
  for (int track = 1; track <= tracks; ++track) {
    size += static_cast<std::size_t>(sectors(track)) * 256;
  }
  std::vector<std::uint8_t> disk(size, 0);
  const auto offset = [&](int track, int sector) {
    std::size_t index = 0;
    for (int current = 1; current < track; ++current) {
      index += static_cast<std::size_t>(sectors(current));
    }
    return (index + static_cast<std::size_t>(sector)) * 256;
  };
  for (int track = 1; track <= tracks; ++track) {
    const int count = sectors(track);
    for (int sector = 0; sector < count; ++sector) {
      disk[offset(track, sector) + 1] = 0xFF;
    }
  }
  for (int block = 0; block * 50 < tracks; ++block) {
    const auto bam = offset(38, block * 3);
    disk[bam] = 38;
    disk[bam + 1] = static_cast<std::uint8_t>(block * 3 + 3);
    disk[bam + 2] = 0x41;
    std::fill_n(disk.begin() + static_cast<std::ptrdiff_t>(bam + 6), 250, std::uint8_t{0xA0});
  }
  for (int block = 0; block * 50 < tracks; ++block) {
    const int first_track = block * 50 + 1;
    const int last_track = std::min(block * 50 + 50, tracks);
    const auto bam = offset(38, block * 3);
    for (int track = first_track; track <= last_track; ++track) {
      const int entry = 6 + 5 * (track - first_track);
      const int count = sectors(track);
      disk[bam + entry] = static_cast<std::uint8_t>(count);
      for (int sector = 0; sector < count; ++sector) {
        disk[bam + entry + 1 + sector / 8] =
            static_cast<std::uint8_t>(disk[bam + entry + 1 + sector / 8] | (1u << (sector % 8)));
      }
    }
  }
  const auto header = offset(38, 0);
  std::fill_n(disk.begin() + static_cast<std::ptrdiff_t>(header + 6), 16, std::uint8_t{0xA0});
  std::copy_n("BLANK", 5, disk.begin() + static_cast<std::ptrdiff_t>(header + 6));
  const auto directory = offset(39, 1);
  disk[directory] = 0;
  disk[directory + 1] = 0xFF;
  return disk;
}

} // namespace

TEST_CASE("CBM-II models boot to BASIC and answer PRINT 6*7 (local)", "[cbm2]") {
  for (const auto& model : cores::cbm2::kModels) {
    DYNAMIC_SECTION(model.id) {
      auto core = session(settings(model.id));
      boot(*core, model.id);
      const int columns = is_40_columns(model.id) ? 40 : 80;
      const auto before = screen(*core, columns);
      INFO(before);
      REQUIRE(before.find("COMMODORE BASIC") != std::string::npos);
      REQUIRE(before.find("READY.") != std::string::npos);

      // The picture: a border around the display, the right aspect, and the phosphor/VIC inks.
      for (int i = 0; i < 3; ++i) {
        core->run_frame(core->make_input(), {true, false});
      }
      const auto view = core->core().video();
      CHECK(view.width >= (is_40_columns(model.id) ? 300 : 768));
      CHECK(view.height >= 200);
      CHECK(std::abs(view.virtual_width * 3 - view.virtual_height * 4) < 4);
      const auto pixels = std::span(view.pixels, static_cast<std::size_t>(view.pitch * view.height));
      if (is_40_columns(model.id)) {
        CHECK(std::ranges::count_if(pixels, [](std::uint32_t p) { return (p & 0x00ffffff) != 0; }) > 1000);
      } else {
        CHECK(std::ranges::count_if(pixels, [](std::uint32_t p) { return (p & 0x0000ff00) != 0; }) > 300);
        CHECK((pixels.front() & 0x00ffffff) == 0);
      }

      type_text(*core, "PRINT 6*7");
      press(*core, "Return");
      REQUIRE(wait_for(*core, columns, "\n 42", 80));
      const auto after = screen(*core, columns);
      INFO(after);
      CHECK(after.find("PRINT 6*7") != std::string::npos);
      CHECK(after.find("\n 42") != std::string::npos);
    }
  }
}

TEST_CASE("CBM-II types through the host bindings (local)", "[cbm2]") {
  auto core = session(settings("B128"));
  boot(*core, "B128");
  host::InputChain chain(core->controller());
  chain.set_bindings(core->factory().default_bindings());
  for (const std::string& name : {"P", "R", "I", "N", "T", "Space", "6", "Keypad *", "7", "Return"}) {
    host::HostInput input;
    input.pressed.insert(name);
    const auto frame = chain.latch(input);
    run(*core, 3, &frame);
    run(*core, 3);
  }
  REQUIRE(wait_for(*core, 80, "\n 42", 80));
  const auto text = screen(*core, 80);
  INFO(text);
  CHECK(text.find("\n 42") != std::string::npos);
}

TEST_CASE("CBM-II state replay is deterministic (local)", "[cbm2]") {
  for (const auto model : {"B128", "CBM610", "B128HP", "P500", "P500P"}) {
    DYNAMIC_SECTION(model) {
      const auto sync = settings(model);
      (void)cores::start_or_skip(cores::cbm2_factory(), sync, options());
      const auto report = host::verify_determinism(cores::cbm2_factory(), sync, 45, 5, options());
      INFO(report.check << " at " << report.frame << ": " << report.detail);
      CHECK(report.passed);
    }
  }
}

TEST_CASE("CBM-II audio is the right length and the SID sounds (local)", "[cbm2]") {
  for (const auto& model : cores::cbm2::kModels) {
    DYNAMIC_SECTION(model.id) {
      auto core = session(settings(model.id));
      const auto rate = core->core().refresh_rate();
      const double expected = 48000.0 * rate.den / rate.num;
      for (int i = 0; i < 30; ++i) {
        core->run_frame(core->make_input(), {false, true});
      }
      const auto audio = core->core().audio();
      INFO(expected << " vs " << audio.frames());
      CHECK(std::abs(static_cast<double>(audio.frames()) - expected) < expected * 0.05);
    }
  }
  DYNAMIC_SECTION("SID tone") {
    auto core = session(settings("B128"));
    boot(*core, "B128");
    // LDA #$0F; STA $DA18; LDA #$00; STA $DA00; LDA #$10; STA $DA01; LDA #$00; STA $DA05;
    // LDA #$F0; STA $DA06; LDA #$11; STA $DA04; JMP $0800
    const std::vector<std::uint8_t> code{0xA9, 0x0F, 0x8D, 0x18, 0xDA, 0xA9, 0x00, 0x8D, 0x00, 0xDA, 0xA9,
                                         0x10, 0x8D, 0x01, 0xDA, 0xA9, 0x00, 0x8D, 0x05, 0xDA, 0xA9, 0xF0,
                                         0x8D, 0x06, 0xDA, 0xA9, 0x11, 0x8D, 0x04, 0xDA, 0x4C, 0x00, 0x08};
    for (std::size_t i = 0; i < code.size(); ++i) {
      bus(*core).poke(0x0800 + i, code[i]);
    }
    auto* debug = core->core().service<emu::Debuggable>();
    REQUIRE(debug->set_register("PC", 0x0800));
    for (int i = 0; i < 3; ++i) {
      core->run_frame(core->make_input(), {false, true});
    }
    const auto samples = core->core().audio().samples;
    REQUIRE(samples.size() > 500);
    const auto [mn, mx] = std::ranges::minmax_element(samples);
    CHECK(*mx - *mn > 200);
  }
}

TEST_CASE("CBM-II DIRECTORY lists a disk and LOAD/RUN runs a program (local)", "[cbm2]") {
  auto files = read_disk_files("cbm2_flop/cbm2_flop/1001test.zip");
  REQUIRE_FALSE(files.empty());
  host::MediaFile file = std::move(files[0]);
  for (auto& f : files) {
    if (f.name.ends_with(".d80")) {
      file = std::move(f);
    }
  }
  {
    auto core = session(settings("B128"));
    boot(*core, "B128");
    core->insert_media(0, file.data, file.name, file.path);
    type_text(*core, "DIRECTORY");
    press(*core, "Return");
    REQUIRE(wait_for(*core, 80, "MORE", 400));
    const auto listing = screen(*core, 80);
    INFO(listing);
    CHECK(listing.find("SFD TEST") != std::string::npos);
    CHECK(listing.find("DOS SUPPORT") != std::string::npos);
    CHECK(listing.find("PERFORMANCE TEST") != std::string::npos);
  }
  {
    auto core = session(settings("B128"));
    boot(*core, "B128");
    core->insert_media(0, file.data, file.name, file.path);
    type_text(*core, "LOAD\"VIEW BAM\",8");
    press(*core, "Return");
    REQUIRE(wait_for(*core, 80, "LOADING", 300));
    REQUIRE(wait_for(*core, 80, "READY.", 300));
    type_text(*core, "RUN");
    press(*core, "Return");
    REQUIRE(wait_for(*core, 80, "WRITE TO SCREEN OR PRINTER", 300));
    const auto text = screen(*core, 80);
    INFO(text);
    CHECK(text.find("READ BAM ON 1001") != std::string::npos);
    CHECK(text.find("WRITE TO SCREEN OR PRINTER") != std::string::npos);
  }
}

TEST_CASE("CBM-II saves a BASIC program to D80/D82 and loads it back (local)", "[cbm2][disk][local]") {
  for (const char* extension : {"d80", "d82"}) {
    DYNAMIC_SECTION(extension) {
      auto source = session(settings("B128"));
      boot(*source, "B128");
      source->insert_media(0, blank_double_density_disk(extension), std::string("blank.") + extension);

      type_text(*source, "10 PRINT 42");
      press(*source, "Return");
      type_text(*source, "SAVE\"T\",8");
      press(*source, "Return");
      REQUIRE(wait_for(*source, 80, "READY.", 800));

      auto* bay = source->core().service<emu::MediaBay>();
      REQUIRE(bay != nullptr);
      const auto written = bay->written(0, 0);
      REQUIRE(written.has_value());
      CHECK(written->extension == extension);
      CHECK(written->image != blank_double_density_disk(extension));

      auto destination = session(settings("B128"));
      boot(*destination, "B128");
      destination->insert_media(0, written->image, std::string("saved.") + extension);
      type_text(*destination, "LOAD\"T\",8");
      press(*destination, "Return");
      REQUIRE(wait_for(*destination, 80, "READY.", 800));
      type_text(*destination, "RUN");
      press(*destination, "Return");
      REQUIRE(wait_for(*destination, 80, "42", 400));
      const auto text = screen(*destination, 80);
      INFO(text);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

TEST_CASE("CBM-II P500 lists a p500_flop disk (local)", "[cbm2]") {
  auto files = read_disk_files("p500_flop/p500_flop/burnin.zip");
  REQUIRE_FALSE(files.empty());
  host::MediaFile file = std::move(files[0]);
  for (auto& f : files) {
    if (f.name.ends_with(".d80")) {
      file = std::move(f);
    }
  }
  auto core = session(settings("P500"));
  boot(*core, "P500");
  core->insert_media(0, std::move(file.data), file.name, file.path);
  type_text(*core, "DIRECTORY");
  press(*core, "Return");
  REQUIRE(wait_for(*core, 40, "SETUP", 400));
  const auto text = screen(*core, 40);
  INFO(text);
  CHECK(text.find("PX") != std::string::npos);
  CHECK(text.find("SETUP") != std::string::npos);
}

TEST_CASE("CBM-II state round-trips with a disk mounted (local)", "[cbm2]") {
  auto files = read_disk_files("cbm2_flop/cbm2_flop/1001test.zip");
  REQUIRE_FALSE(files.empty());
  host::MediaFile file = std::move(files[0]);
  for (auto& f : files) {
    if (f.name.ends_with(".d80")) {
      file = std::move(f);
    }
  }
  auto core = session(settings("B128"));
  core->insert_media(0, std::move(file.data), file.name, file.path);
  boot(*core, "B128");
  type_text(*core, "LOAD\"VIEW BAM\",8");
  press(*core, "Return");
  REQUIRE(wait_for(*core, 80, "READY.", 200));
  const auto saved = core->save_state();
  const auto text = core->dump_state_text();
  run(*core, 20);
  core->load_state(saved);
  CHECK(core->save_state() == saved);
  CHECK(core->dump_state_text() == text);
}

// Commodore's own test of the low-profile board. It counts the CPU's cycles between two of the 6526's timer interrupts,
// so the memory's refresh has to be there, and compares the 6509's bank register with 0Fh.
TEST_CASE("CBM-II Burn-in finds nothing wrong with the B128 (local)", "[cbm2]") {
  auto files = read_disk_files("cbm2_flop/cbm2_flop/burnin.zip");
  REQUIRE_FALSE(files.empty());
  auto core = session(settings("B128"));
  boot(*core, "B128");
  core->insert_media(0, std::move(files[0].data), files[0].name, files[0].path);
  type_text(*core, "DLOAD\"*\"");
  press(*core, "Return");
  REQUIRE(wait_for(*core, 80, "READY.", 600));
  run(*core, 200);
  type_text(*core, "RUN");
  press(*core, "Return");
  REQUIRE(wait_for(*core, 80, "CYCLES: 1", 5000));
  const auto text = screen(*core, 80);
  INFO(text);
  CHECK(text.find("OK") != std::string::npos);
  CHECK(text.find("BAD") == std::string::npos);
  CHECK(text.find(" 0 A") == std::string::npos); // the line that tells where a byte was wrong
}

TEST_CASE("CBM-II serial ACIA prints direct writes", "[cbm2][printer]") {
  auto sync = settings("B128");
  sync.set("printer", true);
  auto core = session(sync);
  const std::vector<std::uint8_t> code{
      0xA9, 0x48, 0x8D, 0x00, 0xDD, 0xA9, 0x69, 0x8D, 0x00, 0xDD, 0x60,
  };
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus(*core).poke(0x0800 + i, code[i]);
  }
  auto* debug = core->core().service<emu::Debuggable>();
  REQUIRE(debug->set_register("PC", 0x0800));
  const auto* printer = core->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string text;
  for (int frame = 0; frame < 3; ++frame) {
    run(*core, 1);
    text.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(text == "Hi");

  sync.set("printer", false);
  auto without_printer = session(sync);
  CHECK(without_printer->core().service<emu::Printer>() == nullptr);
}
