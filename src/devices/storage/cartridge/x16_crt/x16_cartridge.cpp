// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/x16_crt/x16_cartridge.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

// The heading: 16 bytes each of the mark and the format's version, texts of 32 bytes, and a byte for every bank.
constexpr std::string_view kMark = "CX16 CARTRIDGE\r\n";
constexpr std::string_view kFormatVersion = "01.00           ";
constexpr std::size_t kText = 32;
constexpr std::size_t kTitle = 0x20;
constexpr std::size_t kAuthor = 0x40;
constexpr std::size_t kCopyright = 0x60;
constexpr std::size_t kVersion = 0x80;
constexpr std::size_t kBankTypes = 0x100;
constexpr std::size_t kHeading = kBankTypes + X16Cartridge::kBanks;

std::string text_at(std::span<const std::uint8_t> bytes, std::size_t at) {
  std::string text;
  for (const std::uint8_t byte : bytes.subspan(at, kText)) {
    if (byte == 0) {
      break;
    }
    text += static_cast<char>(byte);
  }
  while (!text.empty() && text.back() == ' ') {
    text.pop_back();
  }
  return text;
}

bool in_file(X16Cartridge::BankType type) {
  using enum X16Cartridge::BankType;
  return type == kRom || type == kFilledRam || type == kFilledBatteryRam;
}

} // namespace

bool X16Cartridge::recognise(std::span<const std::uint8_t> bytes) {
  return bytes.size() >= kHeading && std::equal(kMark.begin(), kMark.end(), bytes.begin(),
                                                [](char c, std::uint8_t byte) { return static_cast<int>(c) == byte; });
}

X16Cartridge X16Cartridge::read(std::span<const std::uint8_t> bytes) {
  if (!recognise(bytes)) {
    throw std::runtime_error("This isn't a Commander X16 cartridge: its heading is missing.");
  }
  X16Cartridge cartridge;
  cartridge.title = text_at(bytes, kTitle);
  cartridge.author = text_at(bytes, kAuthor);
  cartridge.copyright = text_at(bytes, kCopyright);
  cartridge.version = text_at(bytes, kVersion);
  std::size_t at = kHeading;
  for (std::size_t index = 0; index < kBanks; ++index) {
    const std::uint8_t type = bytes[kBankTypes + index];
    if (type > static_cast<std::uint8_t>(BankType::kFilledBatteryRam)) {
      throw std::runtime_error("The cartridge has a bank of a kind that Vitrine doesn't know.");
    }
    Bank& bank = cartridge.banks[index];
    bank.type = static_cast<BankType>(type);
    if (bank.type == BankType::kNone) {
      continue;
    }
    if (!in_file(bank.type)) {
      bank.data.resize(kBankSize);
      continue;
    }
    if (bytes.size() - at < kBankSize) {
      throw std::runtime_error("The cartridge's file is cut short.");
    }
    const auto data = bytes.subspan(at, kBankSize);
    bank.data.assign(data.begin(), data.end());
    at += kBankSize;
  }
  return cartridge;
}

std::vector<std::uint8_t> X16Cartridge::write() const {
  std::vector<std::uint8_t> out(kHeading, std::uint8_t{' '});
  std::copy(kMark.begin(), kMark.end(), out.begin());
  std::copy(kFormatVersion.begin(), kFormatVersion.end(), out.begin() + kMark.size());
  const auto put = [&](std::size_t at, const std::string& text) {
    std::copy_n(text.begin(), std::min(text.size(), kText), out.begin() + static_cast<std::ptrdiff_t>(at));
  };
  put(kTitle, title);
  put(kAuthor, author);
  put(kCopyright, copyright);
  put(kVersion, version);
  std::fill(out.begin() + kVersion + kText, out.begin() + kBankTypes, std::uint8_t{0});
  for (std::size_t index = 0; index < kBanks; ++index) {
    const Bank& bank = banks[index];
    // The battery's memory now has something in it
    const BankType type = bank.type == BankType::kBatteryRam ? BankType::kFilledBatteryRam : bank.type;
    out[kBankTypes + index] = static_cast<std::uint8_t>(type);
    if (in_file(type)) {
      out.insert(out.end(), bank.data.begin(), bank.data.end());
    }
  }
  return out;
}

} // namespace vitrine::devices
