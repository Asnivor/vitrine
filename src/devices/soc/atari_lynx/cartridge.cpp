// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/media.cpp, src/media_inline.h, src/game_db.h
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/atari_lynx/cartridge.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kPages = 256;
constexpr std::size_t kHeadSize = 64;
constexpr std::size_t kProgramHeadSize = 10;
constexpr std::size_t kBatteryRam = 0x2000;
constexpr std::size_t kBatteryPage = 32;

bool has_text(std::span<const std::uint8_t> image, std::size_t at, std::string_view text) {
  return image.size() >= at + text.size() && std::ranges::equal(text, image.subspan(at, text.size()), {},
                                                                [](char c) { return static_cast<std::uint8_t>(c); });
}
bool is_card_file(std::span<const std::uint8_t> image) {
  return image.size() > kHeadSize && has_text(image, 0, "LYNX");
}
bool is_program(std::span<const std::uint8_t> image) {
  return image.size() > kProgramHeadSize && has_text(image, 6, "BS93");
}

// ---- cards that a bare image says too little about ----

enum Trait : unsigned {
  kLeft = 1U << 0,
  kRight = 1U << 1,
  kBattery = 1U << 2,
  kEeprom = 1U << 3,
  kSpareBanks = 1U << 4 // the page's size is half of what the image suggests
};
struct Known {
  std::uint32_t crc;
  unsigned traits;
};
constexpr std::array<Known, 23> kKnown = {{{0x97501709, kLeft},                 // Centipede (prototype)
                                           {0x0271B6E9, kLeft},                 // Lexis
                                           {0x006FD398, kLeft},                 // NFL Football
                                           {0xBCD10C3A, kLeft},                 // Raiden (beta)
                                           {0x689F31A4, kLeft},                 // Raiden
                                           {0xAC564BAA, kRight},                // Gauntlet - The Third Encounter
                                           {0x7F0EC7AD, kRight},                // Gauntlet - The Third Encounter
                                           {0xDCD723E3, kRight},                // Gauntlet - The Third Encounter (beta)
                                           {0xA53649F1, kRight},                // Klax
                                           {0x4D5D94F4, kRight},                // Klax (beta)
                                           {0x6BCEAA9C, kBattery},              // Eye of the Beholder (prototype)
                                           {0xAE8C70F0, kBattery},              // Eye of the Beholder (prototype)
                                           {0xF1B307CB, kBattery},              // Eye of the Beholder
                                           {0x9D09BC4C, kEeprom},               // 8-Bit Slicks
                                           {0x427D0E97, kEeprom},               // A Bug's Trip Redux
                                           {0x95A1EA09, kEeprom | kSpareBanks}, // Alpine Games
                                           {0x6BE0E860, kEeprom | kSpareBanks}, // Alpine Games
                                           {0xCA7CF30B, kEeprom},               // MegaPak 1
                                           {0xB8879506, kEeprom},               // Sky Raider Redux
                                           {0xB2FA93D3, kEeprom},               // Unnamed
                                           {0x50B0575A, kEeprom},               // Vikings Saga - Protect The Love
                                           {0x18B006A9, kEeprom},               // Vikings Saga - Save The Love
                                           {0x7F8B5EFA, kEeprom}}};             // Wyvern Tales

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
  constexpr std::uint32_t kPolynomial = 0xEDB88320;
  std::uint32_t crc = ~0U;
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? kPolynomial : 0);
    }
  }
  return ~crc;
}

// ---- the loader's cipher: blocks of 51 bytes, each the cube root of its text by this modulus ----

constexpr std::size_t kBlock = 51;
using Number = std::array<std::uint8_t, kBlock>; // the highest byte first

constexpr Number kModulus = {0x35, 0xB5, 0xA3, 0x94, 0x28, 0x06, 0xD8, 0xA2, 0x26, 0x95, 0xD7, 0x71, 0xB2,
                             0x3C, 0xFD, 0x56, 0x1C, 0x4A, 0x19, 0xB6, 0xA3, 0xB0, 0x26, 0x00, 0x36, 0x5A,
                             0x30, 0x6E, 0x3C, 0x4D, 0x63, 0x38, 0x1B, 0xD4, 0x1C, 0x13, 0x64, 0x89, 0x36,
                             0x4C, 0xF2, 0xBA, 0x2A, 0x58, 0xF4, 0xFE, 0xE1, 0xFD, 0xAC, 0x7E, 0x79};

void add(Number& to, const Number& value) {
  unsigned carry = 0;
  for (std::size_t at = kBlock; at-- > 0;) {
    carry += unsigned{to[at]} + value[at];
    to[at] = static_cast<std::uint8_t>(carry);
    carry >>= 8;
  }
}
void reduce(Number& value) {
  if (value < kModulus) {
    return;
  }
  int borrow = 0;
  for (std::size_t at = kBlock; at-- > 0;) {
    const int left = value[at] - kModulus[at] - borrow;
    borrow = left < 0 ? 1 : 0;
    value[at] = static_cast<std::uint8_t>(left);
  }
}
// The modulus is less than a quarter of what the bytes hold, so a doubled remainder still fits.
Number product(const Number& a, const Number& b) {
  constexpr unsigned kTopBit = 0x80;
  Number result{};
  for (const std::uint8_t byte : b) {
    for (unsigned bit = kTopBit; bit != 0; bit >>= 1) {
      add(result, Number(result));
      reduce(result);
      if ((byte & bit) != 0) {
        add(result, a);
        reduce(result);
        reduce(result);
      }
    }
  }
  return result;
}

} // namespace

void LynxCartridge::check(std::span<const std::uint8_t> image) {
  constexpr std::size_t kSmallest = 0x400;
  if (has_text(image, 0, "LNX2")) {
    throw std::runtime_error("This is a Lynx card in the LNX2 format, which is not supported.");
  }
  if (!is_program(image) && (image.size() < kSmallest || image.size() > kLargest + kHeadSize)) {
    throw std::runtime_error("This is not an Atari Lynx card: those have up to 1024K.");
  }
}

void LynxCartridge::insert(std::span<const std::uint8_t> image) {
  remove();
  if (is_program(image)) {
    const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] << 8 | image[at + 1]); };
    constexpr std::size_t kAddressAt = 2;
    constexpr std::size_t kSizeAt = 4;
    const std::size_t end = std::clamp<std::size_t>(word(kSizeAt), kProgramHeadSize, image.size());
    program_ =
        Program{word(kAddressAt), {image.begin() + kProgramHeadSize, image.begin() + static_cast<std::ptrdiff_t>(end)}};
    return;
  }
  read_head(image);
}

void LynxCartridge::read_head(std::span<const std::uint8_t> image) {
  constexpr std::size_t kRotationAt = 58;
  constexpr std::size_t kSpareAt = 59;
  constexpr std::size_t kEepromAt = 60;
  std::size_t first_page = 0;
  std::size_t second_page = 0;
  if (is_card_file(image)) {
    first_page = static_cast<std::size_t>(image[4] | image[5] << 8);
    second_page = static_cast<std::size_t>(image[6] | image[7] << 8);
    rotation_ = image[kRotationAt] == 1 ? Rotation::Right : image[kRotationAt] == 2 ? Rotation::Left : Rotation::None;
    has_spare_banks_ = (image[kSpareAt] & 1) != 0;
    // From the 93C46 as 1 to the 93C86 as 5, and bit 7 for one of bytes. Some heads have only that bit.
    const unsigned kind = image[kEepromAt] & 7U;
    has_eeprom_ = (kind >= 1 && kind <= 5) || image[kEepromAt] == 0x80;
    if (kind >= 1 && kind <= 5) {
      eeprom_ = Nmc93c46((image[kEepromAt] & 0x80) != 0 ? Nmc93c46::Organisation::kBytes
                                                        : Nmc93c46::Organisation::kWords,
                         static_cast<Nmc93c46::Kind>(kind - 1));
    }
    image = image.subspan(kHeadSize);
  }
  rom_.assign(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(std::min(image.size(), kLargest)));
  look_up();
  if (first_page == 0) {
    first_page = (rom_.size() + kPages - 1) / kPages / (has_spare_banks_ ? 2 : 1);
  }
  lay_out(first_page, second_page);
  power_on();
}

void LynxCartridge::look_up() {
  const std::uint32_t crc = crc32(rom_);
  const auto known = std::ranges::find(kKnown, crc, &Known::crc);
  if (known == kKnown.end()) {
    return;
  }
  if ((known->traits & (kLeft | kRight)) != 0) {
    rotation_ = (known->traits & kLeft) != 0 ? Rotation::Left : Rotation::Right;
  }
  has_battery_ram_ = (known->traits & kBattery) != 0;
  has_eeprom_ = has_eeprom_ || (known->traits & kEeprom) != 0;
  has_spare_banks_ = has_spare_banks_ || (known->traits & kSpareBanks) != 0;
}

void LynxCartridge::lay_out(std::size_t first_page, std::size_t second_page) {
  constexpr std::uint8_t kEmpty = 0xFF;
  constexpr std::size_t kLongHead = 512; // of noughts, before a prototype's loader
  constexpr std::size_t kShortHead = 410;
  constexpr std::size_t kLargestPage = 0x800;
  first_page = std::min(std::bit_ceil(first_page), kLargestPage);
  second_page = second_page == 0 ? 0 : std::min(std::bit_ceil(second_page), kLargestPage);
  std::size_t end = 0;
  const auto place = [&](Bank& bank, std::size_t page) {
    bank = {end, page};
    end += page * kPages;
  };
  place(banks_[0], first_page);
  place(banks_[1], second_page);
  if (has_spare_banks_) {
    for (const std::size_t bank : {0U, 1U}) {
      if (rom_.size() > end) {
        place(banks_[bank + 2], banks_[bank].page);
      }
    }
  }
  rom_.resize(std::max(rom_.size(), end), kEmpty);
  const auto text = std::ranges::find_if(rom_, [](std::uint8_t byte) { return byte != 0; });
  const auto noughts = static_cast<std::size_t>(text - rom_.begin());
  if (noughts >= kShortHead) {
    loader_at_ = noughts >= kLongHead ? kLongHead : kShortHead;
  }
  if (has_battery_ram_) {
    kept_.assign(kBatteryRam, 0);
  } else if (has_eeprom_) {
    kept_.assign(eeprom_.words().size() * 2, 0);
  }
}

void LynxCartridge::remove() { *this = LynxCartridge{}; }

void LynxCartridge::power_on() {
  shift_ = 0;
  counter_ = 0;
  strobe_ = false;
  page_bit_ = false;
  spare_output_ = false;
  spare_high_ = false;
  update_eeprom();
}

std::optional<LynxCartridge::Program> LynxCartridge::decipher_loader() {
  constexpr std::size_t kMostBlocks = 5;
  if (rom_.empty()) {
    return std::nullopt;
  }
  const std::size_t blocks = 0x100U - rom_[loader_at_];
  if (blocks > kMostBlocks || loader_at_ + 1 + blocks * kBlock > rom_.size()) {
    return std::nullopt;
  }
  auto text = decipher(std::span(rom_).subspan(loader_at_ + 1, blocks * kBlock));
  if (!text) {
    return std::nullopt;
  }
  if (!is_prototype()) {
    counter_ = static_cast<std::uint32_t>(1 + blocks * kBlock);
  }
  return Program{kLoaderAddress, std::move(*text)};
}

std::optional<LynxCartridge::Program> LynxCartridge::read_loader(std::uint16_t address) {
  constexpr std::size_t kMostBlocks = 5;
  const std::size_t blocks = 0x100U - read(0);
  if (blocks > kMostBlocks) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> cipher(blocks * kBlock);
  std::ranges::generate(cipher, [this] { return read(0); });
  auto text = decipher(cipher);
  return text ? std::optional(Program{address, std::move(*text)}) : std::nullopt;
}

// Every block is a number of 51 bytes, the lowest last, whose cube is the text.
std::optional<std::vector<std::uint8_t>> LynxCartridge::decipher(std::span<const std::uint8_t> cipher) const {
  constexpr std::uint8_t kMark = 0x15; // which every block's text begins with
  std::vector<std::uint8_t> bytes;
  std::uint8_t sum = 0;
  for (; !cipher.empty(); cipher = cipher.subspan(kBlock)) {
    Number number{};
    std::ranges::copy(cipher.first(kBlock), number.rbegin());
    const Number text = product(number, product(number, number));
    if (text[0] != kMark && !is_prototype()) {
      return std::nullopt;
    }
    for (std::size_t at = kBlock - 1; at > 0; --at) {
      sum = static_cast<std::uint8_t>(sum + text[at]);
      bytes.push_back(sum);
    }
  }
  return bytes;
}

// ---- the lines ----

void LynxCartridge::set_strobe(bool high) {
  constexpr std::uint32_t kMask = kPages - 1;
  if (high) {
    counter_ = 0;
    if (!strobe_) {
      shift_ = (shift_ << 1 | (page_bit_ ? 1U : 0U)) & kMask;
    }
  }
  strobe_ = high;
  update_eeprom();
}

void LynxCartridge::set_spare_line(bool output, bool high) {
  spare_output_ = output;
  spare_high_ = high;
  update_eeprom();
}

void LynxCartridge::count() {
  constexpr std::uint32_t kCounterMask = 0x7FF;
  if (!strobe_) {
    counter_ = (counter_ + 1) & kCounterMask;
    update_eeprom();
  }
}

// The counter's bit 7 selects the EEPROM, and bit 1 is its clock. What it holds goes to and fro with `kept_`, which
// others may fill between two uses.
void LynxCartridge::update_eeprom() {
  constexpr std::uint32_t kSelect = 0x80;
  constexpr std::uint32_t kClock = 0x02;
  if (!has_eeprom_) {
    return;
  }
  const bool select = (counter_ & kSelect) != 0;
  if (select && !eeprom_selected_) {
    std::array<std::uint16_t, Nmc93c46::kMostWords> words{};
    for (std::size_t at = 0; at < eeprom_.words().size(); ++at) {
      words[at] = static_cast<std::uint16_t>(~(kept_[at * 2] | kept_[at * 2 + 1] << 8));
    }
    eeprom_.set_words(words);
  }
  eeprom_.set_lines(select, (counter_ & kClock) != 0, spare_output_ && spare_high_);
  if (!select && eeprom_selected_) {
    const auto words = eeprom_.words();
    for (std::size_t at = 0; at < words.size(); ++at) {
      kept_[at * 2] = static_cast<std::uint8_t>(~words[at]);
      kept_[at * 2 + 1] = static_cast<std::uint8_t>(~words[at] >> 8);
    }
  }
  eeprom_selected_ = select;
}

std::uint8_t LynxCartridge::peek(int bank) const {
  constexpr std::uint8_t kNothing = 0xFF;
  if (bank == 1 && has_battery_ram_) {
    return kept_[address(kBatteryPage) % kept_.size()];
  }
  auto place = static_cast<std::size_t>(bank);
  if (has_spare_banks_ && spare_output_ && spare_high_) {
    place += 2;
  }
  const Bank& from = banks_[place];
  return from.page != 0 ? rom_[from.offset + address(from.page)] : kNothing;
}

std::uint8_t LynxCartridge::read(int bank) {
  const std::uint8_t value = peek(bank);
  count();
  return value;
}

void LynxCartridge::write(int bank, std::uint8_t value) {
  if (bank == 1 && has_battery_ram_) {
    kept_[address(kBatteryPage) % kept_.size()] = value;
  }
  count();
}

void LynxCartridge::sync_state(emu::StateArchive& archive) {
  archive.section("lynx_card", 1, [&] {
    if (!kept_.empty()) {
      archive.sync_array("kept", std::span(kept_));
    }
    eeprom_.sync_state(archive);
    archive.sync("eeprom_selected", eeprom_selected_);
    archive.sync("shift", shift_);
    archive.sync("counter", counter_);
    archive.sync("strobe", strobe_);
    archive.sync("page_bit", page_bit_);
    archive.sync("spare_output", spare_output_);
    archive.sync("spare_high", spare_high_);
  });
}

} // namespace vitrine::devices
