// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The boxes' addresses are those of MAME's src/devices/bus/astrocde/ram.cpp (BSD-3-Clause, Fabio Priuli).

#include "cores/astrocade/expansion.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>

namespace vitrine::cores::astrocade {
namespace {

struct Box {
  std::string_view id;
  std::size_t size;
  std::uint16_t base;
  bool mirrored;
  bool ports;
};
constexpr std::array<Box, 7> kBoxes = {{
    {"none", 0, 0x5000, false, false},
    {"blue-4k", 0x1000, 0x6000, false, true},
    {"blue-16k", 0x4000, 0x6000, false, true},
    {"blue-32k", 0x8000, 0x6000, false, true},
    {"viper", 0x4000, 0x6000, false, false},
    {"white", 0x8000, 0x5000, true, false},
    {"rl64", 0xB000, 0x5000, false, false},
}};

} // namespace

Expansion::Expansion(std::string_view id) {
  const auto box = std::find_if(kBoxes.begin(), kBoxes.end(), [&](const Box& other) { return other.id == id; });
  if (box == kBoxes.end()) {
    throw std::runtime_error("Astrocade: no such memory expansion: " + std::string(id));
  }
  ram_.resize(box->size);
  base_ = box->base;
  mirrored_ = box->mirrored;
  has_ports_ = box->ports;
}

void Expansion::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  ports_.fill_ram(0);
  reset();
}

std::size_t Expansion::offset(std::uint16_t address) const {
  if (address < base_ || ram_.empty()) {
    return kNowhere;
  }
  const std::size_t at = static_cast<std::size_t>(address) - base_;
  if (mirrored_) {
    return at % ram_.size();
  }
  return at < ram_.size() ? at : kNowhere;
}

std::uint8_t Expansion::read(std::uint16_t address) const {
  const std::size_t at = offset(address);
  return at != kNowhere ? ram_[at] : 0xFF;
}

void Expansion::write(std::uint16_t address, std::uint8_t value) {
  if (!protected_) {
    poke(address, value);
  }
}

void Expansion::poke(std::uint16_t address, std::uint8_t value) {
  const std::size_t at = offset(address);
  if (at != kNowhere) {
    ram_[at] = value;
  }
}

std::uint8_t Expansion::read_port(std::uint8_t port, bool tape) {
  ports_.port_a_in = 0;
  ports_.port_b_in = tape ? 1 : 0;
  return ports_.read(port);
}

void Expansion::write_port(std::uint8_t port, std::uint8_t value) { ports_.write(port, value); }

void Expansion::sync_state(emu::StateArchive& archive) {
  archive.section("astrocade_expansion", 1, [&] {
    if (!ram_.empty()) {
      archive.sync_array("ram", std::span(ram_));
    }
    archive.sync("protected", protected_);
    ports_.sync_state(archive);
  });
}

} // namespace vitrine::cores::astrocade
