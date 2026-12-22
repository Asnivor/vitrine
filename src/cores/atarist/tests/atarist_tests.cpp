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
  for (std::string_view model : {"520stfm", "1040stfm", "megast", "520ste", "1040ste"}) {
    CAPTURE(model);
    const bool ste = model.ends_with("ste");
    if (ste && !options.firmware("atarist.tos162.bin")) {
      continue;
    }
    const bool mono = model == "1040stfm";
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("monitor", std::string(mono ? "mono" : "colour"));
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
    CHECK(memory->peek(kPhysTop + 1) == (model == "megast" ? 32 : model.starts_with("1040") ? 16 : 8));
    const auto desktop = session.core().video();
    if (mono) {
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
    if (!mono) {
      CHECK(session.core().video().row(300)[300] == 0xffffffffu);
      // The title bar contains white around the drive path. A blitter
      // unable to read TOS's glyphs leaves a solid black rectangle here.
      CHECK(std::ranges::count(session.core().video().row(161).subspan(328, 80), 0xffffffffu) > 10);
    }
    session.load_state(state);
    CHECK(exercise() == expected);
  }
}
} // namespace vitrine::cores
