// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i80186_peripherals/i80186_peripherals.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using Chip = vitrine::devices::I80186Peripherals;

constexpr std::uint16_t kEnable = Chip::kTimerEnable | Chip::kTimerInhibit;

Chip fresh_chip() {
  Chip chip;
  chip.reset(0);
  return chip;
}

// 64K of memory and 256 bytes of ports.
struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 0x100> ports{};

  std::uint8_t& at(bool in_memory, std::uint32_t address) {
    return in_memory ? memory[address & 0xFFFF] : ports[address & 0xFF];
  }
  std::uint16_t dma_read(bool in_memory, std::uint32_t address, bool word) {
    const int low = at(in_memory, address);
    return static_cast<std::uint16_t>(word ? low | at(in_memory, address + 1) << 8 : low);
  }
  void dma_write(bool in_memory, std::uint32_t address, std::uint16_t value, bool word) {
    at(in_memory, address) = static_cast<std::uint8_t>(value);
    if (word) {
      at(in_memory, address + 1) = static_cast<std::uint8_t>(value >> 8);
    }
  }
};

} // namespace

TEST_CASE("80186 peripherals: after a reset everything is masked and at FF00", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  CHECK(chip.answers(0xFF22));
  CHECK_FALSE(chip.answers(0xFE22));
  CHECK(chip.read(Chip::kMask) == 0x00FD);
  CHECK(chip.read(Chip::kRelocation) == 0x20FF);
  CHECK(chip.read(Chip::kChipSelects) == 0xFFFB);
  chip.write(Chip::kRelocation, 0x2004);
  CHECK(chip.answers(0x0422));
}

TEST_CASE("80186 peripherals: a timer interrupts every four clocks times its maximum", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  chip.write(Chip::kTimerControl, 0x0000);
  chip.write(Chip::kTimer0 + 2, 100);
  chip.write(Chip::kTimer0 + 6, kEnable | Chip::kTimerInterrupt | Chip::kTimerContinuous);
  CHECK(chip.next_event() == 400);
  CHECK(chip.timer_period(0) == 400);
  chip.advance_to(399);
  CHECK_FALSE(chip.interrupt_request());
  CHECK(chip.read(Chip::kTimer0) == 99);
  chip.advance_to(400);
  REQUIRE(chip.interrupt_request());
  CHECK(chip.read(Chip::kTimer0) == 0);
  CHECK((chip.read(Chip::kTimer0 + 6) & Chip::kTimerMaximumReached) != 0);
  CHECK(chip.acknowledge().vector == 0x08);
  chip.advance_to(800);
  CHECK_FALSE(chip.interrupt_request()); // still in service
  chip.write(Chip::kEndOfInterrupt, 0x0008);
  CHECK(chip.interrupt_request());
}

TEST_CASE("80186 peripherals: one count, two maxima and the prescaler", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  SECTION("a timer that isn't continuous stops") {
    chip.write(Chip::kTimer1 + 2, 10);
    chip.write(Chip::kTimer1 + 6, kEnable);
    chip.advance_to(1000);
    CHECK((chip.read(Chip::kTimer1 + 6) & Chip::kTimerEnable) == 0);
    CHECK(chip.read(Chip::kTimer1) == 0);
  }
  SECTION("the output shows which maximum is in use") {
    chip.write(Chip::kTimer0 + 2, 10);
    chip.write(Chip::kTimer0 + 4, 30);
    chip.write(Chip::kTimer0 + 6, kEnable | Chip::kTimerAlternate | Chip::kTimerContinuous);
    CHECK(chip.timer_period(0) == 160);
    CHECK(chip.timer_output(0));
    chip.advance_to(40);
    CHECK_FALSE(chip.timer_output(0));
    chip.advance_to(159);
    CHECK_FALSE(chip.timer_output(0));
    chip.advance_to(160);
    CHECK(chip.timer_output(0));
  }
  SECTION("timer 2 drives timer 0") {
    chip.write(Chip::kTimer0 + 2, 3);
    chip.write(Chip::kTimer0 + 6, kEnable | Chip::kTimerPrescaled | Chip::kTimerInterrupt | Chip::kTimerContinuous);
    chip.write(Chip::kTimer2 + 2, 5);
    chip.write(Chip::kTimer2 + 6, kEnable | Chip::kTimerContinuous);
    chip.write(Chip::kTimerControl, 0x0000);
    CHECK(chip.timer_period(0) == 60);
    chip.advance_to(59);
    CHECK_FALSE(chip.interrupt_request());
    chip.advance_to(60);
    CHECK(chip.interrupt_request());
  }
  SECTION("a write without INH leaves the timer running") {
    chip.write(Chip::kTimer2 + 2, 1000);
    chip.write(Chip::kTimer2 + 6, kEnable);
    chip.write(Chip::kTimer2 + 6, Chip::kTimerInterrupt);
    CHECK((chip.read(Chip::kTimer2 + 6) & Chip::kTimerEnable) != 0);
  }
  SECTION("the input counts") {
    chip.write(Chip::kTimer0 + 2, 2);
    chip.write(Chip::kTimer0 + 6, kEnable | Chip::kTimerExternal | Chip::kTimerContinuous);
    chip.advance_to(1000);
    CHECK(chip.read(Chip::kTimer0) == 0);
    chip.set_timer_input(0, false);
    chip.set_timer_input(0, true);
    CHECK(chip.read(Chip::kTimer0) == 1);
  }
}

TEST_CASE("80186 peripherals: pins, priorities and cascading", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  chip.write(Chip::kInt0Control, 0x0021);     // cascaded, priority 1
  chip.write(Chip::kInt3Control, 0x0000);     // priority 0
  chip.write(Chip::kInt0Control + 2, 0x0012); // INT1: level, priority 2
  chip.set_interrupt_pin(0, true);
  chip.set_interrupt_pin(1, true);
  auto taken = chip.acknowledge();
  CHECK(taken.cascade == 0);
  CHECK_FALSE(chip.interrupt_request()); // INT1 waits
  chip.set_interrupt_pin(3, true);
  REQUIRE(chip.interrupt_request()); // a higher one doesn't
  CHECK(chip.acknowledge().vector == 0x0F);
  CHECK(chip.read(Chip::kInService) == 0x90);
  chip.write(Chip::kEndOfInterrupt, 0x8000); // the highest in service first
  CHECK(chip.read(Chip::kInService) == 0x10);
  chip.write(Chip::kEndOfInterrupt, 0x000C);
  taken = chip.acknowledge();
  CHECK(taken.vector == 0x0D);
  chip.write(Chip::kEndOfInterrupt, 0x000D);
  CHECK(chip.interrupt_request()); // a level that is still there asks again
  chip.set_interrupt_pin(1, false);
  CHECK_FALSE(chip.interrupt_request());
  chip.set_interrupt_pin(0, false);
  chip.set_interrupt_pin(0, true);
  CHECK((chip.read(Chip::kPollStatus) & 0x8000) != 0);
  CHECK(chip.read(Chip::kPoll) == 0x800C);
  CHECK(chip.read(Chip::kPollStatus) == 0);
}

TEST_CASE("80186 peripherals: a DMA channel follows its request", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  Bus bus;
  bus.ports[0x40] = 0x5A;
  chip.write(Chip::kDma1Control, 0x0000);
  chip.write(Chip::kDma1 + 0x0, 0x0040);
  chip.write(Chip::kDma1 + 0x4, 0x1000);
  chip.write(Chip::kDma1 + 0x8, 2);
  chip.write(Chip::kDma1 + 0xA, Chip::kDmaDestinationMemory | Chip::kDmaDestinationUp | Chip::kDmaStopAtZero |
                                    Chip::kDmaInterruptAtZero | 0x40 | Chip::kDmaChange | Chip::kDmaStart);
  CHECK_FALSE(chip.dma_due());
  chip.set_dma_request(1, true);
  REQUIRE(chip.dma_due());
  CHECK(chip.transfer(bus) == 8);
  CHECK(bus.memory[0x1000] == 0x5A);
  bus.ports[0x40] = 0xA5;
  CHECK(chip.transfer(bus) == 8);
  CHECK(bus.memory[0x1001] == 0xA5);
  CHECK_FALSE(chip.dma_due());
  REQUIRE(chip.interrupt_request());
  CHECK(chip.acknowledge().vector == 0x0B);
  CHECK((chip.read(Chip::kDma1 + 0xA) & Chip::kDmaStart) == 0);
}

TEST_CASE("80186 peripherals: words without a request, and a pace set by timer 2", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  Bus bus;
  for (std::size_t i = 0; i < 8; ++i) {
    bus.memory[0x2000 + i] = static_cast<std::uint8_t>(i + 1);
  }
  constexpr std::uint16_t kCopy = Chip::kDmaDestinationMemory | Chip::kDmaDestinationUp | Chip::kDmaSourceMemory |
                                  Chip::kDmaSourceUp | Chip::kDmaWords | Chip::kDmaChange | Chip::kDmaStart;
  chip.write(Chip::kDma0 + 0x0, 0x2000);
  chip.write(Chip::kDma0 + 0x4, 0x3000);
  chip.write(Chip::kDma0 + 0x8, 4);
  SECTION("at once") {
    chip.write(Chip::kDma0 + 0xA, kCopy);
    int transfers = 0;
    while (chip.dma_due()) {
      (void)chip.transfer(bus);
      ++transfers;
    }
    CHECK(transfers == 4);
    CHECK(bus.memory[0x3007] == 8);
  }
  SECTION("by the timer") {
    chip.write(Chip::kTimer2 + 2, 25);
    chip.write(Chip::kTimer2 + 6, kEnable | Chip::kTimerContinuous);
    chip.write(Chip::kDma0 + 0xA, kCopy | Chip::kDmaTimerRequest);
    CHECK_FALSE(chip.dma_due());
    CHECK(chip.next_event() == 100);
    chip.advance_to(100);
    REQUIRE(chip.dma_due());
    (void)chip.transfer(bus);
    CHECK_FALSE(chip.dma_due());
    CHECK(bus.memory[0x3001] == 2);
  }
}

TEST_CASE("80186 peripherals: a state comes back as it was", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  chip.write(Chip::kTimerControl, 0x0001);
  chip.write(Chip::kTimer0 + 2, 77);
  chip.write(Chip::kTimer0 + 6, kEnable | Chip::kTimerInterrupt | Chip::kTimerContinuous);
  chip.advance_to(100);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  chip.sync_state(writer);
  Chip other = fresh_chip();
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.sync_state(reader);
  CHECK(other.next_event() == chip.next_event());
  other.advance_to(400);
  chip.advance_to(400);
  CHECK(other.interrupt_request());
  CHECK(other.read(Chip::kTimer0) == chip.read(Chip::kTimer0));
}

TEST_CASE("80186 peripherals: the poll cycle acknowledges an edge request once", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  chip.write(Chip::kInt0Control, 0x0000);
  chip.set_interrupt_pin(0, true);
  REQUIRE(chip.interrupt_request());
  CHECK(chip.read(Chip::kPollStatus) == 0x800C);
  CHECK(chip.read(Chip::kPoll) == 0x800C);
  CHECK_FALSE(chip.interrupt_request());
  CHECK(chip.read(Chip::kPollStatus) == 0);
}

TEST_CASE("80186 peripherals: DMA priority selects a channel and equal channels take turns", "[i80186_peripherals]") {
  Chip chip = fresh_chip();
  Bus bus;
  bus.ports[0x40] = 0x11;
  bus.ports[0x41] = 0x22;
  for (const std::size_t channel : {std::size_t{0}, std::size_t{1}}) {
    const std::uint16_t base = channel == 0 ? Chip::kDma0 : Chip::kDma1;
    chip.write(base + 0x0, static_cast<std::uint16_t>(channel == 0 ? 0x0040 : 0x0041));
    chip.write(base + 0x4, static_cast<std::uint16_t>(channel == 0 ? 0x1000 : 0x1001));
    chip.write(base + 0x8, 1);
    chip.write(base + 0xA, Chip::kDmaDestinationMemory | Chip::kDmaDestinationUp | Chip::kDmaStopAtZero |
                               Chip::kDmaChange | Chip::kDmaStart | (channel == 1 ? Chip::kDmaPriority : 0));
  }
  chip.set_dma_request(0, true);
  chip.set_dma_request(1, true);
  REQUIRE(chip.dma_due());
  CHECK(chip.transfer(bus) == 8);
  CHECK(bus.memory[0x1001] == 0x22);
  REQUIRE(chip.dma_due());
  CHECK(chip.transfer(bus) == 8);
  CHECK(bus.memory[0x1000] == 0x11);
  CHECK_FALSE(chip.dma_due());
}
