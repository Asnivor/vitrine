// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cartridge_batteries.h"

#include <algorithm>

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

} // namespace

void CartridgeBatteries::insert(std::string cartridge, std::span<std::uint8_t> memory) {
  remove();
  cartridge_ = std::move(cartridge);
  memory_ = memory;
  fill_memory();
}

void CartridgeBatteries::remove() {
  if (!cartridge_.empty()) {
    keep(kept_, cartridge_, memory_);
  }
  cartridge_.clear();
  memory_ = {};
}

void CartridgeBatteries::fill_memory() {
  std::ranges::fill(memory_, std::uint8_t{0});
  const auto found = std::ranges::find(kept_, cartridge_, &Kept::cartridge);
  if (found != kept_.end()) {
    const std::size_t count = std::min(found->bytes.size(), memory_.size());
    std::copy_n(found->bytes.begin(), count, memory_.begin());
  }
}

void CartridgeBatteries::keep(std::vector<Kept>& all, const std::string& cartridge,
                              std::span<const std::uint8_t> memory) {
  std::erase_if(all, [&](const Kept& kept) { return kept.cartridge == cartridge; });
  while (!memory.empty() && memory.back() == 0) {
    memory = memory.first(memory.size() - 1);
  }
  if (!memory.empty()) {
    all.push_back({cartridge, {memory.begin(), memory.end()}});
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
  if (!cartridge_.empty()) {
    keep(all, cartridge_, memory_);
  }
  return pack(all);
}

void CartridgeBatteries::load_save_ram(std::span<const std::uint8_t> data) {
  kept_ = unpack(data);
  fill_memory();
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
