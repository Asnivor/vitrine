// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// EACA's Genie III. Its ROMs and disks are local files; without them every test here is skipped.

#include "cores/shared/tests/test_machine.h"
#include "cores/trs80/genie3.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDisks = cores::testing::kLocalData / "trs80/genie3";
const std::filesystem::path kGdosDisks = kDisks / "TCS-Trommeschlaeger-Genie-IIIs-GDos-2.4-main/DMK";

// The video RAM as text, the inverse characters as the plain ones.
std::string screen(TestMachine& machine) {
  std::string out;
  for (int address = 0; address < 0x800; ++address) {
    const int code = machine.peek(static_cast<std::uint16_t>(address), "Video RAM") & 0x7F;
    out += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
  }
  return out;
}
bool wait_for(TestMachine& machine, std::string_view text, int frames) {
  return machine.run_until([&] { return screen(machine).find(text) != std::string::npos; }, frames);
}

} // namespace

TEST_CASE("Genie III: every key of its keyboard has a control and a host key (local)", "[trs80][genie3][local]") {
  TestMachine machine("trs80", "GenieIII");
  cores::testing::check_controls(machine);
  const auto bindings = machine.session().factory().default_bindings();
  for (const auto& row : cores::trs80::genie3_keyboard_rows()) {
    for (const auto& key : row.keys) {
      if (*key.control != '\0') {
        INFO(key.control);
        CHECK(bindings.contains(key.control));
      }
    }
  }
}

// The boot ROM writes nothing while it waits for a disk: the picture is dark, and the 6845 runs with the ROM's values.
TEST_CASE("Genie III: with no disk it waits, and starts from one that is put in later (local)",
          "[trs80][genie3][local]") {
  TestMachine machine("trs80", "GenieIII");
  machine.run(300);
  CHECK(screen(machine).find("A>") == std::string::npos);
  machine.insert_file("disk1", kDisks / "cpm22x-g3.dmk");
  const bool started = wait_for(machine, "A>", 3000);
  INFO(screen(machine));
  CHECK(started);
}

TEST_CASE("Genie III: CP/M 2.2 starts and answers (local)", "[trs80][genie3][local]") {
  TestMachine machine("trs80", "GenieIII");
  machine.insert_file("disk1", kDisks / "cpm22x-g3.dmk");
  const bool started = wait_for(machine, "A>", 2000);
  INFO(screen(machine));
  REQUIRE(started);
  machine.type("DIR\n");
  const bool listed = wait_for(machine, "COM", 600);
  INFO(screen(machine));
  CHECK(listed);
}

TEST_CASE("Genie III: G-DOS starts (local)", "[trs80][genie3][local]") {
  for (const char* const name : {"g3gd21-1.dmk", "g3gd24-1.dmk"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("trs80", "GenieIII");
      machine.insert_file("disk1", kGdosDisks / name);
      const bool started = wait_for(machine, "Befehlseingabe", 2000);
      INFO(screen(machine));
      CHECK(started);
    }
  }
}
