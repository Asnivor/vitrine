// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/ti99_rpk/rpk.h"

#include "common/zip_reader.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {

namespace {

constexpr std::string_view kLayout = "layout.xml";
constexpr std::uint64_t kLargest = 65536;

std::string attribute(std::string_view tag, std::string_view key) {
  auto position = tag.find(key);
  if (position == std::string_view::npos) {
    return {};
  }
  position = tag.find_first_not_of(" \t\n\r=", position + key.size());
  if (position == std::string_view::npos || (tag[position] != '"' && tag[position] != '\'')) {
    return {};
  }
  const auto end = tag.find(tag[position], position + 1);
  if (end == std::string_view::npos) {
    return {};
  }
  return std::string(tag.substr(position + 1, end - position - 1));
}

bool same_name(std::string_view a, std::string_view b) {
  const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
  return std::ranges::equal(a, b, {}, small, small);
}

std::vector<std::uint8_t> extract(const ZipReader& zip, std::string_view name) {
  const auto entries = zip.entries();
  const auto it = std::ranges::find_if(entries, [&](const auto& e) { return same_name(e.name, name); });
  if (it == entries.end() || it->size > kLargest) {
    throw std::runtime_error("Missing or oversized RPK resource " + std::string(name));
  }
  const auto bytes = zip.read_at(static_cast<std::size_t>(it - entries.begin()));
  const auto* from = reinterpret_cast<const std::uint8_t*>(bytes.data());
  return {from, from + bytes.size()};
}

} // namespace

bool is_rpk(std::span<const std::uint8_t> image) {
  if (image.size() < 4 || image[0] != 'P' || image[1] != 'K') {
    return false;
  }
  try {
    const auto names = ZipReader(std::as_bytes(image)).names();
    return std::ranges::any_of(names, [](const auto& name) { return same_name(name, kLayout); });
  } catch (const std::runtime_error&) {
    return false;
  }
}

RpkFile read_rpk(std::span<const std::uint8_t> image) {
  std::optional<ZipReader> zip;
  try {
    zip.emplace(std::as_bytes(image));
  } catch (const std::runtime_error&) {
    throw std::runtime_error("Invalid TI RPK archive");
  }
  const auto manifest = extract(*zip, kLayout);
  const std::string xml(manifest.begin(), manifest.end());
  // the files by their ids, whatever the order of the elements
  RpkFile rpk;
  std::map<std::string, std::string> resources, sockets;
  for (auto position = xml.find('<'); position != std::string::npos; position = xml.find('<', position + 1)) {
    const auto tag = std::string_view(xml).substr(position, xml.find('>', position) - position);
    if (tag.starts_with("<rom ")) {
      resources[attribute(tag, "id")] = attribute(tag, "file");
    }
    if (tag.starts_with("<socket ")) {
      sockets[attribute(tag, "id")] = attribute(tag, "uses");
    }
    if (tag.starts_with("<pcb ")) {
      rpk.board = attribute(tag, "type");
    }
  }
  for (const auto& [socket, id] : sockets) {
    if (socket == "ram_socket") {
      continue;
    }
    if (!resources.contains(id)) {
      throw std::runtime_error("Missing RPK socket resource " + id);
    }
    rpk.sockets.emplace_back(socket, extract(*zip, resources.at(id)));
  }
  return rpk;
}

} // namespace vitrine::devices
