// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amstradcpc/aleste.h"

#include <span>
#include <utility>

namespace vitrine::cores::cpc {

namespace {

constexpr std::uint8_t kPageMask = AlesteBoard::kPages - 1;

} // namespace

AlesteBoard::AlesteBoard(std::vector<std::uint8_t> colour_rom) : colour_rom_(std::move(colour_rom)) {
  colour_rom_.resize(kColourRomSize, 0);
  // A Thursday, and the date the makers' SETUP itself starts from when the battery is flat: the same for every run.
  clock_.set_time(93, 10, 14, 5, 0, 0, 0);
}

void AlesteBoard::write_page(std::uint16_t port, std::uint8_t value) {
  registers_[register_of((port >> 8) & 3)] = static_cast<std::uint8_t>(value & 0x3F);
}

// Any IN with A15 low (D89, whose other three outputs are not connected).
std::uint8_t AlesteBoard::read_page(std::uint16_t port) const {
  return static_cast<std::uint8_t>(0xE0 | (registers_[register_of((port >> 8) & 3)] & kPageMask));
}

int AlesteBoard::page(int section) const {
  if (mapper_on()) {
    return registers_[static_cast<std::size_t>(section)] & kPageMask;
  }
  // the MAPPER PROM: the 6128's eight configurations, with two more banks for the last four
  constexpr std::array<std::array<std::uint8_t, 4>, 4> kArrangements = {
      {{0, 1, 2, 3}, {0, 1, 2, 7}, {4, 5, 6, 7}, {0, 3, 2, 7}}};
  const int configuration = registers_[0];
  if ((configuration & 0x04) == 0) {
    return kArrangements[static_cast<std::size_t>(configuration & 3)][static_cast<std::size_t>(section)];
  }
  if (section != 1) {
    return section;
  }
  const int bank = (configuration & 0x10) != 0 ? 12 : (configuration & 0x08) != 0 ? 8 : 4;
  return bank + (configuration & 3);
}

std::uint32_t AlesteBoard::colour(std::uint8_t ink_write) const {
  const std::size_t at = (mapper_on() ? 0x500u : 0x100u) + ink_write;
  const std::uint32_t code = colour_rom_[at];
  constexpr std::uint32_t kStep = 0xFF / 3;
  const std::uint32_t red = (code & 3) * kStep;
  const std::uint32_t green = ((code >> 2) & 3) * kStep;
  const std::uint32_t blue = ((code >> 4) & 3) * kStep;
  return 0xFF000000u | (red << 16) | (green << 8) | blue;
}

void AlesteBoard::write_timer(std::uint16_t port, std::uint8_t port_a) {
  constexpr int kControl = 3;
  const int reg = port & 3;
  timer_.write(reg, port_a);
  if (reg == kControl && (port_a >> 6) == kBandChannel) {
    band_programmed_ = true;
  }
}

void AlesteBoard::clock_strobes(int port_c, int port_a) {
  if (!clock_selected()) {
    strobes_ = 0;
    return;
  }
  constexpr int kRead = 1;
  constexpr int kAddress = 2;
  constexpr int kData = 4;
  const int now = port_c & (kRead | kAddress | kData);
  const int rising = now & ~strobes_;
  strobes_ = now;
  if ((now & kAddress) != 0) {
    clock_.set_address(static_cast<std::uint8_t>(port_a));
  }
  if ((rising & kData) != 0 && (now & kRead) == 0) {
    clock_.write(static_cast<std::uint8_t>(port_a));
  }
}

void AlesteBoard::sync_state(emu::StateArchive& ar) {
  ar.section("Aleste", 1, [&] {
    ar.sync("extend", extend_);
    ar.sync_array("registers", std::span(registers_));
    timer_.sync_state(ar);
    ar.sync("cursor", cursor_);
    ar.sync("band_programmed", band_programmed_);
    clock_.sync_state(ar);
    ar.sync("strobes", strobes_);
  });
}

} // namespace vitrine::cores::cpc
