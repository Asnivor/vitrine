// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/exelmemoire.h"

#include "devices/storage/cartridge/exelmemoire/exelmemoire_image.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::exl100 {
namespace {

constexpr std::uint16_t kRam = 0x8000, kRamEnd = 0xC000, kRom = 0xD000, kRomEnd = 0xF000;

} // namespace

Exelmemoire::Exelmemoire(std::vector<std::uint8_t> rom, int volumes, std::function<void()> exchanged)
    : QueuedSlot({"cram", "Exelmemoire", {"cram", "bkp"}, true}), rom_(std::move(rom)), volumes_(volumes),
      exchanged_(std::move(exchanged)) {}

std::optional<std::uint8_t> Exelmemoire::read(std::uint16_t address) const {
  if (address >= kRam && address < kRamEnd) {
    return ram_[static_cast<std::size_t>(volume_) * kVolume + (address - kRam)];
  }
  if (address >= kRom && address < kRomEnd && !rom_.empty()) {
    return rom_[address - kRom];
  }
  return std::nullopt;
}

void Exelmemoire::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kRam && address < kRamEnd) {
    ram_[static_cast<std::size_t>(volume_) * kVolume + (address - kRam)] = value;
  }
}

std::size_t Exelmemoire::add(std::vector<std::uint8_t> image, std::string name) {
  if (image.empty()) {
    throw std::runtime_error(name + " is empty");
  }
  image = devices::exelmemoire_contents(image);
  if (image.size() > size()) {
    throw std::runtime_error(name + " is too large for this Exelmemoire");
  }
  image.resize(size());
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(image));
}

void Exelmemoire::select(std::optional<std::size_t> index) {
  if (index == queue_.current()) {
    return;
  }
  if (auto* entry = queue_.current_entry()) { // it keeps what was written to it
    std::copy_n(ram_.begin(), size(), entry->value.begin());
  } else {
    own_ = ram_;
  }
  QueuedSlot::select(index);
}

void Exelmemoire::changed(bool restored) {
  if (restored) {
    return; // the state has the memory
  }
  if (const auto* entry = queue_.current_entry()) {
    ram_.fill(0);
    std::ranges::copy(entry->value, ram_.begin());
  } else {
    ram_ = own_;
  }
  exchanged_();
}

std::optional<emu::MediaBay::Written> Exelmemoire::written(std::size_t index) const {
  if (index >= queue_.size()) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  std::vector<std::uint8_t> image = entry.value;
  if (queue_.current() == index) {
    std::copy_n(ram_.begin(), size(), image.begin());
  }
  if (fnv1a64(std::as_bytes(std::span(image))) == entry.hash) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{std::move(image), "cram", !entry.name.ends_with(".cram"), ""};
}

std::vector<std::uint8_t> Exelmemoire::save_ram() const {
  const auto& own = queue_.current() ? own_ : ram_;
  return {own.begin(), own.begin() + static_cast<std::ptrdiff_t>(size())};
}

void Exelmemoire::load_save_ram(std::span<const std::uint8_t> data) {
  auto& own = queue_.current() ? own_ : ram_;
  own.fill(0);
  if (data.size() == size()) {
    std::ranges::copy(data, own.begin());
  }
}

void Exelmemoire::sync_state(emu::StateArchive& archive) {
  archive.section("exelmemoire", 1, [&] {
    sync_queue(archive);
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("own", std::span(own_));
    archive.sync("volume", volume_);
  });
}

} // namespace vitrine::cores::exl100
