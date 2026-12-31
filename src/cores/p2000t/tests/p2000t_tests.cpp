// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Philips P2000T and P2000M core: both models boot their BASIC, answer a typed line, load a
// TOSEC .cas game through the ROM's CLOAD (accelerated and real time), save a program through CSAVE
// and load the recording back; the MDCR phase decoder and .cas waveform are checked directly; a run
// is deterministic and a savestate replays; the P2000M starts Disk BASIC and Philips' CP/M from their disks. Tests that
// need local files SKIP when they are absent.

#include "cores/p2000t/keyboard.h"
#include "cores/p2000t/machine.h"
#include "cores/p2000t/mdcr.h"
#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/binding.h"
#include "host/session.h"
#include "host/shelf/start_game.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local_root() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local";
}

std::filesystem::path firmware_dir() { return local_root() / "firmware" / "p2000t"; }

bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "p2000t_p2000.rom") &&
         std::filesystem::exists(firmware_dir() / "p2000t_basic.rom") &&
         std::filesystem::exists(firmware_dir() / "p2000t_p2000m_p2000.chr");
}

std::filesystem::path tosec_game(const char* folder, const char* file) {
  return local_root() / "p2000t" / "tosec-2025" / "Philips" / "P2000" / "Games" / folder / file;
}

std::filesystem::path space_attack() {
  const char* folder = "Space Attack (19xx)(-)(nl)";
  const char* file = "Space Attack (19xx)(-)(nl).cas";
  return tosec_game(folder, file);
}

std::filesystem::path snakeygame() {
  const char* folder = "Snakeygame (19xx)(NOS - Thomas Hofmeister)";
  const char* file = "Snakeygame (19xx)(NOS - Thomas Hofmeister).cas";
  return tosec_game(folder, file);
}

host::SessionOptions options() {
  const auto* f = cores::find_core("p2000t");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

std::unique_ptr<host::Session> boot(const std::string& model = "P2000T", const std::string& ram = "16K",
                                    bool accelerate = true, int tape_volume = 0) {
  const auto* f = cores::find_core("p2000t");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("ram", ram);
  sync.set("accelerate_loaders", accelerate);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("tape_volume", tape_volume);
  return std::make_unique<host::Session>(*f, sync, settings, options());
}

void run(host::Session& session, int frames, bool render = false) {
  const auto idle = session.make_input();
  emu::RunFlags flags;
  flags.render_video = render;
  flags.render_audio = render;
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle, flags);
  }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> domain_bytes(host::Session& session, std::string_view name) {
  auto* memory = session.core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  auto* domain = memory->find(name);
  REQUIRE(domain != nullptr);
  std::vector<std::uint8_t> out(static_cast<std::size_t>(domain->size()));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = domain->peek(i);
  }
  return out;
}

// The 2K video RAM as the video chip sees it.
std::vector<std::uint8_t> video_ram(host::Session& session) { return domain_bytes(session, "Video RAM"); }

// Whether the video RAM holds `text` as character codes (ASCII).
bool screen_has(host::Session& session, const std::string& text) {
  auto vram = video_ram(session);
  std::vector<std::uint8_t> needle(text.begin(), text.end());
  for (std::size_t i = 0; i + needle.size() <= vram.size(); ++i) {
    if (std::equal(needle.begin(), needle.end(), vram.begin() + static_cast<std::ptrdiff_t>(i))) {
      return true;
    }
  }
  return false;
}

// The visible 40-column text, one row a line, skipping teletext control codes.
std::string screen_text(host::Session& session) {
  auto vram = video_ram(session);
  std::string out;
  for (int row = 0; row < 24; ++row) {
    for (int col = 0; col < 40; ++col) {
      const std::uint8_t c = static_cast<std::uint8_t>(vram[static_cast<std::size_t>(row * 80 + col)] & 0x7F);
      out.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ');
    }
    out.push_back('\n');
  }
  return out;
}

// Presses keys together for a few frames (a shift goes down a frame before the rest, as the ROM
// scans the shift row after the others).
void press(host::Session& session, std::initializer_list<std::string> names, int frames = 4) {
  emu::RunFlags plain;
  plain.render_video = false;
  plain.render_audio = false;
  auto shift = session.make_input();
  bool shift_down = false;
  for (const auto& name : names) {
    if (name == "Key Shift" || name == "Key Right Shift") {
      const auto button = session.controller().find_button(name);
      REQUIRE(button.has_value());
      shift.set_pressed(*button, true);
      shift_down = true;
    }
  }
  if (shift_down) {
    session.run_frame(shift, plain);
  }
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, plain);
  }
  for (int i = 0; i < 4; ++i) {
    session.run_frame(session.make_input(), plain);
  }
}

void type_text(host::Session& session, const std::string& text) {
  for (const char c : text) {
    if (c == ' ') {
      press(session, {"Key Space"});
    } else if (c == '\n') {
      press(session, {"Key Return"});
    } else if (c == '*') {
      press(session, {"Key Shift", "Key Colon"});
    } else if (c == '"') {
      press(session, {"Key Shift", "Key 2"});
    } else {
      press(session, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
    }
  }
}

int colour_pixels(host::Session& session, std::uint32_t rgb) {
  const auto v = session.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += (p & 0x00FFFFFFu) == rgb ? 1 : 0;
    }
  }
  return n;
}

// Boots to the prompt, inserts a tape and types CLOAD, then runs until the tape has stayed stopped
// for a while (the ROM stops and starts the motor between passes). Returns the frames taken.
int cload_tape(host::Session& session, const std::filesystem::path& tape, int limit, bool* started_out = nullptr) {
  run(session, 120);
  session.insert_media(1, read_file(tape), tape.filename().string());
  type_text(session, "cload\n");
  auto* deck = session.core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  bool started = false;
  int quiet = 0;
  for (int i = 0; i < limit; ++i) {
    run(session, 1);
    if (deck->playing()) {
      started = true;
      quiet = 0;
    } else if (started && ++quiet >= 40) {
      if (started_out != nullptr) {
        *started_out = true;
      }
      return i;
    }
  }
  if (started_out != nullptr) {
    *started_out = started;
  }
  return -1;
}

} // namespace

TEST_CASE("P2000T: the core is registered as Philips and offers its controls", "[p2000t]") {
  const auto* f = cores::find_core("p2000t");
  REQUIRE(f != nullptr);
  CHECK(f->info().maker == "Philips");
  CHECK(f->info().description.find("P2000T") != std::string::npos);
  CHECK(f->info().description.find("P2000M") != std::string::npos);
  const auto& schema = f->sync_schema();
  const auto* model_field = schema.find("model");
  const auto* ram_field = schema.find("ram");
  REQUIRE(model_field != nullptr);
  REQUIRE(ram_field != nullptr);
  const emu::SettingsValues defaults(schema);
  CHECK(defaults.get_string("model") == "P2000T");
  CHECK(defaults.get_string("ram") == "16K");
  const auto has_option = [](const emu::SettingField& field, std::string_view value) {
    return std::any_of(field.options.begin(), field.options.end(),
                       [&](const emu::SettingOption& o) { return o.value == value; });
  };
  for (const char* option : {"16K", "32K", "48K", "64K", "80K", "102K"}) {
    CHECK(has_option(*ram_field, option));
  }
  CHECK(has_option(*model_field, "P2000T"));
  CHECK(has_option(*model_field, "P2000M"));
}

TEST_CASE("P2000T: every model boots to its prompt and shows the frame rate (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  for (const char* model : {"P2000T", "P2000M"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      CHECK(session->core().refresh_rate() == Rational{50, 1});
      run(*session, 120, true);
      CHECK(session->core().counters().frame == 120);
      INFO(screen_text(*session));
      CHECK(screen_has(*session, "Ok"));
      const auto v = session->core().video();
      if (std::string_view(model) == "P2000T") {
        CHECK(v.width == 768);
        CHECK(v.height == 576);
        CHECK(v.virtual_width == 768);
        CHECK(v.virtual_height == 576);
        // The 40 x 24 teletext sits in the black border.
        CHECK((v.row(0)[0] & 0x00FFFFFFu) == 0);
        CHECK(colour_pixels(*session, 0x00FFFFu) > 100);  // cyan headings
        CHECK(colour_pixels(*session, 0xFFFF00u) > 100);  // yellow version/free line
      } else {
        CHECK(v.width == 768);
        CHECK(v.height == 312);
        CHECK(v.virtual_width == 768);
        CHECK(v.virtual_height == 576);
        CHECK((v.row(0)[0] & 0x00FFFFFFu) == 0);
        CHECK(colour_pixels(*session, 0xFFFFFFu) > 100);  // monochrome white text
      }
    }
  }
}

TEST_CASE("P2000T: the prompt answers a typed line on every model (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  for (const char* model : {"P2000T", "P2000M"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 120);
      INFO(screen_text(*session));
      REQUIRE(screen_has(*session, "Ok"));
      type_text(*session, "PRINT 6*7\n");
      run(*session, 40);
      INFO(screen_text(*session));
      CHECK(screen_has(*session, "42"));
    }
  }
}

TEST_CASE("P2000T: the RAM options boot and expose the fitted memory (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  const struct {
    const char* option;
    std::size_t bytes;
    bool has_extension;
    bool has_banks;
  } kOptions[] = {{"16K", 16384, false, false}, {"32K", 32768, true, false},
                  {"48K", 49152, true, true},  {"64K", 65536, true, true},
                  {"80K", 81920, true, true},  {"102K", 104448, true, true}};
  for (const auto& option : kOptions) {
    DYNAMIC_SECTION(option.option) {
      auto session = boot("P2000T", option.option);
      run(*session, 60);
      auto* memory = session->core().service<emu::MemoryDomains>();
      REQUIRE(memory != nullptr);
      auto* bus = memory->find("System Bus");
      auto* ram = memory->find("RAM");
      REQUIRE(bus != nullptr);
      REQUIRE(ram != nullptr);
      CHECK(ram->size() == option.bytes);
      bus->poke(0x6000, 0xA5);
      CHECK(bus->peek(0x6000) == 0xA5);
      bus->poke(0x9FFF, 0x5A);
      CHECK(bus->peek(0x9FFF) == 0x5A);
      bus->poke(0xA000, 0x3C);
      CHECK((bus->peek(0xA000) == 0x3C) == option.has_extension);
      bus->poke(0xE000, 0xC3);
      CHECK((bus->peek(0xE000) == 0xC3) == option.has_banks);
      // Open bus reads &FF beyond the fitted RAM.
      if (!option.has_extension) {
        CHECK(bus->peek(0xA000) == 0xFF);
        CHECK(bus->peek(0xFFFF) == 0xFF);
      } else if (!option.has_banks) {
        CHECK(bus->peek(0xE000) == 0xFF);
      }
    }
  }
}

TEST_CASE("P2000T: 600 frames give 12 seconds of audio (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto session = boot();
  const auto idle = session->make_input();
  emu::RunFlags flags;
  flags.render_video = false;
  flags.render_audio = true;
  std::uint64_t total_frames = 0;
  for (int i = 0; i < 600; ++i) {
    session->run_frame(idle, flags);
    total_frames += static_cast<std::uint64_t>(session->core().audio().frames());
  }
  // 50 frames a second at 48 kHz: 960 samples a frame, 576,000 in 600 frames (12 s).
  CHECK(session->core().audio().frames() == 960);
  CHECK(total_frames == 576'000);
}

TEST_CASE("P2000T: cassette monitor audio follows the cosmetic setting", "[p2000t]") {
  devices::TapeBlock wave;
  for (int i = 0; i < 100; ++i) {
    wave.add_period(294, (i & 1) != 0);
  }

  const auto energy = [&](int tape_volume) {
    cores::p2000t::Config config;
    config.monitor_rom.assign(0x1000, 0);
    config.basic_rom.assign(0x4000, 0);
    config.tape_volume = tape_volume;
    cores::p2000t::Machine machine(std::move(config));
    machine.load_tape({wave});
    machine.mdcr().manual_play(0);
    std::int64_t out = 0;
    for (int frame = 0; frame < 4; ++frame) {
      machine.execute_frame(false);
      for (const std::int16_t sample : machine.end_audio_frame()) {
        out += std::abs(static_cast<int>(sample));
      }
    }
    return out;
  };

  CHECK(energy(0) == 0);
  CHECK(energy(100) > 0);
}

TEST_CASE("P2000T: cassette monitor setting does not enter machine state (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto off = boot("P2000T", "16K", true, 0);
  auto on = boot("P2000T", "16K", true, 100);
  run(*off, 20);
  run(*on, 20);
  CHECK(off->save_state() == on->save_state());
}

TEST_CASE("P2000T: a run is deterministic and a state replays (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto a = boot();
  run(*a, 80, true);
  const auto state = a->save_state();
  run(*a, 80, true);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 160, true);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 80, true);
  CHECK(c->digest() == expected);
}

TEST_CASE("P2000T: MDCR decodes the .cas waveform and moves both ways (local)", "[p2000t][local]") {
  if (!std::filesystem::exists(space_attack())) {
    SKIP("The TOSEC P2000 tape is not in tests/data/local/p2000t");
  }
  const auto image = read_file(space_attack());
  const auto blocks = cores::p2000t::read_p2000t_cas(image, "space.cas");
  REQUIRE(blocks.size() == 11);
  CHECK(blocks.front().info.front().second.find("Space") != std::string::npos);

  // Ahead, the .cas waveform's first mark, sync byte and header as the MDCR's read lines present
  // them (the monitor ROM samples port &20 bit 7 = the transmitted bit).
  std::string expected;
  auto append_bits = [&](const std::vector<std::uint8_t>& bytes) {
    for (const std::uint8_t b : bytes) {
      for (int i = 0; i < 8; ++i) {
        expected.push_back(((b >> i) & 1) != 0 ? '1' : '0');
      }
    }
  };
  append_bits({0xAA, 0x00, 0x00, 0xAA});
  append_bits({0xAA});
  append_bits(std::vector<std::uint8_t>(image.begin() + 0x30, image.begin() + 0x50));

  cores::p2000t::Mdcr mdcr;
  mdcr.load(blocks, 0);
  mdcr.fwd(1, 0);
  std::string got;
  bool last_rdc = false;
  for (std::int64_t t = 0; t <= 60'000'000 && got.size() < expected.size(); t += 588) {
    const auto v = mdcr.port_input(t);
    const bool rdc = (v & 0x40) != 0;
    if (rdc != last_rdc) {
      last_rdc = rdc;
      got.push_back((v & 0x80) != 0 ? '1' : '0');
    }
  }
  CHECK(got == expected);

  // Position, recording and reverse transport.
  mdcr.load(blocks, 0);
  mdcr.fwd(1, 0);
  mdcr.advance_to(35'000'000); // one second on the tape
  CHECK(mdcr.position_seconds() > 0.9);
  CHECK(mdcr.position_seconds() < 1.1);
  CHECK(mdcr.motor_on());
  const double forward = mdcr.position_seconds();
  mdcr.rev(1, 35'000'000);
  mdcr.advance_to(35'000'000 + 17'500'000); // half a second backwards
  CHECK(mdcr.motor_on());
  CHECK(mdcr.position_seconds() < forward - 0.4);
  CHECK(mdcr.position_seconds() > forward - 0.6);
  mdcr.manual_rewind(52'500'000);
  CHECK(mdcr.position_seconds() == 0.0);
}

TEST_CASE("P2000T: CLOAD loads a TOSEC .cas game and it shows its title (local)", "[p2000t][local]") {
  if (!have_roms() || !std::filesystem::exists(space_attack())) {
    SKIP("The P2000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto session = boot(); // accelerated loaders (the default)
  session->insert_media(1, read_file(space_attack()), space_attack().filename().string());
  run(*session, 1400, true);
  // The game's title screen: large cyan "SPACE ATTACK" letters with a yellow/white menu.
  CHECK(colour_pixels(*session, 0x00FFFFu) > 10000);
  CHECK(colour_pixels(*session, 0xFFFF00u) > 100);
  CHECK(colour_pixels(*session, 0xFFFFFFu) > 100);
}

TEST_CASE("P2000T: accelerated loading gives the same memory as real time (local)", "[p2000t][local]") {
  if (!have_roms() || !std::filesystem::exists(snakeygame())) {
    SKIP("The P2000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto fast = boot("P2000T", "16K", true);
  bool fast_started = false;
  const int fast_frames = cload_tape(*fast, snakeygame(), 1200, &fast_started);
  INFO(screen_text(*fast));
  REQUIRE(fast_started);
  REQUIRE(fast_frames > 0);
  const auto fast_ram = domain_bytes(*fast, "RAM");
  const auto fast_vram = video_ram(*fast);

  auto real = boot("P2000T", "16K", false);
  bool real_started = false;
  const int real_frames = cload_tape(*real, snakeygame(), 1600, &real_started);
  INFO(screen_text(*real));
  REQUIRE(real_started);
  REQUIRE(real_frames > 0);
  const auto real_ram = domain_bytes(*real, "RAM");
  const auto real_vram = video_ram(*real);

  // The program's bytes (the .cas header at +0x30 gives the transfer address and file length; the
  // bytes are in the RAM domain at &6000 onwards) and the video RAM must be identical. (The
  // monitor's timeout counters and the stack scratch differ: acceleration changes how long the
  // polling loops took.)
  const auto image = read_file(snakeygame());
  REQUIRE(image.size() >= 0x34);
  const auto load_address = static_cast<std::uint16_t>(image[0x30] | (image[0x31] << 8));
  const auto file_length = static_cast<std::uint16_t>(image[0x32] | (image[0x33] << 8));
  REQUIRE(load_address >= 0x6000);
  const auto offset = static_cast<std::size_t>(load_address - 0x6000);
  REQUIRE(offset + file_length <= fast_ram.size());
  const auto program_range = [&](const std::vector<std::uint8_t>& ram) {
    const auto first = ram.begin() + static_cast<std::ptrdiff_t>(offset);
    return std::vector<std::uint8_t>(first, first + file_length);
  };
  const auto fast_program = program_range(fast_ram);
  const auto real_program = program_range(real_ram);
  CHECK(fast_program == real_program);
  CHECK(fast_vram == real_vram);
  CHECK(fast_frames < real_frames);
}

TEST_CASE("P2000T: LPRINT goes to the printer, and saving to tape doesn't (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto session = boot();
  run(*session, 120);
  auto* printer = session->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  const auto printed_after_return = [&](int frames) {
    auto input = session->make_input();
    input.set_pressed(*session->controller().find_button("Key Return"), true);
    std::string out;
    for (int frame = 0; frame < frames; ++frame) {
      session->run_frame(frame < 4 ? input : session->make_input());
      out.append(printer->printed().begin(), printer->printed().end());
    }
    return out;
  };
  type_text(*session, "lprint \"philips\" 6*7");
  CHECK(printed_after_return(100) == "philips 42 \r\n");
  type_text(*session, "10 lprint 5\n");
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  session->core().service<emu::MediaBay>()->insert(1, blank->image, "blank." + blank->extension);
  type_text(*session, "csave \"test\"");
  CHECK(printed_after_return(900).empty());
}

TEST_CASE("P2000T: CSAVE records a tape that loads back (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto session = boot();
  run(*session, 120);
  type_text(*session, "10 print 6*7\n");
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  bay->insert(1, blank->image, "blank." + blank->extension);
  REQUIRE(deck->loaded());
  type_text(*session, "csave \"test\"\n");
  run(*session, 900);
  INFO(screen_text(*session));
  REQUIRE_FALSE(screen_has(*session, "Cassette fout"));
  const auto current = bay->current(1);
  REQUIRE(current.has_value());
  const auto written = bay->written(1, *current);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  REQUIRE(written->image.size() > 32);
  const auto blocks = devices::read_csw(written->image);
  REQUIRE_FALSE(blocks.empty());
  CHECK(blocks.front().periods.size() > 100);

  // A fresh machine loads the recording back through the ROM's CLOAD and runs the program.
  auto second = boot();
  run(*second, 120);
  auto* bay2 = second->core().service<emu::MediaBay>();
  REQUIRE(bay2 != nullptr);
  bay2->insert(1, written->image, "saved." + written->extension);
  type_text(*second, "cload\n");
  auto* deck2 = second->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck2 != nullptr);
  bool started = false;
  int quiet = 0;
  int finished_frames = -1;
  for (int i = 0; i < 1200; ++i) {
    run(*second, 1);
    if (deck2->playing()) {
      started = true;
      quiet = 0;
    } else if (started && ++quiet >= 40) {
      finished_frames = i;
      break;
    }
  }
  INFO(screen_text(*second));
  REQUIRE(started);
  REQUIRE(finished_frames >= 0);
  run(*second, 30);
  type_text(*second, "run\n");
  run(*second, 60);
  INFO(screen_text(*second));
  CHECK(screen_has(*second, "42"));
}

TEST_CASE("P2000M: the attribute RAM colours the 80-column display (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto session = boot("P2000M");
  run(*session, 60, true);
  auto* memory = session->core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  auto* bus = memory->find("System Bus");
  REQUIRE(bus != nullptr);
  CHECK(memory->find("Attribute RAM") != nullptr);
  const int before = colour_pixels(*session, 0xFFFFFFu);
  // A cell in an empty row, reversed (white background, black glyph) by attribute bit 3.
  bus->poke(0x5000 + 20 * 80, 'A');
  bus->poke(0x5800 + 20 * 80, 0x08);
  run(*session, 1, true);
  CHECK(colour_pixels(*session, 0xFFFFFFu) > before + 30);
  // An underlined cell (attribute bit 1) adds a white underline row.
  bus->poke(0x5000 + 21 * 80, 'B');
  bus->poke(0x5800 + 21 * 80, 0x02);
  const int before_underline = colour_pixels(*session, 0xFFFFFFu);
  run(*session, 1, true);
  CHECK(colour_pixels(*session, 0xFFFFFFu) > before_underline);
}


TEST_CASE("P2000T: keyboard keys, on-screen rows and default bindings (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto session = boot();
  const auto& controller = session->controller();
  for (const auto& key : cores::p2000t::keys()) {
    CHECK(controller.find_button(key.control).has_value());
  }
  for (const char* control : {"Reset", "Power", "NMI", "Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block",
                              "Prev Tape Block", "Record Tape"}) {
    CHECK(controller.find_button(control).has_value());
  }
  const auto osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  CHECK(rows.size() == 5);
  REQUIRE(rows.size() == 5);
  // The real rows: a wide space bar, a wide Return and shifts, and the keypad's own keys.
  const auto key_width = [&](std::string_view name) {
    for (const auto& row : rows) {
      for (const auto& cap : row.keys) {
        if (cap.control == name) {
          return cap.width;
        }
      }
    }
    return 0.0f;
  };
  CHECK(key_width("Key Space") >= 5.0f);
  CHECK(key_width("Key Return") >= 1.5f);
  CHECK(key_width("Key Shift") >= 1.5f);
  CHECK(key_width("Key Right Shift") >= 1.5f);
  CHECK(key_width("Key A") > 0.0f);
  for (const auto& row : rows) {
    for (const auto& cap : row.keys) {
      if (!cap.control.empty()) {
        CHECK(controller.find_button(cap.control).has_value());
      }
    }
  }
  const auto bindings = cores::find_core("p2000t")->default_bindings();
  for (const auto& [control, binding] : bindings) {
    INFO(control << " -> " << binding);
    CHECK(controller.find_button(control).has_value());
    CHECK_FALSE(host::Binding::parse(binding).empty());
  }
  for (const char* control : {"Key A", "Key Z", "Key 0", "Key 9", "Key Return", "Key Space", "Key Shift",
                              "Key Right Shift", "Key Colon", "Key Keypad 0"}) {
    CHECK(bindings.contains(control));
  }
}

TEST_CASE("P2000T: tape transport controls, CSW and WAV media (local)", "[p2000t][local]") {
  if (!have_roms() || !std::filesystem::exists(space_attack())) {
    SKIP("The P2000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto session = boot();
  run(*session, 120);
  auto* bay = session->core().service<emu::MediaBay>();
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  const auto image = read_file(space_attack());
  const auto index = bay->add(1, image, space_attack().filename().string());
  REQUIRE(bay->queue(1).size() == index + 1);
  bay->select(1, index);
  CHECK(deck->loaded());
  CHECK(deck->controls().play == "Play Tape");
  CHECK(deck->controls().record == "Record Tape");
  CHECK(deck->blocks().size() == 11);
  CHECK(deck->length_seconds() > 20.0);

  press(*session, {"Play Tape"});
  CHECK(deck->playing());
  press(*session, {"Stop Tape"});
  CHECK_FALSE(deck->playing());
  press(*session, {"Next Tape Block"});
  CHECK(deck->current_block() == 1);
  press(*session, {"Prev Tape Block"});
  CHECK(deck->current_block() == 0);
  CHECK(bay->seek(1, 3));
  CHECK(deck->current_block() == 3);

  // A CSW written from the .cas waveform is accepted by the tape slot.
  const auto blocks = cores::p2000t::read_p2000t_cas(image, "space.cas");
  const auto csw = devices::write_csw(blocks);
  const auto csw_index = bay->add(1, csw, "space.csw");
  bay->select(1, csw_index);
  CHECK(deck->loaded());
  CHECK(deck->length_seconds() > 20.0);

  // A simple PCM WAV is accepted too.
  std::vector<std::uint8_t> wav;
  const auto put32 = [&](std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
      wav.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
    }
  };
  const auto put16 = [&](std::uint16_t v) {
    wav.push_back(static_cast<std::uint8_t>(v & 0xFF));
    wav.push_back(static_cast<std::uint8_t>(v >> 8));
  };
  const auto text = [&](const char* t) {
    for (int i = 0; i < 4; ++i) {
      wav.push_back(static_cast<std::uint8_t>(t[i]));
    }
  };
  const std::uint32_t samples = 22050;
  text("RIFF");
  put32(36 + samples);
  text("WAVE");
  text("fmt ");
  put32(16);
  put16(1);
  put16(1);
  put32(22050);
  put32(22050);
  put16(1);
  put16(8);
  text("data");
  put32(samples);
  for (std::uint32_t i = 0; i < samples; ++i) {
    wav.push_back(((i / 9) % 2) == 0 ? 0xE0 : 0x20);
  }
  const auto wav_index = bay->add(1, wav, "tone.wav");
  bay->select(1, wav_index);
  CHECK(deck->loaded());
  CHECK(deck->length_seconds() > 0.5);

  // Record Tape arms the deck; Stop Tape disarms it.
  auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  const auto blank_index = bay->add(1, blank->image, "blank." + blank->extension);
  bay->select(1, blank_index);
  press(*session, {"Record Tape"});
  CHECK(deck->tape_recording());
  press(*session, {"Stop Tape"});
  CHECK_FALSE(deck->tape_recording());
}

TEST_CASE("P2000T: port &94 selects the 8K banks (local)", "[p2000t][local]") {
  if (!have_roms()) {
    SKIP("The P2000 firmware is not in tests/data/local/firmware/p2000t");
  }
  auto session = boot("P2000T", "48K");
  run(*session, 120);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  auto* ram = session->core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(bus != nullptr);
  REQUIRE(ram != nullptr);
  // DI; select bank 1, write 5A at E000; bank 0, write A5 at E000; bank 1, read E000 -> E001; loop.
  const std::vector<std::uint8_t> program = {
      0xF3, 0x3E, 0x01, 0xD3, 0x94, 0x3E, 0x5A, 0x32, 0x00, 0xE0, 0x3E, 0x00, 0xD3, 0x94,
      0x3E, 0xA5, 0x32, 0x00, 0xE0, 0x3E, 0x01, 0xD3, 0x94, 0x3A, 0x00, 0xE0, 0x32, 0x01,
      0xE0, 0x18, 0xFE};
  for (std::size_t i = 0; i < program.size(); ++i) {
    bus->poke(0x9000 + i, program[i]);
  }
  auto* debug = session->core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  // A frame may end in the middle of an instruction, which then goes on with its own idea of PC: try the next one.
  for (int attempt = 0; attempt < 20 && bus->peek(0xE001) != 0x5A; ++attempt) {
    REQUIRE(debug->set_register("PC", 0x9000));
    run(*session, 2);
  }
  CHECK(bus->peek(0xE000) == 0x5A);
  CHECK(ram->peek(0x8000) == 0xA5);
  CHECK(ram->peek(0xA000) == 0x5A);
  CHECK(ram->peek(0xA001) == 0x5A);
}

namespace {

// The P2000M with drives, a disk in the first with the cartridge it needs, and its loading typed.
struct DiskMachine {
  std::unique_ptr<host::Session> session;

  DiskMachine(const std::string& cpm_board, const std::filesystem::path& disk) {
    const auto* f = cores::find_core("p2000t");
    emu::SettingsValues sync(f->sync_schema());
    sync.set("model", std::string("P2000M"));
    sync.set("disks", std::string("two"));
    sync.set("cpm_board", cpm_board);
    session = std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), options());
    const std::vector<std::filesystem::path> files{disk};
    host::insert_game(*session, files);
    type(host::game_loading(*session, files), 1100);
  }

  void type(const std::string& script, int frames) {
    host::Typist typist(session->core(), "p2000t");
    typist.type(script);
    auto input = session->make_input();
    for (int frame = 0; frame < frames; ++frame) {
      typist.fill(input);
      session->run_frame(input);
    }
  }

  // Whether the 80-column picture shows this text.
  [[nodiscard]] bool shows(std::string_view text) {
    auto* domain = session->core().service<emu::MemoryDomains>()->find("Video RAM");
    REQUIRE(domain != nullptr);
    std::string screen;
    for (std::uint64_t i = 0; i < domain->size(); ++i) {
      screen.push_back(static_cast<char>(domain->peek(i) & 0x7F));
    }
    return screen.find(text) != std::string::npos;
  }
};

std::filesystem::path local_disk(const char* name) { return local_root() / "p2000t" / "disks" / name; }

} // namespace

TEST_CASE("P2000M with its drives: Disk BASIC starts, lists another disk and saves on it (local)",
          "[p2000t][p2000disk]") {
  const auto disk = local_disk("diskbasic.hfe");
  if (!have_roms() || !std::filesystem::exists(disk) || !std::filesystem::exists(firmware_dir() / "Basic-24.bin")) {
    SKIP("Disk BASIC's disk or cartridge isn't here");
  }
  DiskMachine machine("none", disk);
  CHECK(machine.shows("PHILIPS DISK BASIC"));
  machine.type("PRINT 6*7\n", 200);
  CHECK(machine.shows("42"));

  // Its disk holds only the system: another goes in for the programs.
  constexpr std::size_t kDrive = 2;
  const auto files = local_disk("volorg.dsk");
  if (!std::filesystem::exists(files)) {
    SKIP("The disk of BASIC programs isn't here");
  }
  std::ifstream in(files, std::ios::binary);
  std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  machine.session->remove_media(kDrive, 0);
  machine.session->insert_media(kDrive, image, "volorg.dsk");
  machine.type("FILES\n", 500);
  CHECK(machine.shows("VOLINFO"));

  // Its first byte is &F3, by which Disk BASIC knows a disk that nothing may be saved on.
  image[0] = 0;
  machine.session->remove_media(kDrive, 0);
  machine.session->insert_media(kDrive, image, "volorg.dsk");
  machine.type("RESET\n~200NEW\n10 PRINT 6*7000\nSAVE \"ANSWER\"\n", 1000);
  CHECK_FALSE(machine.shows("error"));
  machine.type("NEW\nLOAD \"ANSWER\"\n~300RUN\n", 500);
  CHECK(machine.shows("42000"));
}

TEST_CASE("P2000M with the CP/M board: Philips' CP/M starts from its disk (local)", "[p2000t][p2000disk]") {
  const auto disk = local_disk("mcpm_system.bin");
  if (!have_roms() || !std::filesystem::exists(disk) || !std::filesystem::exists(firmware_dir() / "MCPM.bin")) {
    SKIP("Philips' CP/M disk or cartridge isn't here");
  }
  DiskMachine machine("cpm", disk);
  CHECK(machine.shows("CP/M"));
  machine.type("DIR\n", 300);
  CHECK(machine.shows("PIP"));

  machine.type("PIP NEWFILE.COM=STAT.COM\n", 1200);
  const auto middle = machine.session->save_state();
  machine.type("DIR\n", 300);
  CHECK(machine.shows("NEWFILE"));
  const auto digest = machine.session->digest();
  machine.session->load_state(middle);
  machine.type("DIR\n", 300);
  CHECK(machine.session->digest() == digest);
  constexpr std::size_t kDrive = 2;
  const auto written = machine.session->core().service<emu::MediaBay>()->written(kDrive, 0);
  REQUIRE(written);
  CHECK(written->image.size() == 143'360);
  constexpr std::string_view kName = "NEWFILE COM";
  CHECK_FALSE(std::ranges::search(written->image, kName).empty());
}
