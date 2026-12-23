// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/cpc/cpc_cartridge.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::size_t kBankSize = 0x4000;
constexpr int kMaxBanks = 32;

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | (static_cast<std::uint32_t>(d[at + 3]) << 24);
}

} // namespace

bool is_cpr(std::span<const std::uint8_t> d) {
  return d.size() >= 12 && std::memcmp(d.data(), "RIFF", 4) == 0 && std::memcmp(d.data() + 8, "AMS!", 4) == 0;
}

bool is_cpc_banks(std::span<const std::uint8_t> d) {
  return d.size() >= kBankSize && d.size() % kBankSize == 0 && d.size() <= kBankSize * kMaxBanks;
}

CpcCartridgeBanks read_cpc_cartridge(std::span<const std::uint8_t> d) {
  CpcCartridgeBanks banks;
  if (is_cpr(d)) {
    // The RIFF length covers everything after itself; trust the file's own length where it overruns.
    const std::size_t end = std::min<std::size_t>(le32(d, 4) + 8ull, d.size());
    std::size_t pos = 12;
    while (pos + 8 <= end) {
      const std::string id(reinterpret_cast<const char*>(d.data() + pos), 4);
      const std::size_t size = le32(d, pos + 4);
      pos += 8;
      if (pos + size > end) {
        throw std::runtime_error("cartridge chunk '" + id + "' runs past the end of the file");
      }
      if ((id[0] == 'c' || id[0] == 'C') && (id[1] == 'b' || id[1] == 'B') && std::isdigit(static_cast<unsigned char>(id[2])) &&
          std::isdigit(static_cast<unsigned char>(id[3]))) {
        const int slot = (id[2] - '0') * 10 + (id[3] - '0');
        if (slot < kMaxBanks) {
          // shorter than 16K is legal: the rest of the ROM is unprogrammed and floats high
          if (size > kBankSize) {
            throw std::runtime_error("cartridge bank " + std::to_string(slot) + " is larger than 16K");
          }
          std::vector<std::uint8_t> bank(kBankSize, 0xFF);
          std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(pos), size, bank.begin());
          banks[static_cast<std::size_t>(slot)] = std::move(bank);
        }
      }
      pos += size + (size & 1);  // RIFF pads odd-sized chunks
    }
  } else if (is_cpc_banks(d)) {
    for (std::size_t slot = 0; slot < d.size() / kBankSize; ++slot) {
      banks[slot].assign(d.begin() + static_cast<std::ptrdiff_t>(slot * kBankSize),
                         d.begin() + static_cast<std::ptrdiff_t>((slot + 1) * kBankSize));
    }
  } else {
    throw std::runtime_error("not an Amstrad Plus cartridge (a RIFF/AMS! .cpr, or a .bin of whole 16K banks)");
  }
  if (banks[0].empty()) {
    throw std::runtime_error("the cartridge has no bank 0, which is the lower ROM at reset: nothing to execute");
  }
  return banks;
}

// A type byte of 0-2 (foreground, background, extension) and a name table at &C000+ whose first name is
// printable and ends with bit 7 set.
bool is_cpc_rom(std::span<const std::uint8_t> d) {
  if (d.size() < 0x100 || d.size() > kBankSize || (d[0] & 0x7F) > 2) {
    return false;
  }
  const int table = d[4] | (d[5] << 8);
  if (table < 0xC000 || table - 0xC000 >= static_cast<int>(d.size())) {
    return false;
  }
  return !cpc_rom_name(d).empty();
}

std::string cpc_rom_name(std::span<const std::uint8_t> d) {
  if (d.size() < 6) {
    return {};
  }
  const int at = (d[4] | (d[5] << 8)) - 0xC000;
  std::string s;
  for (int i = 0; i < 16 && at + i < static_cast<int>(d.size()) && at + i >= 0; ++i) {
    const int c = d[static_cast<std::size_t>(at + i)];
    const char ch = static_cast<char>(c & 0x7F);
    if (ch < ' ' || ch > '~') {
      return {};
    }
    s += ch;
    if ((c & 0x80) != 0) {
      return s;
    }
  }
  return {};
}

} // namespace vitrine::devices
