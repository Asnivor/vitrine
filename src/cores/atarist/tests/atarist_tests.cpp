// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/atarist.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace vitrine::cores {
TEST_CASE("Atari ST starts at the TOS reset vector", "[atarist]") {
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.tos104.bin") || !options.firmware("atarist.keyboard")) {
    SKIP("Local Atari TOS 1.04 unavailable");
  }
  host::Session session(factory, emu::SettingsValues(factory.sync_schema()),
                        emu::SettingsValues(factory.settings_schema()), options);
  auto* debug = session.core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  for (const auto& reg : debug->registers()) {
    if (reg.name == "PC") {
      CHECK(reg.value == 0xfc0030);
    }
  }
  session.run_frame(session.make_input(), {});
  CHECK(debug->total_cycles() >= 130000);
}

TEST_CASE("TOS sizes ST RAM and GEM opens drive A through the IKBD", "[atarist]") {
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.tos104.bin") || !options.firmware("atarist.keyboard")) {
    SKIP("Local TOS and keyboard ROMs unavailable");
  }
  for (std::string_view model : {"520stfm", "1040stfm", "megast", "stacy", "520ste", "1040ste"}) {
    CAPTURE(model);
    const bool ste = model.ends_with("ste");
    if (ste && !options.firmware("atarist.tos162.bin")) {
      continue;
    }
    const bool panel = model == "stacy";
    const bool mono = model == "1040stfm";
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("monitor", std::string(panel ? "panel" : mono ? "mono" : "colour"));
    sync.set("model", std::string(model));
    host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    // A blank double-sided 720K FAT12 disc. A non-bootable disc lets TOS skip its
    // long series of verify timeouts while still exercising WD1772 and DMA reads.
    std::vector<std::uint8_t> blank(720 * 1024);
    constexpr std::uint8_t kBpb[] = {0, 2, 2, 1, 0, 2, 112, 0, 160, 5, 249, 5, 0, 9, 0, 2, 0};
    std::ranges::copy(kBpb, blank.begin() + 11);
    for (int offset : {512, 3072}) {
      blank[offset] = 0xf9;
      blank[offset + 1] = 0xff;
      blank[offset + 2] = 0xff;
    }
    session.insert_media(0, std::move(blank), "blank.st");
    auto input = session.make_input();
    for (int frame = 0; frame < (ste ? 840 : 400); ++frame) {
      session.run_frame(input, {});
    }
    const auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
    constexpr unsigned kPhysTop = 0x42e;
    CHECK(memory->peek(kPhysTop + 1) == (model == "megast" ? 32 : model.starts_with("1040") || panel ? 16 : 8));
    const auto desktop = session.core().video();
    if (panel) {
      CHECK(desktop.width == 640);
      CHECK(desktop.height == 400);
      CHECK(std::ranges::count(desktop.row(300), desktop.row(3)[600]) == 320); // the menu bar's white
    } else if (mono) {
      CHECK(std::ranges::count(desktop.row(300), 0xffffffffu) == 320);
    } else {
      CHECK(desktop.row(300)[300] == 0xff00ff00u);
    }
    const auto state = session.save_state();
    const auto exercise = [&] {
      auto controls = session.make_input();
      const auto& definition = session.controller();
      for (int frame = 1; frame <= 100; ++frame) {
        controls.set_axis(definition.find_axis("Mouse X").value(), frame == 1 ? -126 : 0);
        controls.set_axis(definition.find_axis("Mouse Y").value(), frame == 1 ? -74 : 0);
        controls.set_pressed(definition.find_button("Mouse Left").value(),
                             (frame >= 20 && frame < 23) || (frame >= 27 && frame < 30));
        session.run_frame(controls, {});
      }
      return session.digest();
    };
    const auto expected = exercise();
    if (!mono && !panel) {
      CHECK(session.core().video().row(300)[300] == 0xffffffffu);
      // The title bar contains white around the drive path. A blitter
      // unable to read TOS's glyphs leaves a solid black rectangle here.
      CHECK(std::ranges::count(session.core().video().row(161).subspan(328, 80), 0xffffffffu) > 10);
    }
    session.load_state(state);
    CHECK(exercise() == expected);
  }
}

TEST_CASE("TOS finds the memory fitted in every model", "[atarist]") {
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.tos104.bin") || !options.firmware("atarist.tos162.bin") ||
      !options.firmware("atarist.tos206.bin")) {
    SKIP("Local Atari TOS unavailable");
  }
  for (const std::string model : {"1040stfm", "1040ste", "megaste"}) {
    for (const std::string ram : {"512", "1", "2", "4"}) {
      CAPTURE(model, ram);
      emu::SettingsValues sync(factory.sync_schema());
      sync.set("model", model);
      sync.set("ram", ram);
      host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
      const auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
      const auto top = [&] { // _phystop, of which the low word is always nothing
        return memory->peek(0x42e) * 256 + memory->peek(0x42f);
      };
      const int expected = ram == "512" ? 8 : 16 * std::stoi(ram);
      for (int i = 0; i < 600 && top() != expected; ++i) {
        session.run_frame(session.make_input(), {});
      }
      CHECK(top() == expected);
      CHECK(memory->size() == static_cast<std::uint64_t>(expected) << 16);
    }
  }
}

TEST_CASE("The Atari ST starts with only the firmware that Vitrine comes with", "[atarist][ikbd]") {
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware", {});
  for (const std::string model : {"520stfm", "1040ste", "megaste"}) {
    CAPTURE(model);
    std::vector<std::string> messages;
    host::SessionOptions options;
    options.firmware = manager.provider(factory.firmware());
    options.message = [&](std::string_view m) { messages.emplace_back(m); };
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", model);
    host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    CHECK(messages.size() == 2); // EmuTOS and the keyboard say that they stand in
    auto input = session.make_input();
    const auto run = [&](int frames) {
      for (int i = 0; i < frames; ++i) {
        session.run_frame(input, {});
      }
      std::vector<std::uint32_t> picture;
      const auto video = session.core().video();
      for (int row = 0; row < video.height; ++row) {
        const auto line = video.row(row);
        picture.insert(picture.end(), line.begin(), line.end());
      }
      return picture;
    };
    const auto desktop = run(1800);
    CHECK((run(20) == desktop));
    // the mouse moves the pointer, and Alternate+B asks for a disk in drive B
    const auto& controls = session.core().controller();
    input.set_axis(controls.find_axis("Mouse X").value(), 40);
    run(1);
    input.clear();
    const auto moved = run(20);
    CHECK((moved != desktop));
    input.set_pressed(controls.find_button("Key Alternate").value(), true);
    run(5);
    input.set_pressed(controls.find_button("Key B").value(), true);
    run(5);
    input.clear();
    CHECK((run(150) != moved));
    // a state goes on the same way
    const auto state = session.save_state();
    const auto later = run(60);
    session.load_state(state);
    CHECK((run(60) == later));
  }
}

// A program that writes a word to the STacy's panel, reads it back to 5F0, and writes a byte.
TEST_CASE("STacy: a program turns off its lamp or its display, and finds the panel by reading it back", "[atarist]") {
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.tos104.bin") || !options.firmware("atarist.keyboard")) {
    SKIP("Local Atari TOS 1.04 unavailable");
  }
  struct Shown {
    std::uint32_t white;
    std::uint32_t black;
    int control;
  };
  const auto run = [&](const char* model, const char* monitor, std::uint8_t control) {
    std::vector<std::uint8_t> program(28);
    program[0] = 0x60;
    program[1] = 0x1a;
    program[5] = 30;
    const std::uint8_t code[] = {0x42, 0xa7, 0x3f, 0x3c, 0x00, 0x20,    0x4e, 0x41, 0x5c, 0x8f,
                                 0x31, 0xfc, 0x00, 0x05, 0x82, 0x7e,    0x31, 0xf8, 0x82, 0x7e,
                                 0x05, 0xf0, 0x11, 0xfc, 0x00, control, 0x82, 0x7e, 0x60, 0xfe};
    program.insert(program.end(), std::begin(code), std::end(code));
    program.resize(program.size() + 4); // nothing to relocate
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", std::string(model));
    sync.set("monitor", std::string(monitor));
    host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    session.insert_media(0, std::move(program), "panel.prg");
    const auto input = session.make_input();
    for (int frame = 0; frame < 700; ++frame) {
      session.run_frame(input, {});
    }
    const auto picture = session.core().video();
    const auto row = picture.row(picture.height / 2);
    const auto [low, high] = std::ranges::minmax(row);
    return Shown{high, low, session.core().service<emu::MemoryDomains>()->main_memory()->peek(0x5f1)};
  };
  const auto lit = run("stacy", "panel", 0);
  const auto lamp_off = run("stacy", "panel", 8);
  const auto display_off = run("stacy", "panel", 4);
  CHECK((lit.control & 15) == 5);
  CHECK((lamp_off.white & 0xff) < (lit.white & 0xff) / 2);
  CHECK(display_off.white == display_off.black);
  CHECK((run("1040stfm", "mono", 4).control & 15) != 5);
}
} // namespace vitrine::cores
