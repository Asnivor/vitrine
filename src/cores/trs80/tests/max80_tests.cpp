// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Lobo MAX-80. Its boot ROM and disks are local files; without them every test here is skipped.

#include "cores/shared/tests/test_machine.h"
#include "cores/trs80/max80.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDisks = cores::testing::kLocalData / "trs80/max80";
constexpr std::string_view kCpmDisk = "cpm30use.imd";
constexpr std::string_view kLdosDisk = "ldm-513.dsk";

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

TEST_CASE("MAX-80: every key of its keyboard has a control and a host key (local)", "[trs80][max80][local]") {
  TestMachine machine("trs80", "MAX80");
  cores::testing::check_controls(machine);
  const auto bindings = machine.session().factory().default_bindings();
  for (const auto& row : cores::trs80::max80_keyboard_rows()) {
    for (const auto& key : row.keys) {
      if (*key.control != '\0') {
        INFO(key.control);
        CHECK(bindings.contains(key.control));
      }
    }
  }
}

TEST_CASE("MAX-80: CP/M 3 starts from an 8-inch disk and answers (local)", "[trs80][max80][local]") {
  TestMachine machine("trs80", "MAX80");
  machine.insert_file("disk1", kDisks / kCpmDisk);
  const bool started = wait_for(machine, "A>", 3000);
  INFO(screen(machine));
  REQUIRE(started);
  machine.run(30);
  machine.type("DIR\n");
  const bool listed = wait_for(machine, "COM", 600);
  INFO(screen(machine));
  CHECK(listed);
  CHECK(machine.session().core().video().width == 768);
}

TEST_CASE("MAX-80: LDOS starts from a 5.25-inch disk and answers (local)", "[trs80][max80][local]") {
  TestMachine machine("trs80", "MAX80");
  machine.insert_file("disk1", kDisks / kLdosDisk);
  const bool started = wait_for(machine, "LDOS", 3000);
  INFO(screen(machine));
  REQUIRE(started);
}

TEST_CASE("MAX-80: with no disk it beeps, and starts from one put in later (local)", "[trs80][max80][local]") {
  TestMachine machine("trs80", "MAX80");
  machine.run(120);
  int loud = 0;
  // the first beep says that it is on; the next, eight seconds later, that the drive didn't answer
  for (int frame = 0; frame < 600; ++frame) {
    machine.run(1);
    const auto samples = machine.session().core().audio().samples;
    loud += std::any_of(samples.begin(), samples.end(), [](std::int16_t sample) { return sample != 0; }) ? 1 : 0;
  }
  CHECK(loud > 0);
  machine.insert_file("disk1", kDisks / kLdosDisk); // (without a disk it had taken the drive for a 5.25-inch one)
  CHECK(wait_for(machine, "LDOS", 3000));
}

TEST_CASE("MAX-80: a savestate halfway into CP/M replays the run (local)", "[trs80][max80][local]") {
  TestMachine machine("trs80", "MAX80");
  machine.insert_file("disk1", kDisks / kCpmDisk);
  cores::testing::check_replay(machine, 600, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}
