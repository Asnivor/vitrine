// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/microtan/microtan.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model = "mt65",
                                    const std::map<std::string, std::string>& extra = {}) {
  const auto& factory = cores::microtan_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("microtan.charset") ||
      !options.firmware(model == "micron" ? "microtan.micron.tanbug1.g2" : "microtan.tanbug23")) {
    SKIP("Missing local Microtan firmware");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : extra) {
    sync.set_from_string(key, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::size_t slot_of(host::Session& session, const std::string& id) {
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
}

std::size_t lit_pixels(host::Session& session) {
  const auto view = session.core().video();
  std::size_t count = 0;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    for (int x = 0; x < view.width; ++x) {
      if ((row[x] & 0x00FFFFFFu) != 0) {
        ++count;
      }
    }
  }
  return count;
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

// Advances frames without rendering or copying audio, for polling the screen or the tape.
void step(host::Session& session, int frames = 1) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {false, false});
  }
}

std::string screen(host::Session& session) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  auto* bus = domains->find("System Bus");
  std::string text;
  for (int row = 0; row < 16; ++row) {
    for (int col = 0; col < 32; ++col) {
      const auto code = bus->peek(0x200 + row * 32 + col);
      text += code >= 32 && code < 127 ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}

void press(host::Session& session, const std::string& name, int hold = 4) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < hold; ++frame) {
    session.run_frame(input, {false, true});
  }
  run(session, 4);
}

void press_shifted(host::Session& session, const std::string& name) {
  auto input = session.make_input();
  const auto shift = session.controller().find_button("Key SHIFT (L)");
  const auto button = session.controller().find_button(name);
  REQUIRE(shift.has_value());
  REQUIRE(button.has_value());
  input.set_pressed(*shift, true);
  input.set_pressed(*button, true);
  for (int frame = 0; frame < 8; ++frame) {
    session.run_frame(input, {false, true});
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view text) {
  for (const char c : text) {
    if (c == ' ') {
      press(session, "Key SPACE");
    } else if (c == '*') {
      press_shifted(session, "Key :");
    } else if (c == '"') {
      press_shifted(session, "Key 2");
    } else {
      press(session, std::string("Key ") + c);
    }
  }
}
} // namespace

TEST_CASE("Microtan models boot to TANBUG (local)", "[microtan]") {
  for (const char* model : {"mt65", "micron"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 120);
      INFO(screen(*session));
      CHECK(screen(*session).find("TANBUG") != std::string::npos);
    }
  }
}

void wait_for(host::Session& session, std::string_view text, int max_frames = 500) {
  for (int frame = 0; frame < max_frames; ++frame) {
    if (screen(session).find(text) != std::string::npos) {
      return;
    }
    step(session);
  }
}

void start_basic(host::Session& session, const std::string& model) {
  // TANBUG V2.3 has BAS; the Micron's TANBUG V1 has no such command, so its XBUG monitor's
  // go command enters BASIC's cold start at E2ED.
  type(session, model == "micron" ? "GE2ED" : "BAS");
  press(session, "Key RETURN");
  wait_for(session, "MEMORY SIZE?", 200);
  press(session, "Key RETURN");
  wait_for(session, "TERMINAL WIDTH?", 600);
  type(session, "32");
  press(session, "Key RETURN");
  wait_for(session, "BYTES FREE", 300);
  run(session, 40);
}

TEST_CASE("Microtan TANBUG starts Microsoft BASIC and PRINT 6*7 (local)", "[microtan][microtanbasic]") {
  for (const char* model : {"mt65", "micron"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 200);
      start_basic(*session, model);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("MICROTAN BASIC") != std::string::npos);
      type(*session, "PRINT 6*7");
      press(*session, "Key RETURN");
      run(*session, 40);
      INFO(screen(*session));
      CHECK(screen(*session).find("42") != std::string::npos);
    }
  }
}

TEST_CASE("Microtan TANEX H2 and E2 extension ROM choices (local)", "[microtan][microtanfirmware]") {
  const auto& factory = cores::microtan_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  const auto provider = manager.provider(factory.firmware());

  for (const auto& choice :
       {std::pair{"forth", "microtan.tanex.fforth.j2"}, {"assembler", "microtan.tanex.assem12"}}) {
    DYNAMIC_SECTION(choice.first) {
      if (!provider(choice.second) ||
          !provider(choice.first == std::string("forth") ? "microtan.tanex.fforth.h2" : choice.second)) {
        SKIP("Missing optional TANEX H2 ROM");
      }
      auto session = boot("mt65", {{"tanex_h2", choice.first}});
      run(*session, 150);
      auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
      REQUIRE(bus != nullptr);
      const auto rom = provider(choice.second);
      REQUIRE(rom.has_value());
      bool mapped = true;
      for (std::size_t i = 0; i < rom->size() && i < 0x1000; ++i) {
        if (bus->peek(0xC000 + i) != rom->at(i)) {
          mapped = false;
          break;
        }
      }
      CHECK(mapped);
    }
  }

  for (const auto& choice :
       {std::pair{"hrg", "microtan.tanex.hrgtkt"}, {"vdu", "microtan.tanex.vdutkt"},
        {"pgm", "microtan.tanex.pgmtkt"}}) {
    DYNAMIC_SECTION(choice.first) {
      if (!provider(choice.second)) {
        SKIP("Missing optional TANEX E2 ROM");
      }
      auto session = boot("mt65", {{"tanex_e2", choice.first}});
      run(*session, 150);
      auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
      REQUIRE(bus != nullptr);
      const auto rom = provider(choice.second);
      REQUIRE(rom.has_value());
      bool mapped = true;
      for (std::size_t i = 0; i < rom->size(); ++i) {
        if (bus->peek(0xE800 + i) != rom->at(i)) {
          mapped = false;
          break;
        }
      }
      CHECK(mapped);
    }
  }

  SECTION("default H2 and E2 choices preserve the existing image and digest") {
    auto implicit = boot("mt65");
    auto explicit_choice = boot("mt65", {{"tanex_h2", "basic"}, {"tanex_e2", "toolkit"}});
    run(*implicit, 120);
    run(*explicit_choice, 120);
    CHECK(implicit->digest() == explicit_choice->digest());
  }

  SECTION("a selected optional ROM missing from firmware manager is reported") {
    host::SessionOptions options;
    options.firmware = [provider](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
      if (id == "microtan.tanex.fforth.j2" || id == "microtan.tanex.fforth.h2") {
        return std::nullopt;
      }
      return provider(id);
    };
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", "mt65");
    sync.set("tanex_h2", "forth");
    CHECK_THROWS_AS(std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options),
                    std::runtime_error);
  }
}

TEST_CASE("Microtan loads MAME and TOSEC snapshots and TOSEC .hex programs (local)", "[microtan][microtanmedia]") {
  SECTION("MAME mt65_snap Astro Fighter") {
    const auto file = kLocal / "microtan/mame-sl/mt65_snap/mt65_snap/astrof/Astro Fighter.m65";
    if (!std::filesystem::exists(file)) {
      SKIP("Missing local Astro Fighter snapshot");
    }
    auto session = boot();
    session->insert_media(slot_of(*session, "snapshot"), read_file(file), "Astro Fighter.m65");
    run(*session, 30);
    CHECK(lit_pixels(*session) > 500);
    // The snapshot is a game in the lower RAM, not TANBUG's prompt.
    const auto pc = session->core().service<emu::Debuggable>()->registers().back().value;
    CHECK(pc < 0x2000);
  }
  SECTION("TOSEC [M65] Moon Cresta") {
    const auto file = kLocal / "microtan/tosec/Tangerine/Microtan 65/Games/[M65]/Moon Cresta (1985)(MacDonald, G.)/"
                               "Moon Cresta (1985)(MacDonald, G.).m65";
    if (!std::filesystem::exists(file)) {
      SKIP("Missing local TOSEC snapshot");
    }
    auto session = boot();
    session->insert_media(slot_of(*session, "snapshot"), read_file(file), "Moon Cresta.m65");
    run(*session, 30);
    CHECK(lit_pixels(*session) > 500);
  }
  SECTION("TOSEC [HEX] Breakout") {
    const auto file =
        kLocal / "microtan/tosec/Tangerine/Microtan 65/Games/[HEX]/Breakout (19xx)(-)/Breakout (19xx)(-).hex";
    if (!std::filesystem::exists(file)) {
      SKIP("Missing local TOSEC hex");
    }
    auto session = boot();
    session->insert_media(slot_of(*session, "program"), read_file(file), "Breakout.hex");
    run(*session, 300);
    INFO(screen(*session));
    CHECK(screen(*session).find("VERSION 1 OR 2?") != std::string::npos);
  }
}

TEST_CASE("Microtan sound: the 1-bit latch and the AY board (local)", "[microtan][microtansound]") {
  const auto hex = [](const std::string& code) { return std::vector<std::uint8_t>(code.begin(), code.end()); };
  const auto run_program = [&](const std::string& model, const std::map<std::string, std::string>& extra,
                               const std::string& program, int frames) {
    auto session = boot(model, extra);
    session->insert_media(slot_of(*session, "program"), hex(program), "test.hex");
    std::size_t peak = 0;
    for (int f = 0; f < frames; ++f) {
      session->run_frame(session->make_input());
      for (const auto sample : session->core().audio().samples) {
        peak = std::max(peak, static_cast<std::size_t>(sample < 0 ? -sample : sample));
      }
    }
    return peak;
  };
  // Toggle the 1-bit latch at BC04.
  const std::string latch = "G0400\n{\n0400 A9 01 8D 04 BC 49 01 4C 02 04\n}\n";
  const auto latched = run_program("mt65", {{"sound", "None"}}, latch, 30); // (outside CHECK: a skip there fails)
  CHECK(latched > 100);
  // Tone A on the first AY-3-8910 at BC00-BC01, amplitude in register 8.
  const std::string ay = "G0400\n{\n0400 A9 00 8D 00 BC A9 10 8D 01 BC A9 01 8D 00 BC A9 00 8D 01 BC "
                         "A9 08 8D 00 BC A9 0F 8D 01 BC 4C 00 04\n}\n";
  CHECK(run_program("mt65", {{"sound", "AY"}}, ay, 30) > 100);
  CHECK(run_program("mt65", {{"sound", "None"}}, ay, 30) == 0);
}

std::string text_after(const std::string& text, std::string_view marker) {
  const auto at = text.find(marker);
  return at == std::string::npos ? std::string{} : text.substr(at + marker.size());
}

void load_basic_program(host::Session& session, const std::string& name, bool fast, bool play_before_return) {
  type(session, "LOAD");
  press(session, "Key RETURN");
  wait_for(session, "FAST?", 200);
  type(session, fast ? "Y" : "N");
  press(session, "Key RETURN");
  wait_for(session, "EXAM?", 200);
  type(session, "N");
  press(session, "Key RETURN");
  wait_for(session, "FILENAME?", 200);
  type(session, name);
  if (play_before_return) {
    press(session, "Play Tape");
  }
  press(session, "Key RETURN");
}

TEST_CASE("Microtan BASIC saves to cassette and a fresh machine loads and runs it (local)",
          "[microtan][microtanrecord]") {
  auto session = boot("mt65");
  run(*session, 200);
  start_basic(*session, "mt65");
  auto* tape = session->core().service<emu::TapeDeckStatus>();
  auto blank = tape->blank_tape();
  REQUIRE(blank);
  session->insert_media(slot_of(*session, "tape"), blank->image, "blank.csw");
  type(*session, "10 PRINT 42");
  press(*session, "Key RETURN");
  run(*session, 20);
  press(*session, "Record Tape");
  run(*session, 10);
  type(*session, "SAVE");
  press(*session, "Key RETURN");
  wait_for(*session, "FAST?", 200);
  type(*session, "N");
  press(*session, "Key RETURN");
  wait_for(*session, "FILENAME?", 200);
  type(*session, "X");
  press(*session, "Key RETURN");
  // The save finishes when the filename line and then OK are on the screen.
  for (int frame = 0; frame < 2000; ++frame) {
    if (text_after(screen(*session), "X     .B").find("OK") != std::string::npos) {
      break;
    }
    step(*session);
  }
  INFO(screen(*session));
  REQUIRE(text_after(screen(*session), "X     .B").find("OK") != std::string::npos);
  press(*session, "Stop Tape");
  run(*session, 20);
  REQUIRE_FALSE(tape->tape_recording());
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  REQUIRE(written.front().extension == "csw");
  REQUIRE(written.front().image.size() > 1000);

  auto fresh = boot("mt65");
  run(*fresh, 200);
  start_basic(*fresh, "mt65");
  fresh->insert_media(slot_of(*fresh, "tape"), written.front().image, "readback.csw");
  load_basic_program(*fresh, "X", false, true);
  // Wait for the load to finish (the loaded program's line at 0401 and OK), not for the prompt
  // that was already on the screen when the load started.
  for (int frame = 0; frame < 2500; ++frame) {
    const auto after = text_after(screen(*fresh), "X     .B  0401");
    if (!after.empty() && after.find("OK") != std::string::npos) {
      break;
    }
    step(*fresh);
  }
  INFO(screen(*fresh));
  REQUIRE(text_after(screen(*fresh), "X     .B  0401").find("OK") != std::string::npos);
  press(*fresh, "Stop Tape");
  type(*fresh, "RUN");
  press(*fresh, "Key RETURN");
  run(*fresh, 60);
  INFO(screen(*fresh));
  CHECK(screen(*fresh).find("42") != std::string::npos);
}

TEST_CASE("Microtan loads MAME WAV tapes and loader acceleration gives the same memory (local)",
          "[microtan][microtantapecass]") {
  const auto wav = read_file(kLocal / "microtan/mame-sl/mt65_cass/mt65_cass/pgmaid/pgmdemo.wav");
  if (wav.empty()) {
    SKIP("Missing local MAME cassette");
  }
  std::string reference;
  int realtime_frames = 0;
  for (const bool accelerated : {false, true}) {
    auto session = boot("mt65", {{"accelerate_loaders", accelerated ? "true" : "false"}});
    run(*session, 200);
    start_basic(*session, "mt65");
    session->insert_media(slot_of(*session, "tape"), wav, "pgmdemo.wav");
    load_basic_program(*session, "PGMDEM", true, true);
    int frames = 0;
    for (; frames < 2000; ++frames) {
      const auto after = text_after(screen(*session), "PGMDEM.B  0401");
      if (!after.empty() && after.find("OK") != std::string::npos) {
        break;
      }
      step(*session);
    }
    INFO(screen(*session));
    REQUIRE(text_after(screen(*session), "PGMDEM.B  0401").find("OK") != std::string::npos);
    step(*session, 120);
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    REQUIRE(bus != nullptr);
    std::string memory;
    for (std::uint64_t address = 0; address < 0xBC00; ++address) {
      memory.push_back(static_cast<char>(bus->peek(address)));
    }
    if (!accelerated) {
      reference = memory;
      realtime_frames = frames;
    } else {
      int mismatches = 0;
      for (std::size_t i = 0; i < memory.size(); ++i) {
        if (memory[i] != reference[i]) {
          ++mismatches;
        }
      }
      CHECK(mismatches == 0);
      INFO("accelerated " << frames << " frames, real time " << realtime_frames);
      CHECK(frames < realtime_frames);
    }
    INFO("frames " << frames);
  }
}

TEST_CASE("Microtan models, TANBUG versions, settings and hex keypad boot (local)", "[microtan]") {
  for (const auto& [tanbug, expected] :
       {std::pair{"tanbug23", "TANBUG"}, {"tanbug23p", "TANBUG"}, {"tanbug31", "TANBUG"}, {"tugbug11", "Monitor"}}) {
    DYNAMIC_SECTION(tanbug) {
      auto session = boot("mt65", {{"tanbug", tanbug}});
      run(*session, 150);
      INFO(screen(*session));
      CHECK(screen(*session).find(expected) != std::string::npos);
    }
  }
  SECTION("bare machine, no RAM board, no sound board") {
    auto session = boot("mt65", {{"tanex", "false"}, {"ram", "None"}, {"sound", "None"}});
    run(*session, 150);
    INFO(screen(*session));
    CHECK(screen(*session).find("TANBUG") != std::string::npos);
  }
  SECTION("MT006 hex keypad on a bare machine") {
    auto session = boot("mt65", {{"keyboard", "mt006"}, {"tanex", "false"}});
    run(*session, 150);
    INFO(screen(*session));
    REQUIRE(screen(*session).find("TANBUG") != std::string::npos);
    press(*session, "Key Hex 1");
    press(*session, "Key Hex 2");
    press(*session, "Key Hex CR SP");
    run(*session, 20);
    INFO(screen(*session));
    CHECK(screen(*session).find("12") != std::string::npos);
    auto* osk = session->core().service<emu::OnScreenKeyboard>();
    REQUIRE(osk != nullptr);
    const auto rows = osk->keyboard_layout();
    CHECK(rows.size() == 5);
    std::size_t keys = 0;
    for (const auto& row : rows) {
      for (const auto& key : row.keys) {
        if (!key.control.empty()) {
          REQUIRE(session->controller().find_button(key.control).has_value());
          ++keys;
        }
      }
    }
    CHECK(keys == 19);
  }
}

TEST_CASE("Microtan MT009 keyboard layout and default bindings (local)", "[microtan]") {
  auto session = boot("mt65");
  auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  CHECK(rows.size() == 5);
  std::size_t keys = 0;
  bool wide_space = false, wide_shift = false;
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (key.control.empty()) {
        continue;
      }
      REQUIRE(session->controller().find_button(key.control).has_value());
      ++keys;
      if (key.control == "Key SPACE") {
        wide_space = key.width >= 4.0f;
      }
      if (key.control == "Key SHIFT (L)" || key.control == "Key SHIFT (R)") {
        wide_shift = key.width >= 2.0f;
      }
    }
  }
  CHECK(keys == 72);
  CHECK(wide_space);
  CHECK(wide_shift);
  const auto bindings = cores::microtan_factory().default_bindings();
  for (const auto& [control, binding] :
       std::initializer_list<std::pair<const char*, const char*>>{{"Key A", "A"},
                                                                  {"Key RETURN", "Return"},
                                                                  {"Key Up Arrow", "Tab"},
                                                                  {"Key SHIFT (L)", "Left Shift"},
                                                                  {"Key SPACE", "Space"},
                                                                  {"Key Hex 0", "Keypad 0"}}) {
    INFO(control);
    auto it = bindings.find(control);
    REQUIRE(it != bindings.end());
    CHECK(it->second == binding);
  }
  CHECK(osk->keyboard_style().shape == "microtan");
}

TEST_CASE("Microtan character and chunky graphics in the border (local)", "[microtan]") {
  auto session = boot();
  const std::string program = "G0400\n{\n0400 AD F0 BF A9 FF 8D 00 02 8D F3 BF A9 41 8D 01 02 4C 10 04\n}\n";
  session->insert_media(slot_of(*session, "program"), std::vector<std::uint8_t>(program.begin(), program.end()),
                        "gfx.hex");
  step(*session, 5);
  run(*session, 1);
  const auto view = session->core().video();
  REQUIRE(view.width == 384);
  REQUIRE(view.height == 312);
  // The blank border is black.
  CHECK((view.row(0)[0] & 0x00FFFFFFu) == 0);
  CHECK((view.row(311)[383] & 0x00FFFFFFu) == 0);
  // Row 0 column 0 was written with chunky graphics on, code FF: the whole 8 x 16 cell is lit.
  bool whole_cell_lit = true;
  for (int y = 28; y < 28 + 16; ++y) {
    for (int x = 64; x < 64 + 8; ++x) {
      if ((view.row(y)[x] & 0x00FFFFFFu) != 0x00F5F5F5u) {
        whole_cell_lit = false;
      }
    }
  }
  CHECK(whole_cell_lit);
  // Row 0 column 1 was written with chunky graphics off as 'A': only some of its pixels are lit.
  int lit = 0;
  for (int y = 28; y < 28 + 16; ++y) {
    for (int x = 72; x < 72 + 8; ++x) {
      if ((view.row(y)[x] & 0x00FFFFFFu) != 0) {
        ++lit;
      }
    }
  }
  CHECK(lit > 0);
  CHECK(lit < 128);
}

TEST_CASE("Microtan savestates replay deterministically (local)", "[microtan]") {
  for (const char* model : {"mt65", "micron"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 90);
      const auto state = session->save_state();
      run(*session, 40);
      const auto digest = session->digest();
      const auto final_state = session->save_state();
      session->load_state(state);
      run(*session, 40);
      CHECK(session->digest() == digest);
      CHECK(session->save_state() == final_state);
    }
  }
}

TEST_CASE("Microtan debug services: domains, disassembly, trace and hooks (local)", "[microtan]") {
  auto session = boot();
  auto& core = session->core();
  auto* domains = core.service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  auto* bus = domains->find("System Bus");
  REQUIRE(bus != nullptr);
  CHECK(bus->size() == 0x10000);
  CHECK(domains->main_memory() == bus);
  auto* disassembler = core.service<emu::Disassembler>();
  REQUIRE(disassembler != nullptr);
  CHECK(disassembler->cpu_name() == "6502");
  CHECK(disassembler->pc_register() == "PC");
  CHECK(disassembler->disassemble(0xFC00).text.find("JMP") != std::string::npos);
  auto* debuggable = core.service<emu::Debuggable>();
  REQUIRE(debuggable != nullptr);
  CHECK(debuggable->registers().size() == 6);
  auto* hooks = core.service<emu::ExecHooks>();
  REQUIRE(hooks != nullptr);

  bool saw_read = false, saw_write = false, bad_address = false;
  REQUIRE(hooks->set_ram_access_hook([&](std::uint64_t address, bool write) {
    if (address >= 0xBC00) {
      bad_address = true;
    }
    if (write) {
      saw_write = true;
    } else {
      saw_read = true;
    }
  }));
  run(*session, 5);
  CHECK(saw_read);
  CHECK(saw_write);
  CHECK_FALSE(bad_address);
  hooks->set_ram_access_hook({});

  std::vector<std::uint64_t> executed;
  hooks->set_exec_hook([&](std::uint64_t address) {
    if (executed.size() < 64) {
      executed.push_back(address);
    }
  });
  std::vector<std::pair<std::string, std::string>> trace;
  auto* tracer = core.service<emu::Tracer>();
  REQUIRE(tracer != nullptr);
  CHECK_FALSE(tracer->trace_header().empty());
  tracer->set_trace_sink([&](const emu::TraceLine& line) {
    if (trace.size() < 32) {
      trace.push_back({line.disassembly, line.registers});
    }
  });
  run(*session, 1);
  CHECK_FALSE(executed.empty());
  CHECK_FALSE(trace.empty());
  hooks->set_exec_hook({});
  tracer->set_trace_sink({});

  // The port-write hook sees I/O writes (BC04's 1-bit latch), which are not RAM accesses.
  const std::string program = "G0400\n{\n0400 A9 01 8D 04 BC 4C 00 04\n}\n";
  session->insert_media(slot_of(*session, "program"), std::vector<std::uint8_t>(program.begin(), program.end()),
                        "io.hex");
  std::vector<std::uint16_t> io_writes;
  REQUIRE(hooks->set_port_write_hook(
      [&](std::uint64_t port, std::uint8_t) { io_writes.push_back(static_cast<std::uint16_t>(port)); }));
  run(*session, 2);
  CHECK(std::find(io_writes.begin(), io_writes.end(), 0xBC04) != io_writes.end());
  hooks->set_port_write_hook({});
}
