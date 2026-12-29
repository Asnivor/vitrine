// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/saturn/manager.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::cores::saturn::Manager;

namespace {

class Rest final : public Manager::Console {
public:
  void manager_interrupt() override { ++interrupts; }
  void pad_interrupt() override {}
  void latch_beam(int, int) override {}
  void set_second_processor(bool) override {}
  void set_sound_processor(bool) override {}
  void reset_console() override {}
  void change_clock(bool) override {}
  void raise_nmi() override {}
  [[nodiscard]] bool faster_clock() const override { return false; }

  int interrupts = 0;
};

constexpr std::uint32_t kIn0 = 0x01, kIn1 = 0x03, kIn2 = 0x05, kCommand = 0x1F, kStatus = 0x61, kBusy = 0x63;

void ask_for_all(Manager& manager, std::int64_t now) {
  manager.write(kBusy, 1, now);
  manager.write(kIn0, 0x01, now); // the clock and the rest
  manager.write(kIn1, 0x08, now); // and the controllers, at the best moment
  manager.write(kIn2, 0xF0, now);
  manager.write(kCommand, 0x10, now);
}

} // namespace

// Baku Baku Animal ends its last report while the manager has the next command already.
TEST_CASE("Saturn manager: a stop during the next report's work leaves its orders alone", "[saturn]") {
  Rest rest;
  Manager manager(rest);
  manager.reset();
  constexpr std::uint8_t kControllers = 0x80, kMore = 0x20;

  SECTION("without a stop the controllers come after the clock") {
    ask_for_all(manager, 0);
    manager.run_to(100'000);
    CHECK(rest.interrupts == 1);
    CHECK((manager.read(kStatus) & (kControllers | kMore)) == kMore);
    manager.write(kIn0, 0x80, 100'000);
    manager.before_vblank();
    CHECK(rest.interrupts == 2);
    CHECK((manager.read(kStatus) & kControllers) != 0);
  }
  SECTION("with it the clock comes alone") {
    ask_for_all(manager, 0);
    manager.write(kIn0, 0x40, 3'000);
    manager.run_to(100'000);
    CHECK(rest.interrupts == 1);
    CHECK((manager.read(kStatus) & (kControllers | kMore)) == 0);
    CHECK((manager.read(kBusy) & 1) == 0);
    manager.before_vblank();
    CHECK(rest.interrupts == 1);
    manager.vblank();
    ask_for_all(manager, 200'000);
    manager.run_to(300'000);
    CHECK((manager.read(kStatus) & (kControllers | kMore)) == kMore);
  }
}
