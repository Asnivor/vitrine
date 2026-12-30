// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/psx/psx_card.h"

#include <algorithm>
#include <array>
#include <numeric>
#include <string>

namespace vitrine::devices {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::size_t kFrame = 0x80;
constexpr std::size_t kBlock = 0x2000;
constexpr std::size_t kBlocks = kPsxCardSize / kBlock; // the first is the directory
constexpr std::size_t kDexDriveHeader = 0xF40;
constexpr std::size_t kGameStationHeader = 0x40;
constexpr std::size_t kActionReplayHeader = 0x36;
constexpr std::size_t kNameAt = 0x0A;    // in an entry
constexpr std::size_t kNameLength = 20;  // and a nought
constexpr std::size_t kPocketAt = 0x52;  // in a title: "MCX0" or "MCX1"
constexpr std::uint8_t kFirst = 0x51;    // an entry's state: a file's first block, one in the middle, its last
constexpr std::uint8_t kMiddle = 0x52;
constexpr std::uint8_t kLast = 0x53;
constexpr std::uint8_t kFree = 0xA0;

bool starts(Bytes data, std::string_view text, std::size_t at = 0) {
  return data.size() >= at + text.size() && std::equal(text.begin(), text.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                                                       [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// A saved file: whole blocks, the first with its title.
bool is_save(Bytes data, std::uint64_t size) {
  return size >= kBlock && size % kBlock == 0 && size / kBlock < kBlocks && starts(data, "SC") && data.size() > 2 &&
         data[2] >= 0x11 && data[2] <= 0x19;
}

std::uint8_t sum(Bytes frame) {
  return std::accumulate(frame.begin(), frame.begin() + kFrame - 1, std::uint8_t{0},
                         [](std::uint8_t a, std::uint8_t b) { return static_cast<std::uint8_t>(a ^ b); });
}

std::vector<std::uint8_t> card_of(std::string_view name, Bytes save) {
  std::vector<std::uint8_t> card = blank_psx_card();
  const std::size_t blocks = save.size() / kBlock;
  for (std::size_t block = 1; block <= blocks; ++block) {
    const std::span<std::uint8_t> entry = std::span(card).subspan(block * kFrame, kFrame);
    std::ranges::fill(entry, std::uint8_t{0});
    entry[0] = block == 1 ? kFirst : block == blocks ? kLast : kMiddle;
    const bool ends = block == blocks;
    entry[8] = ends ? 0xFF : static_cast<std::uint8_t>(block);
    entry[9] = ends ? 0xFF : 0;
    if (block == 1) {
      const auto size = static_cast<std::uint32_t>(save.size());
      entry[5] = static_cast<std::uint8_t>(size >> 8);
      entry[6] = static_cast<std::uint8_t>(size >> 16);
      std::ranges::transform(name.substr(0, kNameLength), entry.begin() + kNameAt,
                             [](char c) { return static_cast<std::uint8_t>(c); });
    }
    entry[kFrame - 1] = sum(entry);
  }
  std::ranges::copy(save, card.begin() + kBlock);
  return card;
}

// The name of a file as a card has it, "BISLPS-00770FFTA": the region, the game's number and a few letters.
std::string card_name(std::string_view file, bool pocketstation) {
  const std::size_t folder = file.find_last_of("/\\");
  std::string name(folder == std::string_view::npos ? file : file.substr(folder + 1));
  const bool whole = name.size() >= 12 && name[0] == 'B' && (name[6] == '-' || name[6] == 'P');
  if (whole) {
    return name.substr(0, kNameLength);
  }
  std::string letters;
  for (const char c : name.substr(0, name.find_last_of('.'))) {
    const bool lower = c >= 'a' && c <= 'z';
    if (lower || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      letters += lower ? static_cast<char>(c - 'a' + 'A') : c;
    }
  }
  return (pocketstation ? "BISLPSP00000" : "BISLPS-00000") + letters.substr(0, kNameLength - 12);
}

} // namespace

bool is_pocketstation_program(Bytes save) {
  return starts(save, "SC") && (starts(save, "MCX0", kPocketAt) || starts(save, "MCX1", kPocketAt));
}

PsxCardFile psx_card_file(Bytes data, std::uint64_t size) {
  if (starts(data, "123-456-STD") && size > kDexDriveHeader + kBlock) {
    return PsxCardFile::DexDrive;
  }
  if (starts(data, "VgsM") && size == kGameStationHeader + kPsxCardSize) {
    return PsxCardFile::GameStation;
  }
  if (size == kPsxCardSize && starts(data, "MC") && data.size() > kFrame && (data[kFrame] & 0x0F) <= 3) {
    return PsxCardFile::Card;
  }
  if (is_save(data, size)) {
    return PsxCardFile::Save;
  }
  if (size > kFrame && data.size() > kFrame && data[0] == kFirst && is_save(data.subspan(kFrame), size - kFrame)) {
    return PsxCardFile::Entry;
  }
  if (size > kActionReplayHeader && data.size() > kActionReplayHeader &&
      is_save(data.subspan(kActionReplayHeader), size - kActionReplayHeader)) {
    return PsxCardFile::ActionReplay;
  }
  return PsxCardFile::None;
}

std::vector<std::uint8_t> blank_psx_card() {
  std::vector<std::uint8_t> card(kPsxCardSize);
  const auto frame = [&](std::size_t index) { return std::span(card).subspan(index * kFrame, kFrame); };
  const auto finish = [](std::span<std::uint8_t> of) { of[kFrame - 1] = sum(of); };
  constexpr std::size_t kBroken = 16;  // the list of broken sectors
  constexpr std::size_t kSpare = 36;   // what is there in their stead, and unused frames
  constexpr std::size_t kTest = 63;    // where the console tries whether it can write
  for (const std::size_t index : {std::size_t{0}, kTest}) {
    frame(index)[0] = 'M';
    frame(index)[1] = 'C';
    finish(frame(index));
  }
  for (std::size_t index = 1; index < kBlocks; ++index) {
    frame(index)[0] = kFree;
    frame(index)[8] = frame(index)[9] = 0xFF;
    finish(frame(index));
  }
  for (std::size_t index = kBroken; index < kSpare; ++index) {
    std::ranges::fill(frame(index).first(4), std::uint8_t{0xFF});
    frame(index)[8] = frame(index)[9] = 0xFF;
    finish(frame(index));
  }
  std::fill(card.begin() + kSpare * kFrame, card.begin() + kTest * kFrame, std::uint8_t{0xFF});
  return card;
}

std::vector<std::uint8_t> psx_card_with(Bytes file, std::string_view name) {
  const auto rest = [&](std::size_t header) {
    std::vector<std::uint8_t> card(file.begin() + static_cast<std::ptrdiff_t>(header), file.end());
    card.resize(kPsxCardSize); // some leave out the free blocks at the end
    return card;
  };
  const auto text = [](Bytes from) {
    std::string value;
    for (const std::uint8_t byte : from) {
      if (byte == 0) {
        break;
      }
      value += static_cast<char>(byte);
    }
    return value;
  };
  switch (psx_card_file(file, file.size())) {
  case PsxCardFile::Card:
    return rest(0);
  case PsxCardFile::DexDrive:
    return rest(kDexDriveHeader);
  case PsxCardFile::GameStation:
    return rest(kGameStationHeader);
  case PsxCardFile::Entry:
    return card_of(text(file.subspan(kNameAt, kNameLength)), file.subspan(kFrame));
  case PsxCardFile::ActionReplay:
    return card_of(text(file.first(kNameLength)), file.subspan(kActionReplayHeader));
  case PsxCardFile::Save:
    return card_of(card_name(name, is_pocketstation_program(file)), file);
  default:
    return {};
  }
}

} // namespace vitrine::devices
