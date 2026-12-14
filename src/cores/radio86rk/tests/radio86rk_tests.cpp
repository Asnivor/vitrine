// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Radio-86RK core: each model boots to its monitor (local firmware), the keyboard types into
// the monitor, BASIC loaded from tape answers a typed line, states round-trip and replay
// deterministically.

#include "cores/radio86rk/radio86rk.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kRoot = std::filesystem::path(VITRINE_SOURCE_DIR);

std::vector<std::string> firmware_ids(const std::string& model) {
  if (model == "Radio-86RK 16K") {
    return {"radio86rk.bios16", "radio86rk.chargen"};
  }
  if (model == "Mikrosha") {
    return {"mikrosha.bios", "mikrosha.chargen"};
  }
  if (model == "Apogey BK-01") {
    return {"apogee.bios", "apogee.chargen"};
  }
  return {"radio86rk.bios", "radio86rk.chargen"};
}

std::unique_ptr<host::Session> boot(const std::string& model = "Radio-86RK", bool accelerate = true) {
  const auto* factory = cores::find_core("radio86rk");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", kRoot / "firmware");
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  for (const auto& id : firmware_ids(model)) {
    if (!options.firmware(id)) {
      SKIP("Missing local firmware " << id << " for " << model);
    }
  }
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  sync.set("accelerate", accelerate);
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(idle);
  }
}

void press_button(host::Session& session, const std::string& name, int frames = 4) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
  input.clear();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

void press(host::Session& session, std::initializer_list<std::string> names, int frames = 4) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
  input.clear();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

void tap(host::Session& session, const std::string& name, int hold = 3, int gap = 3) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < hold; ++frame) {
    session.run_frame(input);
  }
  input.clear();
  for (int frame = 0; frame < gap; ++frame) {
    session.run_frame(input);
  }
}

std::uint8_t peek(host::Session& session, std::uint16_t address) {
  return session.core().service<emu::MemoryDomains>()->find("System Bus")->peek(address);
}

std::string screen_text(host::Session& session, const std::string& model) {
  const std::uint16_t base = model == "Apogey BK-01" ? 0xE1D0 : model == "Radio-86RK 16K" ? 0x36D0 : 0x76D0;
  std::string text;
  for (int row = 0; row < 30; ++row) {
    for (int col = 0; col < 78; ++col) {
      const std::uint8_t value = peek(session, static_cast<std::uint16_t>(base + row * 78 + col));
      text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
    }
    text += '\n';
  }
  return text;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::size_t slot_of(host::Session& session, std::string_view id) {
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  for (std::size_t index = 0; index < slots.size(); ++index) {
    if (slots[index].id == id) {
      return index;
    }
  }
  FAIL("no media slot " << id);
}

void insert_tape(host::Session& session, const std::filesystem::path& path) {
  const auto slot = slot_of(session, "tape");
  auto image = read_file(path);
  session.insert_media(slot, std::move(image), path.filename().string(), path.string());
}

void type(host::Session& session, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      tap(session, "Key Enter");
    } else if (c == ' ') {
      tap(session, "Key Space");
    } else if (c == '*') {
      auto input = session.make_input();
      input.set_pressed(*session.controller().find_button("Key Shift"), true);
      input.set_pressed(*session.controller().find_button("Key Colon"), true);
      for (int frame = 0; frame < 4; ++frame) {
        session.run_frame(input);
      }
      input.clear();
      for (int frame = 0; frame < 4; ++frame) {
        session.run_frame(input);
      }
    } else if (c == ',') {
      tap(session, "Key Comma");
    } else if (c == '.') {
      tap(session, "Key Period");
    } else if (c == '-') {
      tap(session, "Key Minus");
    } else if (c == '/') {
      tap(session, "Key Slash");
    } else if (c == ':') {
      tap(session, "Key Colon");
    } else if (c == ';') {
      tap(session, "Key Semicolon");
    } else if (c >= 'a' && c <= 'z') {
      tap(session, std::string("Key ") + static_cast<char>(c - 'a' + 'A'));
    } else {
      tap(session, std::string("Key ") + c);
    }
  }
}

} // namespace

TEST_CASE("Radio-86RK models boot to their monitor prompt (local)", "[radio86rk][local]") {
  for (const std::string model : {"Radio-86RK", "Radio-86RK 16K", "Mikrosha", "Apogey BK-01"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 150);
      const auto text = screen_text(*session, model);
      INFO(text);
      if (model == "Radio-86RK" || model == "Radio-86RK 16K") {
        REQUIRE(text.find("radio-86rk") != std::string::npos);
        CHECK(text.find("-->") != std::string::npos);
      } else if (model == "Mikrosha") {
        REQUIRE(text.find("mikro") != std::string::npos);
        CHECK(text.find("->") != std::string::npos);
      } else {
        REQUIRE(text.find("apogej") != std::string::npos);
        CHECK(text.find("=>") != std::string::npos);
      }
    }
  }
}

TEST_CASE("Radio-86RK monitor answers a typed command (local)", "[radio86rk][local]") {
  auto session = boot("Radio-86RK");
  run(*session, 150);
  type(*session, "D 7600,7610\n");
  run(*session, 80);
  const auto text = screen_text(*session, "Radio-86RK");
  INFO(text);
  CHECK(text.find("D 7600,7610") != std::string::npos);
  CHECK(text.find("7600 ") != std::string::npos);
  CHECK(text.find("7610 ") != std::string::npos);
}

namespace {

void wait_loaded(host::Session& session, std::uint16_t address, const std::vector<std::uint8_t>& expected,
                 int max_frames = 500) {
  const auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
  for (int frame = 0; frame < max_frames; ++frame) {
    bool same = true;
    for (std::size_t i = 0; i < expected.size(); ++i) {
      if (bus->peek(static_cast<std::uint64_t>(address) + i) != expected[i]) {
        same = false;
        break;
      }
    }
    if (same) {
      return;
    }
    const auto idle = session.make_input();
    session.run_frame(idle);
  }
}

std::filesystem::path basic_path(const std::string& model) {
  if (model == "Mikrosha") {
    return kLocal / "radio86rk/tosec-2025/Radio-86RK/Mikrosha/Various/Mikrosha Basic (19xx)(-)/"
                    "Mikrosha Basic (19xx)(-).rkm";
  }
  if (model == "Apogey BK-01") {
    return kLocal / "radio86rk/tosec-2025/Radio-86RK/Apogej BK-01/Various/Apogej Basic (19xx)(-)/"
                    "Apogej Basic (19xx)(-).rka";
  }
  return kLocal / "radio86rk/tosec-2025/Radio-86RK/Radio-86RK/Various/Radio-86RK Basic (19xx)(-)/"
                  "Radio-86RK Basic (19xx)(-).rkr";
}

} // namespace

TEST_CASE("Radio-86RK BASIC answers PRINT 6*7 with 42 on every model (local)", "[radio86rk][local]") {
  for (const std::string model : {"Radio-86RK", "Radio-86RK 16K", "Mikrosha", "Apogey BK-01"}) {
    DYNAMIC_SECTION(model) {
      const auto path = basic_path(model);
      if (!std::filesystem::exists(path)) {
        SKIP("Missing local BASIC tape for " << model);
      }
      auto session = boot(model);
      run(*session, 150);
      insert_tape(*session, path);
      press_button(*session, "Play Tape", 3);
      type(*session, "I\n");
      run(*session, 900);
      const auto loaded = screen_text(*session, model);
      INFO(loaded);
      REQUIRE(loaded.find("0000") != std::string::npos);
      type(*session, "G 0\n");
      run(*session, 90);
      type(*session, "PRINT 6*7\n");
      run(*session, 120);
      const auto text = screen_text(*session, model);
      INFO(text);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

TEST_CASE("Radio-86RK states round-trip and replay deterministically (local)", "[radio86rk][local]") {
  auto session = boot("Radio-86RK");
  run(*session, 80);
  const auto state = session->save_state();
  run(*session, 40);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 40);
  CHECK(session->digest() == expected);
  session->load_state(state);
  run(*session, 5);
  const auto after = session->digest();
  session->load_state(state);
  run(*session, 5);
  CHECK(session->digest() == after);
}

TEST_CASE("Radio-86RK media slots take the RK and other tape formats (local)", "[radio86rk][local]") {
  const auto tiny = kLocal / "radio86rk/tosec-2025/Radio-86RK/Radio-86RK/Various/ZZZ-UNK-constmag/ZZZ-UNK-constmag.rkr";
  const auto mikro = kLocal / "radio86rk/tosec-2025/Radio-86RK/Mikrosha/Various/Mikrosha Basic (19xx)(-)/"
                            "Mikrosha Basic (19xx)(-).rkm";
  const auto apog = kLocal / "radio86rk/tosec-2025/Radio-86RK/Apogej BK-01/Various/Apogej Basic (19xx)(-)/"
                           "Apogej Basic (19xx)(-).rka";
  if (!std::filesystem::exists(tiny) || !std::filesystem::exists(mikro) || !std::filesystem::exists(apog)) {
    SKIP("Missing local RK tapes");
  }
  auto session = boot("Radio-86RK");
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slot = slot_of(*session, "tape");
  const auto rkr = read_file(tiny);
  session->insert_media(slot, rkr, tiny.filename().string());
  CHECK(bay->inserted(slot) == tiny.filename().string());
  CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());
  session->eject_media(slot);
  session->insert_media(slot, read_file(mikro), mikro.filename().string());
  CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());
  session->eject_media(slot);
  session->insert_media(slot, read_file(apog), apog.filename().string());
  CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());

  // A synthetic GAM image (no sync byte), a CSW made from an RK image, and a WAV.
  session->eject_media(slot);
  session->insert_media(slot, {0x00, 0x01}, "test.gam");
  CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());
  session->eject_media(slot);
  const auto blocks = vitrine::devices::read_rk_cas(rkr, vitrine::devices::RkFormat::Rk20);
  const auto csw = vitrine::devices::write_csw(blocks);
  session->insert_media(slot, csw, "test.csw");
  CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());
  session->eject_media(slot);
  // A minimal PCM WAV: 8 mono 8-bit samples.
  std::vector<std::uint8_t> wav = {'R', 'I', 'F', 'F', 44, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
                                   16, 0, 0, 0, 1, 0, 1, 0, 0x40, 0x1f, 0, 0, 0x40, 0x1f, 0, 0, 1, 0, 8, 0,
                                   'd', 'a', 't', 'a', 8, 0, 0, 0, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80};
  session->insert_media(slot, wav, "test.wav");
  CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());
}

TEST_CASE("Radio-86RK accelerated tape loading gives the same memory as real time (local)", "[radio86rk][local]") {
  const auto path = kLocal / "radio86rk/tosec-2025/Radio-86RK/Radio-86RK/Various/ZZZ-UNK-constmag/ZZZ-UNK-constmag.rkr";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local constmag tape");
  }
  const auto image = read_file(path);
  REQUIRE(image.size() > 9);
  const std::uint16_t start = static_cast<std::uint16_t>((image[0] << 8) | image[1]);
  const std::uint16_t end = static_cast<std::uint16_t>((image[2] << 8) | image[3]);
  const std::size_t length = static_cast<std::size_t>(end - start + 1);
  const std::vector<std::uint8_t> expected(image.begin() + 4, image.begin() + 4 + static_cast<std::ptrdiff_t>(length));

  auto load = [&](bool accelerate) {
    auto session = boot("Radio-86RK", accelerate);
    run(*session, 150);
    insert_tape(*session, path);
    press_button(*session, "Play Tape", 3);
    type(*session, "I\n");
    wait_loaded(*session, start, expected, accelerate ? 120 : 400);
    std::vector<std::uint8_t> loaded;
    for (std::size_t i = 0; i < length; ++i) {
      loaded.push_back(peek(*session, static_cast<std::uint16_t>(start + i)));
    }
    return std::make_pair(std::move(session), std::move(loaded));
  };
  auto [fast_session, fast] = load(true);
  auto [real_session, real] = load(false);
  CHECK(fast == expected);
  CHECK(real == expected);
  CHECK(fast == real);
}

TEST_CASE("Radio-86RK debug services and hooks (local)", "[radio86rk][local]") {
  auto session = boot("Radio-86RK");
  auto* domains = session->core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  CHECK(domains->find("System Bus") != nullptr);
  CHECK(domains->find("RAM") != nullptr);
  CHECK(domains->main_memory() != nullptr);
  auto* dbg = session->core().service<emu::Debuggable>();
  REQUIRE(dbg != nullptr);
  bool has_pc = false;
  for (const auto& r : dbg->registers()) {
    has_pc = has_pc || r.name == "PC";
  }
  CHECK(has_pc);
  auto* dis = session->core().service<emu::Disassembler>();
  REQUIRE(dis != nullptr);
  CHECK(dis->cpu_name() == "8080");
  CHECK_FALSE(dis->disassemble(0).text.empty());

  auto* tracer = session->core().service<emu::Tracer>();
  REQUIRE(tracer != nullptr);
  CHECK_FALSE(tracer->trace_header().empty());
  auto* hooks = session->core().service<emu::ExecHooks>();
  REQUIRE(hooks != nullptr);
  int traces = 0, executes = 0, steps = 0, ram_accesses = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& line) {
    if (!line.disassembly.empty()) {
      ++traces;
    }
  });
  hooks->set_exec_hook([&](std::uint64_t) { ++executes; });
  hooks->set_step_hook([&](const emu::ExecHooks::Step&) {
    ++steps;
    return true;
  });
  hooks->set_ram_access_hook([&](std::uint64_t, bool) { ++ram_accesses; });
  run(*session, 5);
  CHECK(traces > 0);
  CHECK(executes > 0);
  CHECK(steps > 0);
  CHECK(ram_accesses > 0);
}

TEST_CASE("Radio-86RK records a tape with O and loads it back with I (local)", "[radio86rk][local]") {
  auto session = boot("Radio-86RK", true);
  run(*session, 150);
  auto* deck_status = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck_status != nullptr);
  const auto blank = deck_status->blank_tape();
  REQUIRE(blank.has_value());
  const auto slot = slot_of(*session, "tape");
  session->insert_media(slot, blank->image, "blank.csw");
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  std::vector<std::uint8_t> pattern(16);
  for (std::size_t i = 0; i < pattern.size(); ++i) {
    pattern[i] = static_cast<std::uint8_t>(0xA0 + i);
    bus->poke(0x3000 + i, pattern[i]);
  }
  type(*session, "O 3000,300F");
  // RECORD and Enter together: the monitor's output starts as the recorder starts.
  auto input = session->make_input();
  input.set_pressed(*session->controller().find_button("Record Tape"), true);
  input.set_pressed(*session->controller().find_button("Key Enter"), true);
  for (int frame = 0; frame < 4; ++frame) {
    session->run_frame(input);
  }
  input.clear();
  for (int frame = 0; frame < 4; ++frame) {
    session->run_frame(input);
  }
  run(*session, 200);
  press_button(*session, "Record Tape", 3);
  auto* bay = session->core().service<emu::MediaBay>();
  const auto current = bay->current(slot);
  REQUIRE(current.has_value());
  const auto written = bay->written(slot, *current);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");

  for (std::size_t i = 0; i < pattern.size(); ++i) {
    bus->poke(0x3000 + i, 0);
  }
  session->eject_media(slot);
  session->insert_media(slot, written->image, "recorded.csw");
  press_button(*session, "Play Tape", 3);
  type(*session, "I\n");
  wait_loaded(*session, 0x3000, pattern, 500);
  for (std::size_t i = 0; i < pattern.size(); ++i) {
    CHECK(peek(*session, static_cast<std::uint16_t>(0x3000 + i)) == pattern[i]);
  }
}

TEST_CASE("Radio-86RK audio runs at the frame rate and the Apogey's timer sounds (local)", "[radio86rk][local]") {
  auto session = boot("Radio-86RK");
  const auto idle = session->make_input();
  std::uint64_t samples = 0;
  for (int frame = 0; frame < 100; ++frame) {
    session->run_frame(idle);
    samples += session->core().audio().frames();
  }
  CHECK(samples >= 95900);
  CHECK(samples <= 96100);

  auto apogey = boot("Apogey BK-01");
  run(*apogey, 150);
  // MVI A,36h; STA EC03h; MVI A,E8h; STA EC00h; MVI A,03h; STA EC00h; HLT
  const std::uint8_t program[] = {0x3E, 0x36, 0x32, 0x03, 0xEC, 0x3E, 0xE8, 0x32,
                                  0x00, 0xEC, 0x3E, 0x03, 0x32, 0x00, 0xEC, 0x76};
  auto* bus = apogey->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < std::size(program); ++i) {
    bus->poke(0x2000 + i, program[i]);
  }
  type(*apogey, "G 2000\n");
  bool any_sound = false;
  const auto ap_idle = apogey->make_input();
  for (int frame = 0; frame < 30 && !any_sound; ++frame) {
    apogey->run_frame(ap_idle);
    for (const std::int16_t sample : apogey->core().audio().samples) {
      if (sample != 0) {
        any_sound = true;
        break;
      }
    }
  }
  CHECK(any_sound);
}
