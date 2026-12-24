// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ut88/quasi_disk.h"

#include "common/hash.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::ut88 {

QuasiDisk::QuasiDisk(std::size_t banks)
    : QueuedSlot({"quasidisk", "Quasi-disk contents", {"ramdisk", "bin"}, false}), banks_(banks),
      own_{std::vector<std::uint8_t>(banks * kBankSize), false}, memory_(&own_) {}

void QuasiDisk::write(std::uint16_t address, std::uint8_t value) {
  bank_[address] = value;
  memory_->modified = true;
}

void QuasiDisk::write_port(std::uint8_t value) {
  port_ = value;
  bank_ = nullptr;
  for (std::size_t bank = 0; bank < banks_; ++bank) {
    if (((value >> bank) & 1) == 0) {
      bank_ = memory_->bytes.data() + bank * kBankSize;
      return;
    }
  }
}

void QuasiDisk::power_on() {
  std::ranges::fill(own_.bytes, std::uint8_t{0});
  reset();
}

std::size_t QuasiDisk::add(std::vector<std::uint8_t> image, std::string name) {
  if (image.empty() || image.size() % kBankSize != 0) {
    throw std::runtime_error("Not a quasi-disk's contents: they are 64K, or a multiple of it");
  }
  if (image.size() > own_.bytes.size()) {
    throw std::runtime_error("These contents are of a larger quasi-disk than the machine has");
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  image.resize(own_.bytes.size(), 0);
  return enqueue(std::move(name), hash,
                 std::make_shared<QuasiDiskContents>(QuasiDiskContents{std::move(image), false}));
}

std::optional<emu::MediaBay::Written> QuasiDisk::written(std::size_t index) const {
  if (index >= queue_.size() || !queue_.entries()[index].value->modified) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{queue_.entries()[index].value->bytes, slot_.extensions.front()};
}

void QuasiDisk::changed(bool /*restored*/) {
  auto* entry = queue_.current_entry();
  memory_ = entry != nullptr ? entry->value.get() : &own_;
  if (entry != nullptr) {
    std::ranges::fill(own_.bytes, std::uint8_t{0});
  }
  write_port(port_);
}

void QuasiDisk::sync_state(emu::StateArchive& archive) {
  archive.section("quasi_disk", 1, [&] {
    sync_queue(archive);
    archive.sync("port", port_);
    archive.sync("modified", memory_->modified);
    archive.sync_array("memory", std::span(memory_->bytes));
    write_port(port_);
  });
}

} // namespace vitrine::cores::ut88
