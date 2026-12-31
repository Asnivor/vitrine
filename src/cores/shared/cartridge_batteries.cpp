// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cartridge_batteries.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr std::size_t kLengthBytes = 4;

void put_length(std::vector<std::uint8_t>& out, std::size_t length) {
  for (std::size_t byte = 0; byte < kLengthBytes; ++byte) {
    out.push_back(static_cast<std::uint8_t>(length >> (8 * byte)));
  }
}

// Takes a length and so many bytes from the front of `data`; nothing when it has fewer.
std::span<const std::uint8_t> take(std::span<const std::uint8_t>& data) {
  if (data.size() < kLengthBytes) {
    data = {};
    return {};
  }
  std::size_t length = 0;
  for (std::size_t byte = 0; byte < kLengthBytes; ++byte) {
    length |= static_cast<std::size_t>(data[byte]) << (8 * byte);
  }
  data = data.subspan(kLengthBytes);
  if (length > data.size()) {
    data = {};
    return {};
  }
  const auto taken = data.first(length);
  data = data.subspan(length);
  return taken;
}

// Whether it is whole, and each name is one.
bool is_packed(std::span<const std::uint8_t> data) {
  while (!data.empty()) {
    const auto name = take(data);
    const bool named = std::ranges::all_of(name, [](std::uint8_t c) { return c >= ' ' && c < 0x7F; });
    if (name.empty() || !named || data.empty() || take(data).empty()) {
      return false;
    }
  }
  return true;
}

} // namespace

void CartridgeBatteries::insert(std::string cartridge, std::span<std::uint8_t> memory) {
  remove();
  add(std::move(cartridge), memory);
}

void CartridgeBatteries::add(std::string cartridge, std::span<std::uint8_t> memory,
                             std::span<const std::uint8_t> original) {
  present_.push_back({std::move(cartridge), memory, {original.begin(), original.end()}});
  fill(present_.back());
}

void CartridgeBatteries::take_out(std::span<const std::uint8_t> memory) {
  if (const Present* present = holder(memory)) {
    keep(kept_, *present);
    present_.erase(present_.begin() + (present - present_.data()));
  }
}

void CartridgeBatteries::remove() {
  for (const Present& present : present_) {
    keep(kept_, present);
  }
  present_.clear();
}

const CartridgeBatteries::Present* CartridgeBatteries::holder(std::span<const std::uint8_t> memory) const {
  const auto found = std::ranges::find(present_, memory.data(), [](const Present& p) { return p.memory.data(); });
  return found != present_.end() ? &*found : nullptr;
}

bool CartridgeBatteries::changed(std::span<const std::uint8_t> memory) const {
  const Present* present = holder(memory);
  return present != nullptr && !std::ranges::equal(present->memory, present->original);
}

void CartridgeBatteries::kept_elsewhere(std::span<const std::uint8_t> memory) {
  if (const Present* present = holder(memory)) {
    present_[static_cast<std::size_t>(present - present_.data())].original = {memory.begin(), memory.end()};
    std::erase_if(kept_, [&](const Kept& kept) { return kept.cartridge == present->cartridge; });
  }
}

void CartridgeBatteries::fill(const Present& present) const {
  std::ranges::fill(present.memory, std::uint8_t{0});
  const auto found = std::ranges::find(kept_, present.cartridge, &Kept::cartridge);
  const std::vector<std::uint8_t>& bytes = found != kept_.end() ? found->bytes : present.original;
  std::copy_n(bytes.begin(), std::min(bytes.size(), present.memory.size()), present.memory.begin());
}

void CartridgeBatteries::keep(std::vector<Kept>& all, const Present& present) {
  std::erase_if(all, [&](const Kept& kept) { return kept.cartridge == present.cartridge; });
  std::span<const std::uint8_t> memory = present.memory;
  if (!present.original.empty()) {
    if (std::ranges::equal(memory, present.original)) {
      return;
    }
  } else {
    while (!memory.empty() && memory.back() == 0) {
      memory = memory.first(memory.size() - 1);
    }
  }
  if (!memory.empty()) {
    all.push_back({present.cartridge, {memory.begin(), memory.end()}});
  }
}

std::vector<std::uint8_t> CartridgeBatteries::pack(const std::vector<Kept>& all) {
  std::vector<std::uint8_t> data;
  for (const Kept& kept : all) {
    put_length(data, kept.cartridge.size());
    data.insert(data.end(), kept.cartridge.begin(), kept.cartridge.end());
    put_length(data, kept.bytes.size());
    data.insert(data.end(), kept.bytes.begin(), kept.bytes.end());
  }
  return data;
}

std::vector<CartridgeBatteries::Kept> CartridgeBatteries::unpack(std::span<const std::uint8_t> data) {
  std::vector<Kept> all;
  while (!data.empty()) {
    const auto cartridge = take(data);
    const auto bytes = take(data);
    if (!cartridge.empty() && !bytes.empty()) {
      all.push_back({{cartridge.begin(), cartridge.end()}, {bytes.begin(), bytes.end()}});
    }
  }
  return all;
}

std::vector<std::uint8_t> CartridgeBatteries::save_ram() const {
  std::vector<Kept> all = kept_;
  for (const Present& present : present_) {
    keep(all, present);
  }
  return pack(all);
}

void CartridgeBatteries::load_save_ram(std::span<const std::uint8_t> data) {
  if (former_size_ != 0 && data.size() >= former_size_ && !is_packed(data)) {
    kept_ = unpack(data.subspan(former_size_));
    const auto first = data.first(former_size_);
    if (std::ranges::any_of(first, [](std::uint8_t byte) { return byte != 0; })) {
      kept_.push_back({former_, {first.begin(), first.end()}});
    }
  } else {
    kept_ = unpack(data);
  }
  for (const Present& present : present_) {
    fill(present);
  }
}

bool CartridgeBatteries::put_elsewhere(std::span<const std::uint8_t> data) {
  bool changed = false;
  for (Kept& other : unpack(data)) {
    if (std::ranges::find(present_, other.cartridge, &Present::cartridge) != present_.end()) {
      continue;
    }
    const auto found = std::ranges::find(kept_, other.cartridge, &Kept::cartridge);
    if (found == kept_.end()) {
      kept_.push_back(std::move(other));
    } else if (found->bytes != other.bytes) {
      found->bytes = std::move(other.bytes);
    } else {
      continue;
    }
    changed = true;
  }
  return changed;
}

void CartridgeBatteries::sync_state(emu::StateArchive& archive) {
  archive.section("batteries", 1, [&] {
    auto data = pack(kept_);
    archive.sync_vector("kept", data);
    if (archive.is_reading()) {
      kept_ = unpack(data);
    }
  });
}

} // namespace vitrine::cores
