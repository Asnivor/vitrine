// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Olivetti M20 with its ROM and its own software, which are local files: it starts, PCOS starts from its disks and
// answers, and a run is deterministic.

#include "cores/cpm/tests/cpm_test_support.h"
#include "host/typing/typist.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "m20";
const std::filesystem::path kDisks = kLocal / "m20/disks";
const std::filesystem::path kSystemDisk = kDisks / "pcos20h.img";
constexpr int kFramesPerSecond = 68;

// How many of the picture's 131,072 dots are lit.
int lit(host::Session& session) {
  const auto view = session.core().video();
  const std::uint32_t black = view.pixels[0]; // the border
  return static_cast<int>(std::count_if(view.pixels, view.pixels + view.pitch * view.height,
                                        [&](std::uint32_t pixel) { return pixel != black; }));
}

bool ready(const std::filesystem::path& disk) { return have_firmware(kCore, true) && std::filesystem::exists(disk); }

std::unique_ptr<host::Session> start(const std::filesystem::path& disk, Settings settings = {}) {
  auto session = boot(kCore, settings);
  insert(*session, 0, disk);
  return session;
}

} // namespace

TEST_CASE("M20: each ROM tests the machine and asks for a disk (local)", "[m20][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the M20's ROMs are not in tests/data/local/firmware");
  }
  for (const char* rom : {"1.0", "2.0d", "2.0f"}) {
    INFO(rom);
    const auto session = boot(kCore, {{"rom", rom}});
    run(*session, 30 * kFramesPerSecond);
    CHECK(lit(*session) > 200);
    const double rate = session->core().refresh_rate().to_double();
    CHECK(rate > 68.1); // 750 kHz over the 40 characters by 275 lines that every ROM sets
    CHECK(rate < 68.3);
  }
}

TEST_CASE("M20: PCOS starts and answers a command (local)", "[m20][local]") {
  if (!ready(kSystemDisk)) {
    SKIP("the M20's ROMs or PCOS 2.0 are not in tests/data/local");
  }
  const auto session = start(kSystemDisk);
  run(*session, 60 * kFramesPerSecond);
  const int before = lit(*session);
  CHECK(before > 200);
  type(*session, kCore, "vl\n", 20 * kFramesPerSecond);
  CHECK(lit(*session) > before + 500);
}

TEST_CASE("M20: what MS-DOS sends to the serial port is printed (local)", "[m20][printer][local]") {
  const auto disk = kDisks / "msdos2_0.img";
  if (!ready(disk)) {
    SKIP("the M20's ROMs or its MS-DOS are not in tests/data/local");
  }
  const auto session = boot(kCore, {{"card8086", "true"}, {"rom", "2.0f"}});
  insert(*session, 0, disk);
  std::string printed;
  host::Typist typist(session->core(), kCore);
  typist.type("~1500Y~3500\n~200\n~200COPY CON AUX\n~200HELLO\n{Key Ctrl+Key Z}\n~600");
  while (typist.busy()) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
    const auto bytes = session->core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  INFO(printed);
  CHECK(printed.starts_with("hello"));
}

// The disk controller finds its place on the disk again, so the disk has to be there before it is loaded.
TEST_CASE("M20: a state from the middle of a disk's sector loads into a new machine (local)", "[m20][state][local]") {
  if (!ready(kSystemDisk)) {
    SKIP("the M20's ROMs or PCOS 2.0 are not in tests/data/local");
  }
  const auto first = start(kSystemDisk);
  run(*first, 1500); // PCOS is on its way
  for (int state_number = 0; state_number < 20; ++state_number) {
    run(*first, 7);
    const auto state = first->save_state();
    const auto second = start(kSystemDisk);
    second->load_state(state);
    CHECK(second->save_state() == state);
  }
}

TEST_CASE("M20: a machine without a memory card passes the ROM's test (local)", "[m20][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the M20's ROMs are not in tests/data/local/firmware");
  }
  // Not ROM 1.0: each of its tables of the memory (at 07CE) wants the first card's block at <<2>>C000.
  for (const char* rom : {"2.0d", "2.0f"}) {
    INFO(rom);
    const auto session = boot(kCore, {{"rom", rom}, {"memory", "128"}});
    run(*session, 30 * kFramesPerSecond);
    CHECK(lit(*session) > 200);
  }
}

TEST_CASE("M20: a run is deterministic (local)", "[m20][determinism][local]") {
  if (!ready(kSystemDisk)) {
    SKIP("the M20's ROMs or PCOS 2.0 are not in tests/data/local");
  }
  check_deterministic([] { return start(kSystemDisk); }, 1200);
}
