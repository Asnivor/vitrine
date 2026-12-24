// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z88/card.h"

#include <algorithm>
#include <bit>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::z88 {
namespace {

constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kSmallEprom = 32 * kKilobyte;

// The EPR signals each kind of EPROM is programmed with (the Developers' Notes): the 32K one's PGM is its chip select.
constexpr std::uint8_t kSmallEpromSignals = 0x48 & 0x3F;
constexpr std::uint8_t kLargeEpromSignals = 0x69 & 0x3F;

struct Setting {
  std::string_view value;
  Card::Kind kind;
  std::size_t kilobytes;
};
constexpr Setting kSettings[] = {
    {"ram32", Card::Kind::Ram, 32},           {"ram128", Card::Kind::Ram, 128},
    {"ram512", Card::Kind::Ram, 512},         {"ram1024", Card::Kind::Ram, 1024},
    {"eprom32", Card::Kind::Eprom, 32},       {"eprom128", Card::Kind::Eprom, 128},
    {"eprom256", Card::Kind::Eprom, 256},     {"flash1024", Card::Kind::IntelFlash, 1024},
    {"amd512", Card::Kind::AmdFlash, 512},
};

// A card's last bank ends with "OZ" (applications) or "oz" (files). A bank file (.63) from z88dk's tools has a few
// bytes more behind it.
bool ends_a_card(std::span<const std::uint8_t> bank) {
  const std::uint8_t o = bank[bank.size() - 2];
  const std::uint8_t z = bank[bank.size() - 1];
  return (o == 'O' && z == 'Z') || (o == 'o' && z == 'z');
}

std::span<const std::uint8_t> card_image(std::span<const std::uint8_t> image) {
  constexpr std::size_t kTrailingBytes = 128;
  if (image.size() > kBankSize && image.size() < kBankSize + kTrailingBytes && ends_a_card(image.first(kBankSize))) {
    return image.first(kBankSize);
  }
  return image;
}

} // namespace

Card::Card(Kind kind, std::size_t size) : kind_(kind) {
  switch (kind) {
  case Kind::Ram:
    bytes_.assign(size, 0);
    break;
  case Kind::Eprom:
    bytes_.assign(size, 0xFF);
    break;
  case Kind::IntelFlash:
    intel_ = std::make_unique<devices::I28f008sa>(static_cast<std::uint32_t>(kClockHz));
    break;
  case Kind::AmdFlash:
    amd_ = std::make_unique<devices::Am29f040>(static_cast<std::uint32_t>(kClockHz));
    break;
  }
}

Card::Card(std::span<const std::uint8_t> image, const std::string& name) : kind_(Kind::Eprom) {
  const auto contents = card_image(image);
  const std::size_t size = contents.size();
  if (size < kBankSize || size > devices::I28f008sa::kSize || !std::has_single_bit(size)) {
    throw std::runtime_error(name + " is not a Z88 card: they hold 16K, 32K, 64K, 128K, 256K, 512K or 1M");
  }
  if (size == devices::I28f008sa::kSize) {
    kind_ = Kind::IntelFlash;
    intel_ = std::make_unique<devices::I28f008sa>(static_cast<std::uint32_t>(kClockHz));
    intel_->load(contents);
  } else if (size == devices::Am29f040::kSize) {
    kind_ = Kind::AmdFlash;
    amd_ = std::make_unique<devices::Am29f040>(static_cast<std::uint32_t>(kClockHz));
    amd_->load(contents);
  } else {
    bytes_.assign(contents.begin(), contents.end());
  }
}

Card Card::from_setting(const std::string& value) {
  const auto* setting = std::find_if(std::begin(kSettings), std::end(kSettings),
                                     [&](const Setting& entry) { return entry.value == value; });
  if (setting == std::end(kSettings)) {
    throw std::runtime_error("Z88: no such card: " + value);
  }
  return {setting->kind, setting->kilobytes * kKilobyte};
}

std::size_t Card::size() const {
  if (intel_) {
    return devices::I28f008sa::kSize;
  }
  return amd_ ? devices::Am29f040::kSize : bytes_.size();
}

const std::uint8_t* Card::data() const {
  if (intel_) {
    return intel_->data();
  }
  return amd_ ? amd_->data() : bytes_.data();
}

void Card::catch_up(std::int64_t clock) {
  const auto cycles = static_cast<std::uint64_t>(std::max<std::int64_t>(clock - clock_, 0));
  clock_ = clock;
  if (intel_) {
    intel_->advance(cycles);
  } else if (amd_) {
    amd_->advance(cycles);
  }
}

std::uint8_t Card::read(std::uint32_t address, std::int64_t clock) {
  if (intel_) {
    catch_up(clock);
    return intel_->read(address);
  }
  if (amd_) {
    catch_up(clock);
    return amd_->read(address);
  }
  return bytes_[address & (bytes_.size() - 1)];
}

void Card::write(std::uint32_t address, std::uint8_t value, bool vpp, std::int64_t clock) {
  if (kind_ == Kind::Ram) {
    bytes_[address & (bytes_.size() - 1)] = value;
  } else if (intel_) {
    catch_up(clock);
    intel_->set_vpp(vpp);
    intel_->write(address, value);
  } else if (amd_) {
    catch_up(clock);
    amd_->write(address, value);
  }
}

void Card::program(std::uint32_t address, std::uint8_t value, std::uint8_t signals) {
  if (kind_ != Kind::Eprom || signals != (bytes_.size() <= kSmallEprom ? kSmallEpromSignals : kLargeEpromSignals)) {
    return;
  }
  auto& byte = bytes_[address & (bytes_.size() - 1)];
  if ((byte & value) != byte) {
    byte = static_cast<std::uint8_t>(byte & value);
    changed_ = true;
  }
}

void Card::poke(std::uint32_t address, std::uint8_t value) {
  if (kind_ == Kind::Ram) {
    bytes_[address & (bytes_.size() - 1)] = value;
  }
}

void Card::lose_power() {
  if (kind_ == Kind::Ram) {
    std::fill(bytes_.begin(), bytes_.end(), std::uint8_t{0});
  } else if (intel_) {
    intel_->power_on();
  } else if (amd_) {
    amd_->power_on();
  }
}

void Card::restore(std::span<const std::uint8_t> contents) {
  if (contents.size() != size()) {
    return;
  }
  if (intel_) {
    intel_->load(contents);
  } else if (amd_) {
    amd_->load(contents);
  } else {
    std::copy(contents.begin(), contents.end(), bytes_.begin());
  }
}

bool Card::changed() const {
  if (intel_) {
    return intel_->written();
  }
  return amd_ ? amd_->written() : changed_;
}

void Card::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("changed", changed_);
    if (intel_) {
      intel_->sync_state(archive, "flash");
    } else if (amd_) {
      amd_->sync_state(archive, "flash");
    } else {
      archive.sync_vector("bytes", bytes_);
    }
  });
}

} // namespace vitrine::cores::z88
