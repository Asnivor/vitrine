// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/vz/vz.h"
#include "devices/storage/snapshot/microtan/microtan_snapshot.h"
#include "devices/storage/snapshot/primo/primo_program.h"
#include "media/contents/contents.h"
#include "media/contents/parts.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;

Contents one_block(std::uint32_t load, View data) {
  Contents c;
  auto files = std::make_unique<TapeFiles>("program");
  add_memory(*files, load, data);
  c.files = std::move(files);
  return c;
}

Contents vz(View data) {
  const auto p = devices::read_vz(data, "this file");
  auto c = one_block(p.start, p.data);
  const auto* from = reinterpret_cast<const std::uint8_t*>(p.name.data());
  if (const auto name = tape_text(std::span(from, p.name.size())); !name.empty()) {
    c.facts.push_back({"name", name});
  }
  c.facts.push_back({"type", p.basic ? "BASIC" : "machine code"});
  c.facts.push_back({p.basic ? "loads at" : "loads at and starts at", address(p.start)});
  return c;
}

Contents primo(View data) {
  const auto p = devices::read_primo_program(data);
  auto c = one_block(p.load, p.data);
  c.facts.push_back({"loads at", address(p.load)});
  c.facts.push_back({"starts at", address(p.start)});
  return c;
}

Contents microtan(View data) {
  const auto dump = devices::read_microtan_hex(data);
  const auto s = devices::read_microtan_snapshot(dump);
  // what it says nothing of is zero
  const auto first = std::ranges::find_if(s.memory, [](std::uint8_t b) { return b != 0; });
  const auto at = static_cast<std::size_t>(first - s.memory.begin());
  auto end = s.memory.size();
  while (end > at && s.memory[end - 1] == 0) {
    --end;
  }
  auto c = one_block(static_cast<std::uint32_t>(at), s.memory.subspan(at, end - at));
  c.facts.push_back({"starts at", address(static_cast<std::uint32_t>(s.registers[0] | s.registers[1] << 8))});
  return c;
}

} // namespace

Contents open_program(const Format& format, View data) {
  const auto id = format.id;
  return id == "vz" ? vz(data) : id == "pp" ? primo(data) : id == "microtanhex" ? microtan(data) : Contents{};
}

} // namespace vitrine::media
