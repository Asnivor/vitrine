// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

struct Memory {
  std::string core, model, slot;
  std::size_t size;
  TestMachine::Sync sync{};
};

} // namespace

TEST_CASE("Consoles' memories for saved games come from files, and go back into them", "[savedgames]") {
  for (const Memory& kind : {Memory{"neogeo", "", "card", 0x800}, Memory{"pcfx", "", "memory", 0x8000},
                             Memory{"pcfx", "", "card", 0x20000, {{"card", true}}},
                             Memory{"threedo", "", "memory", 0x8000}, Memory{"vis", "", "card", 0x8000}}) {
    DYNAMIC_SECTION(kind.core << " " << kind.slot) {
      TestMachine machine(kind.core, kind.model, kind.sync);
      auto& session = machine.session();
      const auto& bay = *session.core().service<emu::MediaBay>();
      const auto& save_ram = *session.core().service<emu::SaveRam>();
      const auto slots = bay.slots();
      const auto at = std::ranges::find(slots, kind.slot, &emu::MediaSlot::id);
      REQUIRE(at != slots.end());
      const auto slot = static_cast<std::size_t>(at - slots.begin());

      const auto blank = bay.new_card(slot);
      REQUIRE(blank);
      CHECK(blank->image.size() == kind.size);
      auto file = blank->image;
      file.back() = 0x5A;
      session.insert_media(slot, file, "card.sav");
      const auto card = bay.card(slot);
      REQUIRE(card);
      CHECK(std::ranges::equal(card->image, file));
      CHECK(card->extension == "sav");
      CHECK_FALSE(bay.written(slot, 0));
      CHECK_THROWS(session.insert_media(slot, std::vector<std::uint8_t>(kind.size - 1), "short.sav"));

      const auto state = session.save_state();
      session.eject_media(slot); // the machine's own again
      CHECK(std::ranges::equal(bay.card(slot)->image, blank->image));
      session.insert_media(slot, file, "card.sav");
      session.load_state(state);
      CHECK(std::ranges::equal(bay.card(slot)->image, file));
      CHECK(save_ram.save_ram().size() < 2 * kind.size + 200);
    }
  }
}
