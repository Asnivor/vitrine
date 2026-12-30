// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/disc_slot.h"

#include "common/hash.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::cores {

DiscSlot::DiscSlot(std::string id, std::string label, Insert insert, bool subcode)
    : QueuedSlot({std::move(id), std::move(label), {"iso", "cue", "chd"}}), insert_(std::move(insert)),
      subcode_(subcode) {}

std::size_t DiscSlot::add(std::vector<std::uint8_t> image, std::string name) {
  std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  auto disc = devices::optical::cd_from_image(image, subcode_);
  look_up_subcode(disc, hash, name);
  return enqueue(std::move(name), hash, std::move(disc));
}

void DiscSlot::add_subcode(Disc& disc, std::uint64_t& identity, std::span<const std::uint8_t> bytes) {
  constexpr std::string_view kSbi = "SBI";
  auto altered = std::make_shared<devices::optical::CdImage>(*disc);
  altered->load_subcode(bytes, std::ranges::equal(bytes.first(std::min(bytes.size(), kSbi.size())), kSbi));
  identity ^= fnv1a64(std::as_bytes(bytes));
  disc = std::move(altered);
}

void DiscSlot::look_up_subcode(Disc& disc, std::uint64_t& identity, std::string_view name) const {
  if (subcode_ && find_subcode_ && !disc->has_subcode()) {
    if (const auto bytes = find_subcode_(*disc, name); !bytes.empty()) {
      add_subcode(disc, identity, bytes);
    }
  }
}

std::shared_ptr<const devices::optical::CdImage> DiscSlot::read_disc(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  std::vector<std::uint8_t> image(file ? static_cast<std::size_t>(file.tellg()) : 0);
  file.seekg(0);
  if (!file.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(image.size()))) {
    throw std::runtime_error("The disc's file can't be read.");
  }
  return devices::optical::cd_from_image(image);
}

std::optional<std::size_t> DiscSlot::add_file(const std::filesystem::path& path, std::string name,
                                              std::uint64_t identity) {
  auto disc = read_disc(path);
  if (subcode_) {
    for (const auto* suffix : {".sbi", ".lsd", ".SBI", ".LSD"}) {
      auto sidecar = path;
      sidecar.replace_extension(suffix);
      std::ifstream file(sidecar, std::ios::binary | std::ios::ate);
      if (!file) {
        continue;
      }
      const auto size = static_cast<std::size_t>(file.tellg());
      if (size > 8u << 20) {
        throw std::runtime_error("CD subcode file is too large");
      }
      std::vector<std::uint8_t> bytes(size);
      file.seekg(0);
      if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("Cannot read CD subcode file");
      }
      add_subcode(disc, identity, bytes);
      break;
    }
    look_up_subcode(disc, identity, name);
  }
  return enqueue(std::move(name), identity, std::move(disc));
}

std::optional<std::vector<std::uint8_t>> DiscSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::optical::cd_bundle_from_files(files, subcode_);
}

void DiscSlot::changed(bool restored) {
  const auto* entry = queue_.current_entry();
  insert_(entry != nullptr ? entry->value.get() : nullptr, restored);
}

void DiscSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] { sync_queue(archive); });
}

} // namespace vitrine::cores
