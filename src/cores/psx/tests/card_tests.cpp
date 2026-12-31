// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The files that go into the memory cards' slots, and what comes out again. The console needs its own ROM (local).

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/memory_card/psx/psx_card.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using devices::PsxCardFile;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kCard1 = 2; // the slots: disc, program, two cards

Bytes save(std::size_t blocks) {
  Bytes bytes(blocks * devices::kPsxBlock, 'x');
  constexpr std::string_view kStart = "SC\x11\x01";
  std::ranges::copy(kStart, bytes.begin());
  return bytes;
}

std::vector<std::string> names(const Bytes& card) {
  std::vector<std::string> out;
  for (const auto& entry : devices::psx_saves(card)) {
    out.push_back(entry.name);
  }
  return out;
}

} // namespace

TEST_CASE("PlayStation: a card's slot takes every kind of file, and gives it back", "[psx][psxcard]") {
  TestMachine machine("psx", "scph5501");
  auto& session = machine.session();
  auto& bay = *session.core().service<emu::MediaBay>();
  REQUIRE(bay.slots()[kCard1].id == "card1");
  const auto change = [&] { // a game changes a byte of a save
    for (auto* domain : session.core().service<emu::MemoryDomains>()->domains()) {
      if (domain->name() == "Memory card 1") {
        domain->poke(devices::kPsxBlock + 100, 'y');
      }
    }
  };
  // the console's own, which came from no file
  CHECK_FALSE(bay.current(kCard1));
  REQUIRE(bay.card(kCard1));
  CHECK(devices::psx_free_blocks(bay.card(kCard1)->image) == 15);
  CHECK(devices::psx_free_blocks(bay.new_card(kCard1)->image) == 15);
  CHECK_FALSE(bay.card(0));

  Bytes card = devices::blank_psx_card();
  REQUIRE(devices::add_psx_save(card, "BASLUS-00594MGS", save(2)));
  struct Case {
    PsxCardFile kind;
    const char* name;
    const char* comes_back_as;
  };
  for (const auto& [kind, name, extension] :
       {Case{PsxCardFile::Card, "a.MCD", "mcd"}, Case{PsxCardFile::DexDrive, "b.gme", "gme"},
        Case{PsxCardFile::GameStation, "c.vgs", "vgs"}, Case{PsxCardFile::Entry, "d.mcs", ""}}) {
    INFO(name);
    const bool whole = devices::is_whole_card(kind);
    const auto file =
        whole ? devices::psx_card_file_of(kind, card) : devices::psx_save_file_of(kind, "BASLUS-00594MGS", save(2));
    session.insert_media(kCard1, file, name);
    CHECK(names(bay.card(kCard1)->image.size() == devices::kPsxCardSize
                    ? bay.card(kCard1)->image
                    : devices::psx_card_with(bay.card(kCard1)->image, "")) ==
          std::vector<std::string>{"BASLUS-00594MGS"});
    CHECK_FALSE(bay.written(kCard1, *bay.current(kCard1)));
    change();
    const auto written = bay.written(kCard1, *bay.current(kCard1));
    REQUIRE(written);
    CHECK(written->converted == !whole);
    CHECK(written->extension == (whole ? extension : "mcr"));
    if (whole) {
      CHECK(devices::psx_card_file(written->image, written->image.size()) == kind);
    }
    const Bytes back = devices::psx_card_with(written->image, "");
    CHECK(back[devices::kPsxBlock + 100] == 'y');
    // once it is in its file, it is no longer kept with the saved games
    const auto kept = session.save_ram()->size();
    bay.in_its_file(kCard1, *bay.current(kCard1));
    CHECK_FALSE(bay.written(kCard1, *bay.current(kCard1)));
    CHECK(session.save_ram()->size() + devices::kPsxCardSize <= kept);
  }
  CHECK_THROWS(session.insert_media(kCard1, Bytes(1000), "read.me"));
}

TEST_CASE("PlayStation: a state goes with a card whose file has changed since", "[psx][psxcard]") {
  const auto with = [](std::string_view name) {
    Bytes card = devices::blank_psx_card();
    devices::add_psx_save(card, name, save(1));
    return card;
  };
  TestMachine first("psx", "scph5501");
  first.session().insert_media(kCard1, with("ONE"), "games.mcr");
  const auto state = first.session().save_state();
  TestMachine later("psx", "scph5501");
  later.session().insert_media(kCard1, with("TWO"), "games.mcr");
  later.session().load_state(state);
  const auto& bay = *later.session().core().service<emu::MediaBay>();
  CHECK(names(bay.card(kCard1)->image) == std::vector<std::string>{"ONE"});
  CHECK(bay.written(kCard1, *bay.current(kCard1)));

  TestMachine other("psx", "scph5501");
  other.session().insert_media(kCard1, with("TWO"), "others.mcr");
  CHECK_THROWS(other.session().load_state(state));
}
