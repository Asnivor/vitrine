// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/psion_datapack/psion_datapack.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::array<std::uint8_t, 3> kMagic = {'O', 'P', 'K'};
constexpr std::size_t kFileHeader = 6; // the magic and the length, most significant byte first
constexpr std::size_t kUnit = 8 * 1024;
constexpr std::size_t kLargestPack = 1024 * 1024;
constexpr std::size_t kSegment = 16 * 1024;
constexpr std::size_t kSegmentedFrom = 128 * 1024;
constexpr std::uint32_t kPage = 256;
constexpr std::uint8_t kBlank = 0xFF;

// The pack's own first byte.
constexpr std::uint8_t kEpromFlag = 0x02;
constexpr std::uint8_t kPagedFlag = 0x04;
constexpr std::uint8_t kFirstPaged = 0x03; // on the Organiser I, by the loaders in its packs, which look for it

// What a RAM pack answers to a look for its kind.
constexpr std::uint8_t kRamIdentity = 0x01;

bool ends_with_op1(std::string_view name) {
  return name.ends_with(".op1") || name.ends_with(".OP1");
}

std::size_t round_up_to_pack(std::size_t bytes) {
  std::size_t size = kUnit;
  while (size < bytes) {
    size *= 2;
  }
  return size;
}

} // namespace

PsionDatapack::PsionDatapack(std::vector<std::uint8_t> data, bool ram, bool paged)
    : data_(std::move(data)), ram_(ram), paged_(paged) {}

PsionDatapack PsionDatapack::from_file(std::span<const std::uint8_t> file, std::string_view name) {
  if (file.size() < kFileHeader + 2 || !std::equal(kMagic.begin(), kMagic.end(), file.begin())) {
    throw std::runtime_error("Not a Datapak file: it doesn't begin with OPK");
  }
  // Some files have a byte or two more than their length says, and none has been seen with fewer. The rest of the pack
  // is blank.
  const auto contents = file.subspan(kFileHeader);
  if (contents.size() > kLargestPack) {
    throw std::runtime_error("Too large for a Datapak");
  }
  const std::uint8_t flags = contents[0];
  const bool first_organiser = ends_with_op1(name);
  std::size_t size = round_up_to_pack(contents.size());
  if (!first_organiser) {
    const std::size_t stated = contents[1] * kUnit;
    if (stated <= kLargestPack) {
      size = std::max(size, round_up_to_pack(stated));
    }
  }
  std::vector<std::uint8_t> data(size, kBlank);
  std::copy(contents.begin(), contents.end(), data.begin());
  const bool ram = !first_organiser && (flags & kEpromFlag) == 0;
  const bool paged = first_organiser ? flags == kFirstPaged : (flags & kPagedFlag) != 0;
  return {std::move(data), ram, paged};
}

PsionDatapack PsionDatapack::from_setting(std::string_view kind) {
  struct Blank {
    std::string_view kind;
    std::size_t kilobytes;
    bool ram;
    bool paged;
  };
  static constexpr Blank kBlanks[] = {
      {"eprom16", 16, false, false},
      {"eprom32", 32, false, true},
      {"eprom128", 128, false, true},
      {"ram32", 32, true, true},
  };
  for (const Blank& blank : kBlanks) {
    if (blank.kind == kind) {
      return {std::vector<std::uint8_t>(blank.kilobytes * 1024, kBlank), blank.ram, blank.paged};
    }
  }
  throw std::runtime_error("No such Datapak: " + std::string(kind));
}

std::vector<std::uint8_t> PsionDatapack::to_file() const {
  // Its files end with a word of FF, and the blank part after that is left out.
  constexpr std::size_t kEnd = 2;
  std::size_t used = data_.size();
  while (used > 0 && data_[used - 1] == kBlank) {
    --used;
  }
  const std::size_t length = std::min(used + kEnd, data_.size());
  std::vector<std::uint8_t> file(kMagic.begin(), kMagic.end());
  file.push_back(static_cast<std::uint8_t>(length >> 16));
  file.push_back(static_cast<std::uint8_t>(length >> 8));
  file.push_back(static_cast<std::uint8_t>(length));
  file.insert(file.end(), data_.begin(), data_.begin() + static_cast<std::ptrdiff_t>(length));
  return file;
}

bool PsionDatapack::segmented() const { return data_.size() >= kSegmentedFrom; }

std::size_t PsionDatapack::address() const {
  std::size_t at = paged_ ? page_ * kPage + (counter_ % kPage) : counter_;
  if (segmented()) {
    at = (at % kSegment) + segment_ * kSegment;
  }
  return at % data_.size();
}

void PsionDatapack::set_control(std::uint8_t lines) {
  const auto changed = static_cast<std::uint8_t>(control_ ^ lines);
  control_ = lines;
  if (line(kPower)) {
    return; // the slots have no supply
  }
  // Both edges of the clock count: its level is the lowest address line.
  if ((changed & kClock) != 0) {
    ++counter_;
  }
  if ((changed & kProgram) != 0 && !line(kProgram)) {
    ++page_;
  }
  if (line(kReset)) {
    counter_ = line(kClock) ? 1 : 0;
    page_ = 0;
  }
  update();
}

void PsionDatapack::set_data(std::uint8_t value, bool driven) {
  bus_ = value;
  driven_ = driven;
  update();
}

void PsionDatapack::set_programming(bool on) {
  programming_ = on;
  update();
}

// With its outputs off, a selected pack takes what the machine puts on the data lines.
void PsionDatapack::update() {
  if (line(kPower) || line(kSelect) || !line(kOutput) || !driven_) {
    return;
  }
  if (line(kReset)) {
    if (segmented()) {
      segment_ = static_cast<std::uint32_t>(bus_ % (data_.size() / kSegment));
    }
    return;
  }
  store(bus_);
}

void PsionDatapack::store(std::uint8_t value) {
  std::uint8_t& cell = data_[address()];
  if (!ram_) {
    // The small EPROMs need their program line as well, which in the paged ones turns the page.
    if (!programming_ || (!paged_ && line(kProgram))) {
      return;
    }
    value &= cell; // it can only clear bits
  }
  if (cell != value) {
    cell = value;
    changed_ = true;
  }
}

std::uint8_t PsionDatapack::output() const {
  if (line(kPower) || line(kSelect) || line(kOutput)) {
    return 0;
  }
  if (ram_ && line(kReset)) {
    return kRamIdentity;
  }
  return data_[address()];
}

void PsionDatapack::sync_state(emu::StateArchive& archive) {
  archive.section("psion_datapack", 1, [&] {
    const std::size_t size = data_.size();
    archive.sync_vector("data", data_);
    if (data_.size() != size) {
      throw emu::StateError("state: the Datapak has another size");
    }
    archive.sync("counter", counter_);
    archive.sync("page", page_);
    archive.sync("segment", segment_);
    archive.sync("control", control_);
    archive.sync("bus", bus_);
    archive.sync("driven", driven_);
    archive.sync("programming", programming_);
    archive.sync("changed", changed_);
  });
}

} // namespace vitrine::devices
