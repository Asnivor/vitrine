// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/vic20_memory.h"

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "media/medium/medium.h"

#include <algorithm>
#include <exception>
#include <string>
#include <vector>

namespace vitrine::host {

namespace {

// Where a program goes, from its first byte to the one after its last.
Vic20Memory memory_for(unsigned start, unsigned end) {
  constexpr unsigned kThree = 0x0400, kOwn = 0x1000, kBasicWithEight = 0x1201, kEight = 0x2000, kMore = 0x4000,
                     kRoms = 0x8000;
  if (start >= kRoms || end <= start || end > kRoms) {
    return Vic20Memory::None; // a cartridge's place, or a damaged header
  }
  if (end > kMore) {
    return Vic20Memory::All;
  }
  if (start == kBasicWithEight || end > kEight) {
    return Vic20Memory::Eight;
  }
  return start >= kThree && start < kOwn ? Vic20Memory::Three : Vic20Memory::None;
}

Vic20Memory tape_memory(std::span<const std::uint8_t> data) {
  constexpr std::uint32_t kPalClock = 1108405;
  const auto pulses = devices::read_c64_tap_pulses(data, kPalClock);
  Vic20Memory most = Vic20Memory::None;
  for (const double speed : {1.0, 1.13, 0.89}) { // the pulses were written with the clocks of different machines
    for (const auto& record : devices::cbm_tape::decode(pulses, speed)) {
      const auto header = record.checksum_ok ? devices::cbm_tape::header(record.payload) : std::nullopt;
      if (header && (header->type == devices::cbm_tape::FileType::Relocatable ||
                     header->type == devices::cbm_tape::FileType::Program)) {
        most = std::max(most, memory_for(header->start, header->end));
      }
    }
    if (most != Vic20Memory::None) {
      break;
    }
  }
  return most;
}

Vic20Memory program_memory(std::span<const std::uint8_t> data) {
  constexpr std::size_t kAddress = 2; // bytes, before the program
  if (data.size() <= kAddress) {
    return Vic20Memory::None;
  }
  const unsigned start = data[0] | data[1] << 8;
  return memory_for(start, start + static_cast<unsigned>(std::min<std::size_t>(data.size() - kAddress, 0x10000)));
}

Vic20Memory disk_memory(std::span<const std::uint8_t> data, std::string_view name) {
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      const auto& files = *medium.volumes.front().files;
      for (const auto& file : files.list()) {
        if (file.kind.starts_with("PRG")) {
          return program_memory(files.read(file).bytes);
        }
      }
    }
  } catch (const std::exception&) {
    return Vic20Memory::None; // no disk that can be read: nothing to go by
  }
  return Vic20Memory::None;
}

} // namespace

Vic20Memory vic20_memory(std::span<const std::uint8_t> data, std::string_view name) {
  if (devices::is_c64_tap(data)) {
    return tape_memory(data);
  }
  return name.ends_with(".prg") ? program_memory(data) : disk_memory(data, name);
}

Vic20Memory vic20_memory_by_name(std::string_view lower_case_name) {
  const auto has = [&](std::string_view tag) { return lower_case_name.find(tag) != std::string_view::npos; };
  return has("[3k]")                                    ? Vic20Memory::Three
         : has("[8k]")                                  ? Vic20Memory::Eight
         : has("[16k]") || has("[24k]") || has("[32k]") ? Vic20Memory::All
                                                        : Vic20Memory::None;
}

} // namespace vitrine::host
