// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/contents/parts.h"

#include <format>
#include <utility>

namespace vitrine::media {

std::string address(std::uint32_t value) { return std::format("&{:04X}", value); }

std::string yes_no(bool value) { return value ? "yes" : "no"; }

void add_part(TapeFiles& files, std::string name, std::string kind, std::span<const std::uint8_t> bytes,
              std::string problem) {
  FileEntry entry;
  entry.name = std::move(name);
  entry.kind = std::move(kind);
  files.append(std::move(entry), FileData{{bytes.begin(), bytes.end()}, {}, std::move(problem)});
}

void add_memory(TapeFiles& files, std::uint32_t at, std::span<const std::uint8_t> bytes) {
  if (!bytes.empty()) {
    add_part(files, std::format("memory-{:04X}.bin", at),
             address(at) + " to " + address(static_cast<std::uint32_t>(at + bytes.size() - 1)), bytes);
  }
}

void add_registers(std::vector<Fact>& facts, const devices::Z80Registers& r) {
  facts.push_back({"PC", address(r.pc)});
  facts.push_back({"SP", address(r.sp)});
  facts.push_back(
      {"registers", std::format("AF {:04X} BC {:04X} DE {:04X} HL {:04X} IX {:04X} IY {:04X} I {:02X} R {:02X}", r.af,
                                r.bc, r.de, r.hl, r.ix, r.iy, r.i, r.r)});
  facts.push_back({"other set", std::format("AF {:04X} BC {:04X} DE {:04X} HL {:04X}", r.af2, r.bc2, r.de2, r.hl2)});
  facts.push_back({"interrupts", std::format("{}, mode {}", r.iff1 ? "on" : "off", r.im)});
}

} // namespace vitrine::media
