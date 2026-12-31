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
constexpr std::size_t kBlock = kPsxBlock;
constexpr std::size_t kBlocks = kPsxCardSize / kBlock; // the first is the directory
constexpr std::size_t kDexDriveHeader = 0xF40;
constexpr std::size_t kGameStationHeader = 0x40;
constexpr std::size_t kPortableHeader = 0x80;
constexpr std::size_t kActionReplayHeader = 0x36;
constexpr std::size_t kActionReplayTitle = 0x15;
constexpr std::size_t kActionReplayTitleLength = 32;
constexpr std::size_t kPs3Header = 0x84;
constexpr std::size_t kPs3Kind = 0x3C; // 1: a PlayStation's save, 2: a PlayStation 2's
constexpr std::size_t kPs3Name = 0x64;
constexpr std::string_view kPortableMark("\0PMV", 4);
constexpr std::string_view kPs3Mark("\0VSP\0", 5);
constexpr std::size_t kNameAt = 0x0A;    // in an entry
constexpr std::size_t kNameLength = kPsxNameLength; // and a nought
constexpr std::size_t kPocketAt = 0x52;  // in a title: "MCX0" or "MCX1"
constexpr std::uint8_t kFirst = 0x51;    // an entry's state: a file's first block, one in the middle, its last
constexpr std::uint8_t kMiddle = 0x52;
constexpr std::uint8_t kLast = 0x53;
constexpr std::uint8_t kFree = 0xA0; // one that was never used; or with the low bits of what it was, deleted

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

using Frame = std::span<std::uint8_t>;

Frame entry_of(std::span<std::uint8_t> card, std::size_t block) { return card.subspan(block * kFrame, kFrame); }

bool is_free(Bytes card, std::size_t block) { return (card[block * kFrame] & 0xF0) == kFree; }

void put_name(Frame entry, std::string_view name) {
  std::ranges::fill(entry.subspan(kNameAt, kNameLength + 1), std::uint8_t{0});
  std::ranges::transform(name.substr(0, kNameLength), entry.begin() + kNameAt,
                         [](char c) { return static_cast<std::uint8_t>(c); });
}

// The entry of a file's first block, but for the block that follows.
void put_first(Frame entry, std::string_view name, std::size_t size) {
  std::ranges::fill(entry, std::uint8_t{0});
  entry[0] = kFirst;
  entry[5] = static_cast<std::uint8_t>(size >> 8);
  entry[6] = static_cast<std::uint8_t>(size >> 16);
  entry[8] = entry[9] = 0xFF;
  put_name(entry, name);
  entry[kFrame - 1] = sum(entry);
}

std::vector<std::uint8_t> card_of(std::string_view name, Bytes save) {
  auto card = blank_psx_card();
  add_psx_save(card, name, save);
  return card;
}

std::string text(Bytes from) {
  std::string value;
  for (const std::uint8_t byte : from) {
    if (byte == 0) {
      break;
    }
    value += static_cast<char>(byte);
  }
  return value;
}

// The name of a file as a card has it, "BISLPS-00770FFTA": the region, the game's number and a few letters.
std::string card_name(std::string_view file, bool pocketstation) {
  const std::size_t folder = file.find_last_of("/\\");
  std::string name(folder == std::string_view::npos ? file : file.substr(folder + 1));
  const bool whole = name.size() >= 12 && name[0] == 'B' && (name[6] == '-' || name[6] == 'P');
  if (whole) {
    if (const std::size_t dot = name.find_last_of('.');
        dot != std::string::npos && dot >= 12 && name.size() - dot == 4) {
      name.resize(dot); // ".bin": this computer's
    }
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
  if (starts(data, kPortableMark) && size == kPortableHeader + kPsxCardSize) {
    return PsxCardFile::Portable;
  }
  // some leave out the free blocks at the end
  if (size > kBlock && size <= kPsxCardSize && size % kBlock == 0 && starts(data, "MC") && data.size() > kFrame &&
      (data[kFrame] & 0x0F) <= 3 && (size == kPsxCardSize || data[kFrame - 1] == ('M' ^ 'C'))) {
    return PsxCardFile::Card;
  }
  if (starts(data, kPs3Mark) && data.size() > kPs3Header && data[kPs3Kind] == 1 &&
      is_save(data.subspan(kPs3Header), size - kPs3Header)) {
    return PsxCardFile::Ps3Save;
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

std::size_t psx_card_at(PsxCardFile kind) {
  switch (kind) {
  case PsxCardFile::DexDrive:
    return kDexDriveHeader;
  case PsxCardFile::GameStation:
    return kGameStationHeader;
  case PsxCardFile::Portable:
    return kPortableHeader;
  default:
    return 0;
  }
}

std::vector<std::uint8_t> psx_card_with(Bytes file, std::string_view name) {
  const PsxCardFile kind = psx_card_file(file, file.size());
  if (is_whole_card(kind)) {
    std::vector<std::uint8_t> card(file.begin() + static_cast<std::ptrdiff_t>(psx_card_at(kind)), file.end());
    card.resize(kPsxCardSize);
    return card;
  }
  if (const auto save = psx_loose_save(file, name)) {
    return card_of(save->name, save->data);
  }
  return {};
}

std::optional<PsxLooseSave> psx_loose_save(Bytes file, std::string_view name) {
  const auto from = [&](std::size_t name_at, std::size_t header) {
    const Bytes data = file.subspan(header);
    return PsxLooseSave{text(file.subspan(name_at, kNameLength)), {data.begin(), data.end()}};
  };
  switch (psx_card_file(file, file.size())) {
  case PsxCardFile::Entry:
    return from(kNameAt, kFrame);
  case PsxCardFile::ActionReplay:
    return from(0, kActionReplayHeader);
  case PsxCardFile::Ps3Save:
    return from(kPs3Name, kPs3Header);
  case PsxCardFile::Save:
    return PsxLooseSave{card_name(name, is_pocketstation_program(file)), {file.begin(), file.end()}};
  default:
    return std::nullopt;
  }
}

std::vector<PsxSave> psx_saves(Bytes card) {
  std::vector<PsxSave> saves;
  for (std::size_t first = 1; first < kBlocks; ++first) {
    if (card[first * kFrame] != kFirst) {
      continue;
    }
    PsxSave save;
    save.name = text(card.subspan(first * kFrame + kNameAt, kNameLength));
    std::size_t block = first;
    for (;;) {
      save.blocks.push_back(static_cast<std::uint8_t>(block));
      const Bytes entry = card.subspan(block * kFrame, kFrame);
      const std::size_t next = std::size_t{entry[8]} | std::size_t{entry[9]} << 8;
      if (next == 0xFFFF) {
        break;
      }
      block = next + 1;
      if (block >= kBlocks || is_free(card, block)) {
        save.problem = "its chain of blocks leads to one that isn't its own";
        break;
      }
      if (std::ranges::find(save.blocks, block) != save.blocks.end()) {
        save.problem = "its chain of blocks loops";
        break;
      }
    }
    saves.push_back(std::move(save));
  }
  return saves;
}

std::vector<std::uint8_t> psx_save_data(Bytes card, const PsxSave& save) {
  std::vector<std::uint8_t> data;
  for (const std::uint8_t block : save.blocks) {
    const Bytes from = card.subspan(block * kBlock, kBlock);
    data.insert(data.end(), from.begin(), from.end());
  }
  return data;
}

std::string psx_save_title(Bytes save) {
  constexpr std::size_t kTitleAt = 4;
  constexpr std::size_t kTitleLength = 64;
  // Shift JIS from 8140h on: the signs, as far as ASCII has them
  constexpr std::string_view kSigns =
      " ??,.?:;?!???`?^?_????????\?---/\\~?|?\?''\"\"()??[]{}??????????+-?x?=?<>???????????$??%#&*@";
  std::string title;
  if (save.size() < kTitleAt + kTitleLength) {
    return title;
  }
  for (std::size_t i = kTitleAt; i < kTitleAt + kTitleLength && save[i] != 0; ++i) {
    const unsigned byte = save[i];
    if (byte < 0x80) {
      title += byte >= ' ' && byte < 0x7F ? static_cast<char>(byte) : '?';
      continue;
    }
    if (byte >= 0xA0 && byte < 0xE0) { // half-width kana
      title += '?';
      continue;
    }
    const unsigned code = byte << 8 | save[++i];
    const auto within = [&](unsigned from, unsigned to) { return code >= from && code <= to; };
    title += within(0x824F, 0x8258)   ? static_cast<char>('0' + code - 0x824F)
             : within(0x8260, 0x8279) ? static_cast<char>('A' + code - 0x8260)
             : within(0x8281, 0x829A) ? static_cast<char>('a' + code - 0x8281)
             : within(0x8140, 0x8140 + static_cast<unsigned>(kSigns.size())) && code != 0x817F
                 ? kSigns[code - 0x8140 - (code > 0x817F ? 1 : 0)]
                 : '?';
  }
  title.erase(title.find_last_not_of(' ') + 1);
  return title;
}

std::size_t psx_free_blocks(Bytes card) {
  std::size_t free = 0;
  for (std::size_t block = 1; block < kBlocks; ++block) {
    free += is_free(card, block) ? 1 : 0;
  }
  return free;
}

bool add_psx_save(std::span<std::uint8_t> card, std::string_view name, Bytes data) {
  const std::size_t count = std::max<std::size_t>((data.size() + kBlock - 1) / kBlock, 1);
  std::vector<std::size_t> blocks;
  for (std::size_t block = 1; block < kBlocks && blocks.size() < count; ++block) {
    if (is_free(card, block)) {
      blocks.push_back(block);
    }
  }
  if (blocks.size() < count) {
    return false;
  }
  for (std::size_t i = 0; i < count; ++i) {
    const Frame entry = entry_of(card, blocks[i]);
    if (i == 0) {
      put_first(entry, name, count * kBlock);
    } else {
      std::ranges::fill(entry, std::uint8_t{0});
      entry[0] = i + 1 == count ? kLast : kMiddle;
      entry[8] = entry[9] = 0xFF;
    }
    if (i + 1 < count) {
      entry[8] = static_cast<std::uint8_t>(blocks[i + 1] - 1);
      entry[9] = 0;
    }
    entry[kFrame - 1] = sum(entry);
    const auto part = data.subspan(std::min(i * kBlock, data.size()));
    const auto to = card.subspan(blocks[i] * kBlock, kBlock);
    std::ranges::fill(to, std::uint8_t{0});
    std::ranges::copy(part.first(std::min(part.size(), kBlock)), to.begin());
  }
  return true;
}

void delete_psx_save(std::span<std::uint8_t> card, const PsxSave& save) {
  for (const std::uint8_t block : save.blocks) {
    const Frame entry = entry_of(card, block);
    entry[0] = static_cast<std::uint8_t>(kFree | (entry[0] & 0x0F));
    entry[kFrame - 1] = sum(entry);
  }
}

void rename_psx_save(std::span<std::uint8_t> card, const PsxSave& save, std::string_view name) {
  const Frame entry = entry_of(card, save.blocks.front());
  put_name(entry, name);
  entry[kFrame - 1] = sum(entry);
}

std::vector<std::uint8_t> psx_card_file_of(PsxCardFile kind, Bytes card, Bytes like) {
  if (!is_whole_card(kind) || kind == PsxCardFile::Portable || card.size() != kPsxCardSize) {
    return {};
  }
  const std::size_t header = psx_card_at(kind);
  std::vector<std::uint8_t> file(header);
  if (like.size() >= header && psx_card_file(like, like.size()) == kind) {
    std::ranges::copy(like.first(header), file.begin());
  } else if (kind == PsxCardFile::GameStation) {
    constexpr std::array<std::uint8_t, 18> kMark = {'V', 'g', 's', 'M', 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 2};
    std::ranges::copy(kMark, file.begin());
  } else if (kind == PsxCardFile::DexDrive) {
    constexpr std::string_view kMark = "123-456-STD";
    std::ranges::copy(kMark, file.begin());
    file[0x12] = file[0x14] = 1;
  }
  if (kind == PsxCardFile::DexDrive) { // it has the first and the ninth byte of each entry again, the card's own first
    for (std::size_t block = 0; block < kBlocks; ++block) {
      file[0x15 + block] = card[block * kFrame];
      file[0x25 + block] = card[block * kFrame + 8];
    }
  }
  file.insert(file.end(), card.begin(), card.end());
  return file;
}

std::vector<std::uint8_t> psx_save_file_of(PsxCardFile kind, std::string_view name, Bytes data) {
  std::vector<std::uint8_t> file;
  if (kind == PsxCardFile::Entry) {
    file.resize(kFrame);
    put_first(file, name, data.size());
  } else if (kind == PsxCardFile::ActionReplay) {
    file.resize(kActionReplayHeader);
    std::ranges::copy(name.substr(0, kNameLength), file.begin());
    const auto title = psx_save_title(data);
    std::ranges::copy(std::string_view(title).substr(0, kActionReplayTitleLength), file.begin() + kActionReplayTitle);
  } else if (kind != PsxCardFile::Save) {
    return {};
  }
  file.insert(file.end(), data.begin(), data.end());
  return file;
}

} // namespace vitrine::devices
