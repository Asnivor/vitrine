// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcBootTests and Cpc664Tests: every model runs; the 464, 664 and 6128 boot their
// firmware to BASIC; a Plus with no cartridge boots a system cartridge; a GX4000 with none runs its empty
// port; frames are a field long and carry six interrupts; runs repeat, and a savestate carries on exactly.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <algorithm>
#include <tuple>

using namespace cpc_test;
using cores::cpc::Model;

TEST_CASE("CPC: every model constructs and runs", "[amstradcpc]") {
  for (const char* model : {"CPC464", "CPC472", "CPC664", "CPC6128", "CPC464Plus", "CPC6128Plus", "GX4000"}) {
    INFO(model);
    auto s = boot(model);
    const auto before = cycles_of(*s);
    run(*s, 10);
    CHECK(cycles_of(*s) > before);
  }
}

TEST_CASE("CPC: a 6128 frame is a field long, every frame", "[amstradcpc]") {
  auto m = make_machine(Model::Cpc6128);
  for (int i = 0; i < 100; ++i) {
    m->execute_frame(false);
    (void)m->end_audio_frame();
  }
  std::vector<int> lengths;
  for (int i = 0; i < 6; ++i) {
    m->execute_frame(false);
    (void)m->end_audio_frame();
    lengths.push_back(m->last_frame_cycles());
  }
  for (const int d : lengths) {
    // 312 lines of 64 us at 4 MHz is 79,872; the CPU stops only between instructions
    CHECK(d > 78'000);
    CHECK(d < 82'000);
  }
  CHECK(*std::max_element(lengths.begin(), lengths.end()) - *std::min_element(lengths.begin(), lengths.end()) < 1000);
}

TEST_CASE("CPC: the 6128 raises six interrupts a frame", "[amstradcpc]") {
  auto m = make_machine(Model::Cpc6128);
  for (int i = 0; i < 100; ++i) {
    m->execute_frame(false);
    (void)m->end_audio_frame();
  }
  for (int i = 0; i < 8; ++i) {
    m->execute_frame(false);
    (void)m->end_audio_frame();
    CHECK(m->ga.interrupts_last_frame == 6);  // 312 lines / 52
  }
}

TEST_CASE("CPC: the 6128 boots to BASIC 1.1", "[amstradcpc]") {
  auto m = make_machine(Model::Cpc6128);
  for (int i = 0; i < 250; ++i) {
    m->execute_frame(i >= 240);
    (void)m->end_audio_frame();
  }
  const auto os = read_file(firmware_dir() / "os6128.rom");
  INFO(screen_dump(m->ram_, os));
  for (const char* expected :
       {"Amstrad 128K Microcomputer", "Amstrad Consumer Electronics plc", "Locomotive Software Ltd.", "BASIC 1.1", "Ready"}) {
    CHECK(screen_contains(m->ram_, os, expected));
  }
  // and the monitor shows a picture
  const auto& pic = m->monitor.picture();
  CHECK(std::any_of(pic.begin(), pic.end(), [&](std::uint32_t p) { return p != pic.front(); }));
}

TEST_CASE("CPC: the 464 boots to BASIC 1.0 on a type 0 CRTC", "[amstradcpc]") {
  auto m = make_machine(Model::Cpc464);
  CHECK(m->crtc.crtc_type() == 0);
  for (int i = 0; i < 250; ++i) {
    m->execute_frame(false);
    (void)m->end_audio_frame();
  }
  const auto os = read_file(firmware_dir() / "os464.rom");
  INFO(screen_dump(m->ram_, os));
  CHECK(screen_contains(m->ram_, os, "Amstrad 64K Microcomputer"));
  CHECK(screen_contains(m->ram_, os, "BASIC 1.0"));
}

TEST_CASE("CPC: the 664 boots its own firmware", "[amstradcpc]") {
  auto m = make_machine(Model::Cpc664);
  CHECK(m->crtc.crtc_type() == 0);
  for (int i = 0; i < 250; ++i) {
    m->execute_frame(false);
    (void)m->end_audio_frame();
  }
  const auto os = read_file(firmware_dir() / "os664.rom");
  INFO(screen_dump(m->ram_, os));
  CHECK(screen_contains(m->ram_, os, "Amstrad 64K Microcomputer"));
  CHECK(screen_contains(m->ram_, os, "BASIC 1.1"));
  CHECK(screen_contains(m->ram_, os, "Ready"));
}

TEST_CASE("CPC: the 664 has no PAL, so its RAM does not bank", "[amstradcpc]") {
  auto m = make_machine(Model::Cpc664);
  m->write_memory(0x4000, 0x11);
  m->write_port(0x7F00, 0xC4);  // RAM configuration 4: bank 4 at &4000 on a 6128
  CHECK(m->read_memory(0x4000) == 0x11);

  auto m6 = make_machine(Model::Cpc6128);
  m6->write_memory(0x4000, 0x11);
  m6->write_port(0x7F00, 0xC4);
  CHECK(m6->read_memory(0x4000) != 0x11);
  m6->write_port(0x7F00, 0xC0);
  CHECK(m6->read_memory(0x4000) == 0x11);
}

TEST_CASE("CPC: a Plus with no cartridge boots a system cartridge to BASIC", "[amstradcpc]") {
  for (const auto& [model, os_file, banner, basic] :
       {std::tuple{Model::Cpc464Plus, "os464.rom", "Amstrad 64K Microcomputer", "BASIC 1.0"},
        std::tuple{Model::Cpc6128Plus, "os6128.rom", "Amstrad 128K Microcomputer", "BASIC 1.1"}}) {
    auto m = make_machine(model);
    CHECK(m->cartridge_inserted());
    for (int i = 0; i < 250; ++i) {
      m->execute_frame(false);
      (void)m->end_audio_frame();
    }
    const auto os = read_file(firmware_dir() / os_file);
    INFO(screen_dump(m->ram_, os));
    CHECK(screen_contains(m->ram_, os, banner));
    CHECK(screen_contains(m->ram_, os, basic));
    CHECK(screen_contains(m->ram_, os, "Ready"));
  }
}

TEST_CASE("CPC: a GX4000 with no cartridge runs its empty port", "[amstradcpc]") {
  auto s = boot("GX4000");
  const auto before = cycles_of(*s);
  run(*s, 20);
  CHECK(cycles_of(*s) > before);
  // no keyboard, no tape, no disc
  CHECK_FALSE(s->controller().find_button("Key SPACE").has_value());
  CHECK_FALSE(s->controller().find_button("Play Tape").has_value());
  CHECK(s->controller().find_button("P1 Fire1").has_value());
}

TEST_CASE("CPC: the controller keeps CPCHawk's names and order", "[amstradcpc]") {
  auto s = boot("CPC6128");
  const auto b = s->controller().buttons();
  REQUIRE(b.size() > 20);
  CHECK(b[0].name == "P1 Up");
  CHECK(b[6].name == "P1 Fire3");
  CHECK(b[7].name == "P2 Up");
  CHECK(b[11].name == "P2 Fire");
  CHECK(b[12].name == "Key ESC");
  CHECK(s->controller().name() == "AmstradCPC Controller");
  for (const char* n : {"Reset", "Power", "Play Tape", "Get Tape Status", "Insert Next Disk", "Get Disk Status"}) {
    CHECK(s->controller().find_button(n).has_value());
  }
  CHECK_FALSE(s->controller().find_button("Drive B: Eject").has_value());
  auto s2 = boot("CPC6128", {{"second_drive", "true"}});
  CHECK(s2->controller().find_button("Drive B: Eject").has_value());
  auto s464 = boot("CPC464");
  CHECK_FALSE(s464->controller().find_button("Insert Next Disk").has_value());
}

TEST_CASE("CPC: two cold runs agree, and the keyboard is polled at BASIC", "[amstradcpc]") {
  auto a = boot();
  auto b = boot();
  run(*a, 200);
  run(*b, 200);
  CHECK(a->digest() == b->digest());
  CHECK_FALSE(a->core().counters().is_lag);  // BASIC reads the keyboard every frame
}

TEST_CASE("CPC: a savestate halfway carries on to the same frames", "[amstradcpc]") {
  for (const char* model : {"CPC6128", "CPC464", "CPC6128Plus"}) {
    INFO(model);
    auto a = boot(model);
    run(*a, 150);
    const auto state = a->save_state();
    run(*a, 150);
    const auto expected = a->digest();
    auto b = boot(model);
    b->load_state(state);
    run(*b, 150);
    CHECK(b->digest() == expected);
  }
}

TEST_CASE("CPC: the early 472 starts with the 664's BASIC 1.1, and has no disk drive", "[amstradcpc]") {
  auto s = boot("CPC472");
  run(*s, 250);
  const auto os = read_file(firmware_dir() / "os664.rom");
  const auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "BASIC 1.1"));
  CHECK_FALSE(s->controller().find_button("Insert Next Disk").has_value());
}

TEST_CASE("CPC: the Spanish keyboard types what its keys say (local)", "[amstradcpc]") {
  const auto os = read_file(local_dir() / "firmware" / "amstradcpc" / "os464_spanish.rom");
  if (os.empty()) {
    SKIP("no Spanish ROM here");
  }
  for (const char* model : {"CPC464Spanish", "CPC472Spanish"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 250);
    press(*s, {"Key SemiColon"});
    press(*s, {"Key SHIFT", "Key SemiColon"});
    press(*s, {"Key SHIFT", "Key LeftBracket"});
    press(*s, {"Key SHIFT", "Key RightBracket"});
    run(*s, 10);
    const auto ram = ram_of(*s);
    INFO(screen_dump(ram, os));
    CHECK(screen_contains(ram, os, "BASIC 1.0"));
    CHECK(screen_contains(ram, os, ";:*+"));
    const auto rows = s->core().service<emu::OnScreenKeyboard>()->keyboard_layout();
    const bool has = std::ranges::any_of(rows, [](const auto& row) {
      return std::ranges::any_of(row.keys, [](const auto& k) { return k.control == "Key Colon" && k.label == "Ñ"; });
    });
    CHECK(has);
  }
}

TEST_CASE("CPC: typing at BASIC runs a command", "[amstradcpc]") {
  auto s = boot();
  run(*s, 250);
  type(*s, "print 6*7");
  run(*s, 10);
  const auto os = read_file(firmware_dir() / "os6128.rom");
  const auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "print 6*7 42"));
}
