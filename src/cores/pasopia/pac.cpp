// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PACs' ports are documented by MAME (src/devices/bus/pasopia, BSD-3-Clause, AJR).

#include "cores/pasopia/pac.h"

#include "common/hash.h"

#include <bit>
#include <span>
#include <stdexcept>

namespace vitrine::cores::pasopia {
namespace {

enum Port { kAddressLow, kAddressHigh, kDataOrAddressTop };

constexpr std::uint8_t kNothing = 0xFF;

} // namespace

std::vector<std::uint8_t>& PacSlot::ram() {
  auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->value.memory : own_;
}

std::uint8_t PacSlot::read() {
  const auto& memory = ram();
  if (!memory.empty()) {
    return memory[address_ & (memory.size() - 1)];
  }
  return kanji_.empty() ? kNothing : kanji_[address_ & (kanji_.size() - 1)];
}

void PacSlot::write(int port, std::uint8_t value) {
  switch (port) {
  case kAddressLow:
    address_ = (address_ & 0x1FF00) | value;
    break;
  case kAddressHigh:
    address_ = (address_ & 0x100FF) | (static_cast<std::uint32_t>(value) << 8);
    break;
  case kDataOrAddressTop: {
    auto& memory = ram();
    if (!memory.empty()) {
      memory[address_ & (memory.size() - 1)] = value;
    } else {
      address_ = (address_ & 0xFFFF) | (static_cast<std::uint32_t>(value & 1) << 16);
    }
    break;
  }
  default:
    break;
  }
}

std::size_t PacSlot::add(std::vector<std::uint8_t> image, std::string name) {
  if (image.size() < kSmallest || image.size() > kLargest || !std::has_single_bit(image.size())) {
    throw std::runtime_error("Not a RAM PAC's image: those are of 16K, 32K or 64K");
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  RamPac pac{image, std::move(image)};
  return enqueue(std::move(name), hash, std::move(pac));
}

std::optional<emu::MediaBay::Written> PacSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size()) {
    return std::nullopt;
  }
  const RamPac& pac = queue_.entries()[index].value;
  if (pac.memory == pac.as_inserted) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{pac.memory, slot_.extensions.front()};
}

void PacSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      archive.sync_vector("memory", entry.value.memory);
    }
    archive.sync_vector("own", own_);
    archive.sync("address", address_);
  });
}

} // namespace vitrine::cores::pasopia
