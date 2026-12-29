// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/sega8/rom.cpp, sega8_slot.cpp (see cartridge.h), copyright-holders
// Fabio Priuli

#include "cores/sms/cartridge.h"

#include "common/sha1.h"

#include <algorithm>
#include <charconv>
#include <string>

namespace vitrine::cores::sms {
namespace {

// The boards and controllers are those of MAME's hash/sms.xml.
constexpr std::array<Game, 54> kGames = {{
    {0x2f8b5a66381dbbe7, Board::FourPak},                          // 4 PAK All Action
    {0x2f66b626416902a4, Board::Sega, PortDevice::Gun, false},     // 3D Gunner
    {0x77cc767bfae01e9c, Board::Sega, PortDevice::Paddle, false},  // Alex Kidd BMX Trial
    {0x835217550ecb9242, Board::Sega, PortDevice::Gun, false, 22}, // Assault City
    {0xa64f63eb81bfdd81, Board::HiCom}, // The Best Game Collection - Hang On + Pit Pot + Spy vs Spy
    {0x65ed4232b972e3d8, Board::HiCom}, // The Best Game Collection - Great Baseball + Great Soccer + Super Tennis
    {0xd3912814b33ce9ca, Board::HiCom}, // The Best Game Collection - Teddy Boy Blues + Pit-Pot + Astro Flash
    {0x5e20414c5eb61c3c,
     Board::HiCom}, // The Best Game Collection - Teddy Boy Blues + Great Soccer + Comical Machine Gun Joe
    {0x940af778df6190ef, Board::HiCom},    // The Best Game Collection - Ghost House + Teddy Boy Blues + Seishun Scandal
    {0x9ee8554a85dfc0a5, Board::HiCom},    // The Best Game Collection - Satellite-7 + Great Baseball + Seishun Scandal
    {0xcbcdcd85317becd7, Board::HiCom},    // The Best Game Collection
    {0x657051e0cf27377b, Board::HiCom},    // The Best Game Collection
    {0xc7eddfbdf0383e0b, Board::HiCom},    // The Best Game Collection
    {0xd7e67d15ccc12e9b, Board::Unbanked}, // Bubble Bobble
    {0xe7fefabd7a920fd7, Board::Unbanked}, // C_So!
    {0xc2e661e9b68a78e5, Board::Zemina},   // Cyborg Z
    {0x9ebd5a7b025e9807, Board::Korean},   // Dallyeora Pigu-Wang
    {0x5df1b4c00adb2b49, Board::Zemina},   // F-1 Spirit - The way to Formula-1
    {0x4e35c8375aba080c, Board::Unbanked}, // FA Tetris
    {0xbfa43eaa99c470ea, Board::Unbanked}, // Flashpoint
    {0xe8bcc3621e30ee44, Board::Sega, PortDevice::Paddle, true},   // Galactic Protector
    {0x57f0972109cb6f9a, Board::Sega, PortDevice::Gun, true, 9},   // Gangster Town
    {0x35a5f9a52cce6d70, Board::Korean188},                        // Game Mo-eumjip 188 Hap
    {0xbbe6bd6b59e5ae20, Board::Sega, PortDevice::Ball, true},     // Great Ice Hockey
    {0xf44299070c8f4d3c, Board::Korean},                           // Hong Kil Dong
    {0xa290e41e0218dd54, Board::Janggun},                          // Janggun ui Adeul
    {0x10a5095513efebae, Board::Korean},                           // Jang Pung II
    {0x1b2b525ef2ab2d7e, Board::Korean},                           // Jang Pung 3
    {0xb716266e936b7cd0, Board::Zemina},                           // Knightmare II - The Maze of Galious
    {0xa21286d282ca994c, Board::Sega, PortDevice::Gun, false, 13}, // Laser Ghost
    {0xeaae5c9d9de24c09, Board::Sega, PortDevice::Gun, false},     // Marksman Shooting & Trap Shooting & Safari Hunt
    {0x5491cce7b9c19cb4, Board::Sega, PortDevice::Gun, false},     // Marksman Shooting & Trap Shooting
    {0x7bd156cf8dc2ad07, Board::Sega, PortDevice::Paddle, false},  // Megumi Rescue
    {0x86242fcc8b9f93cd, Board::Sega, PortDevice::Gun, false, 21}, // Missile Defense 3-D
    {0x0275f34127af8167, Board::Sega, PortDevice::Gun, false},     // Missile Defense 3-D
    {0xfbee313aaa8d7ace, Board::Nemesis},                          // Nemesis
    {0x4b0c286448bde49f, Board::Zemina},                           // Nemesis 2
    {0x064040452b6bacc7, Board::Sega, PortDevice::Gun, false},     // Operation Wolf
    {0x9d0c8fb5f1ff6f59, Board::Zemina},                           // Penguin Adventure
    {0x6d9746c0e3c50e87, Board::Sega, PortDevice::Gun, false},     // Rambo III
    {0x6a561bff2f802226, Board::Sega, PortDevice::Gun, false, 15}, // Rescue Mission
    {0xc0256188b15271bb, Board::Korean},                           // Sangokushi 3
    {0x6c22e3fa928c2aed, Board::Sega, PortDevice::Gun, false},     // Shooting Gallery
    {0xc5afd5fa7b26da55, Board::Sega, PortDevice::Gun, false, 9},  // Space Gun
    {0x556d9ab4ba3c3a34, Board::Sega, PortDevice::Ball, true},     // Sports Pad Football
    {0x7634ce39e87049da, Board::Sega, PortDevice::Ball, true},     // Sports Pad Soccer
    {0x49f9d62f121d3b7e, Board::Zemina},                           // Street Master
    {0xf0e6a20c72f0fb0f, Board::Korean},                           // Super Boy I
    {0x5d65a308bb9ec8c4, Board::Zemina},                           // Super Boy 3
    {0x6135e4d0f76812f9, Board::Sega, PortDevice::Gun, false},     // Wanted
    {0xf98f9c0fd32b2392, Board::Zemina},                           // Wonsiin
    {0x202cc058ba46cc46, Board::Unbanked},                         // Xyzolog
    {0x83d6f261471dca20, Board::SeoJin},                           // Super Game 11-in-1
    {0xb74078c4a3e6d20d, Board::Sega, PortDevice::Paddle, false},  // Woody Pop - Shinjinrui no Block Kuzushi
}};

// The same for the Game Gear, from MAME's hash/gamegear.xml. Its other games have a board of Sega's or of Codemasters'.
constexpr std::array<Game, 56> kGearGames = {{
    {0xc3305d745792a931, Board::Sega, PortDevice::Pad, false, 0, true}, // Aerial Assault (Taiwan)
    {0xda0bf41dc5fd68a1, Board::Sega, PortDevice::Pad, false, 0, true}, // Alex Kidd in Miracle World (Taiwan)
    {0x5c1fef3b564fe137, Board::Sega, PortDevice::Pad, false, 0, true}, // Argos no Juujiken (Taiwan)
    {0x54a8cf79fac1f4c1, Board::Sega, PortDevice::Pad, false, 0, true}, // Black Belt (Taiwan)
    {0x06bbeb784f913b37, Board::Sega, PortDevice::Pad, false, 0,
     true}, // Castle of Illusion Starring Mickey Mouse (Europe, USA)
    {0xf009d56f5a47068b, Board::Sega, PortDevice::Pad, false, 0, true}, // Cave Dude (USA, prototype)
    {0x3b411c14c38ecc4c, Board::Sega, PortDevice::Pad, false, 0, true}, // The Cyber Shinobi (Taiwan)
    {0xe3da56644c098d07, Board::Sega, PortDevice::Pad, false, 0,
     true}, // Doki Doki Penguin Land - Uchuu Daibouken (Taiwan)
    {0xad438b8ed5aafab4, Board::Sega, PortDevice::Pad, false, 0, true}, // Double Dragon (Taiwan)
    {0xdb3c068671537324, Board::Codemasters, PortDevice::Pad, false, 0,
     true}, // The Excellent Dizzy Collection (Europe)
    {0x09a2acf3ed90101b, Board::Codemasters, PortDevice::Pad, false, 0,
     true}, // The Excellent Dizzy Collection (prototype)
    {0xb6a13d51c72b5767, Board::Codemasters, PortDevice::Pad, false, 0, true}, // Fantastic Dizzy (Europe)
    {0x3f4b02b6545a3ce0, Board::Sega, PortDevice::Pad, false, 0, true},        // Final Bubble Bobble (Taiwan)
    {0xd5c8fc8d931b7fb3, Board::Sega, PortDevice::Pad, false, 0, true},        // Forgotten Worlds (Taiwan)
    {0x3424fea350cde85a, Board::Sega, PortDevice::Pad, false, 0, true},        // Great Basketball (Taiwan)
    {0x5f7ddc93de74c971, Board::Sega, PortDevice::Pad, false, 0, true},        // Hokuto no Ken (Taiwan)
    {0x2b3bb8fd76fe706d, Board::Codemasters, PortDevice::Pad, false, 0, true}, // Jang Pung II (Kor)
    {0x434a9a21a2662bff, Board::Codemasters, PortDevice::Pad, false, 0,
     true},                                                             // Street Battle (US, SMS mode, prototype)
    {0xe3bb68ce42be58fc, Board::Sega, PortDevice::Pad, false, 0, true}, // Kung Fu Kid (Taiwan)
    {0xcb36be9b9f67966f, Board::Sega, PortDevice::Pad, false, 0, true}, // Lord of Sword (Taiwan)
    {0x76f3c504d7170671, Board::Eeprom},                                // The Majors Pro Baseball (USA)
    {0xd2580137c641192d, Board::Sega, PortDevice::Pad, false, 0, true}, // Mickey Mouse no Castle Illusion (Japan)
    {0x127a7e6706f6d9b1, Board::Eeprom},                                // Nomo's World Series Baseball (Japan)
    {0x53fd026008be77cd, Board::Sega, PortDevice::Pad, false, 0, true}, // Olympic Gold (Europe, v1)
    {0xb7e5ae436ccaa998, Board::Sega, PortDevice::Pad, false, 0, true}, // Olympic Gold (Japan, USA, v0)
    {0x0fb4200fa291fe57, Board::Sega, PortDevice::Pad, false, 0, true}, // Out Run Europa (Europe, Brazil)
    {0xdd842a7294eee7ba, Board::Sega, PortDevice::Pad, false, 0, true}, // Out Run Europa (USA)
    {0x14b19ee7f6ef3984, Board::Sega, PortDevice::Pad, false, 0, true}, // Paperboy (Taiwan)
    {0x76464809826a0cee, Board::Sega, PortDevice::Pad, false, 0, true}, // Predator 2 (Europe, USA)
    {0x0672814b9fb20dd2, Board::Sega, PortDevice::Pad, false, 0, true}, // Prince of Persia (Europe)
    {0x80a5bdc835ed63a0, Board::Sega, PortDevice::Pad, false, 0, true}, // Prince of Persia (Taiwan)
    {0x7820699ee6b214f3, Board::Sega, PortDevice::Pad, false, 0, true}, // Prince of Persia (USA)
    {0xfaac2b420cb895ae, Board::Eeprom},                                // Pro Yakyuu GG League '94 (Japan)
    {0xbf78122a549ad9b0, Board::Eeprom},                                // Pro Yakyuu GG League (Japan)
    {0x7c32614ef0fb330f, Board::Sega, PortDevice::Pad, false, 0, true}, // Quartet (Taiwan)
    {0xc789e7f9450c8eaa, Board::Sega, PortDevice::Pad, false, 0, true}, // R.C. Grand Prix (USA)
    {0x96bf8a67919218aa, Board::Sega, PortDevice::Pad, false, 0, true}, // Rastan Saga (Japan)
    {0x908b532564c67014, Board::Sega, PortDevice::Pad, false, 0, true}, // R-Type (Taiwan)
    {0xb21b5ce444e483cb, Board::Sega, PortDevice::Pad, false, 0, true}, // Scramble Spirits (Taiwan)
    {0x3b699b84b7ebaa3a, Board::Sega, PortDevice::Pad, false, 0, true}, // Secret Command (Taiwan)
    {0x11cb726c49748289, Board::Sega, PortDevice::Pad, false, 0, true}, // Seishun Scandal (Taiwan)
    {0xb5fabb4a9a43f749, Board::Sega, PortDevice::Pad, false, 0, true}, // Shadow Dancer (Taiwan)
    {0xa63bdab47d3f6485, Board::Sega, PortDevice::Pad, false, 0, true}, // Shadow of the Beast (Taiwan)
    {0x94f1113a6b19b7fa, Board::Codemasters, PortDevice::Pad, false, 0, true}, // Street Hero (USA, prototype)
    {0x7218b455819dd965, Board::Sega, PortDevice::Pad, false, 0, true},        // Street Hero (USA, prototype alt)
    {0x43b822bbccdc666e, Board::Sega, PortDevice::Pad, false, 0, true},        // Strider (Taiwan)
    {0xe4e3464aa4b93787, Board::Sega, PortDevice::Pad, false, 0, true},        // Submarine Attack (Taiwan)
    {0xcb4a08b89cc24154, Board::Sega, PortDevice::Pad, false, 0, true},        // Super Kick Off (Europe)
    {0x3772e9dc07b15de6, Board::Sega, PortDevice::Pad, false, 0, true},        // Super Tetris (Korea)
    {0xb757b45a07ae6530, Board::Sega, PortDevice::Pad, false, 0, true},        // Taito Chase H.Q. (Japan)
    {0x6d6209c642b854ea, Board::Sega, PortDevice::Pad, false, 0, true},        // Taito Chase H.Q. (USA)
    {0x93d93e3f79b7e206, Board::Sega, PortDevice::Pad, false, 0, true},        // Thunder Blade (Taiwan)
    {0x66d31ed6bb6dfedd, Board::Eeprom},                                       // World Series Baseball '95 (USA)
    {0x333dd99f11781d6d, Board::Eeprom},                                       // World Series Baseball (USA, v1)
    {0xccfd03edf130f28e, Board::Eeprom},                                       // World Series Baseball (USA, v0)
    {0x59e2fab18a0244ef, Board::Sega, PortDevice::Pad, false, 0,
     true}, // WWF WrestleMania: Steel Cage Challenge (Europe)
}};

constexpr std::size_t kLargePage = 0x4000;
constexpr std::uint8_t kFloating = 0xFF;
constexpr std::uint16_t kSerial = 0x8000;
constexpr std::uint8_t kSerialOn = 0x08;

[[nodiscard]] std::uint8_t turn_round(std::uint8_t value) {
  unsigned turned = 0;
  for (unsigned bit = 0; bit < 8; ++bit) {
    turned |= (static_cast<unsigned>(value) >> bit & 1U) << (7 - bit);
  }
  return static_cast<std::uint8_t>(turned);
}

// Codemasters' header has the sum of the cartridge's words, and what makes it nought.
[[nodiscard]] bool has_codemasters_sum(std::span<const std::uint8_t> image) {
  constexpr std::size_t kSum = 0x7FE6;
  if (image.size() < 2 * kLargePage) {
    return false;
  }
  const unsigned sum = image[kSum] | static_cast<unsigned>(image[kSum + 1]) << 8;
  const unsigned rest = image[kSum + 2] | static_cast<unsigned>(image[kSum + 3]) << 8;
  return sum != 0 && sum + rest == 0x10000;
}

} // namespace

Game find_game(std::span<const std::uint8_t> image, std::string_view name) {
  constexpr std::size_t kDigits = 16;
  constexpr int kHexadecimal = 16;
  const std::string digest = sha1_hex(std::as_bytes(image));
  std::uint64_t first = 0;
  std::from_chars(digest.data(), digest.data() + kDigits, first, kHexadecimal);
  const auto found = std::ranges::find(kGames, first, &Game::sha1);
  if (found != kGames.end()) {
    Game game = *found;
    game.master_system = true;
    return game;
  }
  const auto gear = std::ranges::find(kGearGames, first, &Game::sha1);
  if (gear != kGearGames.end()) {
    return *gear;
  }
  Game game{first, has_codemasters_sum(image) ? Board::Codemasters : Board::Sega};
  game.master_system = name.ends_with(".sms") || name.ends_with(".SMS");
  return game;
}

void Cartridge::insert(std::span<const std::uint8_t> image, Board board) {
  constexpr std::size_t kCopierHeader = 512;
  if (image.size() % kLargePage == kCopierHeader) {
    image = image.subspan(kCopierHeader);
  }
  board_ = board;
  rom_.assign(image.begin(), image.end());
  rom_.resize((rom_.size() + kLargePage - 1) / kLargePage * kLargePage, kFloating);
  power_on();
}

void Cartridge::power_on() {
  control_ = 0;
  for (std::size_t bank = 0; bank < banks_.size(); ++bank) {
    banks_[bank] = static_cast<std::uint8_t>(bank);
  }
  if (board_ == Board::Codemasters) {
    banks_[2] = 0;
  } else if (board_ == Board::Nemesis) {
    banks_[0] = 0xFF;
  } else if (board_ == Board::Eeprom) {
    serial_ = {};
    serial_lines_ = 0;
  } else if (board_ == Board::HiCom || board_ == Board::Korean188 || board_ == Board::FourPak) {
    banks_.fill(0);
  }
  map();
}

void Cartridge::map_large(std::size_t bank, int number) {
  constexpr std::size_t kHalves = 2;
  const std::size_t place = static_cast<std::size_t>(number) % (rom_.size() / kLargePage) * kLargePage;
  pages_[bank * kHalves] = place;
  pages_[bank * kHalves + 1] = place + kPageSize;
}

void Cartridge::map() {
  first_ = 0;
  turned_.fill(false);
  if (rom_.empty()) {
    return;
  }
  const std::size_t pages = rom_.size() / kPageSize;
  switch (board_) {
  case Board::Sega:
  case Board::Korean:
  case Board::Codemasters:
  case Board::Unbanked:
  case Board::Eeprom:
    for (std::size_t bank = 0; bank < 3; ++bank) {
      map_large(bank, banks_[bank]);
    }
    if (board_ == Board::Codemasters) {
      first_ = pages_[0];
    }
    break;
  case Board::SeoJin:
    for (std::size_t bank = 0; bank < 3; ++bank) {
      map_large(bank, (control_ & 0x0F) << 1 | banks_[bank]);
    }
    first_ = static_cast<std::size_t>(control_ & 0x0F) * 2 * kLargePage % rom_.size();
    break;
  case Board::FourPak:
    map_large(0, banks_[0]);
    map_large(1, banks_[1]);
    map_large(2, (banks_[0] & 0x30) + banks_[2]);
    first_ = pages_[0];
    break;
  case Board::HiCom:
    map_large(0, banks_[0] * 2);
    map_large(1, banks_[0] * 2 + 1);
    map_large(2, 0);
    first_ = pages_[0];
    break;
  case Board::Zemina:
  case Board::Nemesis:
  case Board::Janggun:
    for (std::size_t page = 0; page < pages_.size(); ++page) {
      pages_[page] = banks_[page] % pages * kPageSize;
      turned_[page] = board_ == Board::Janggun && (banks_[page] & 0x80) != 0;
    }
    first_ = pages_[0];
    break;
  case Board::Korean188:
    for (std::size_t page = 0; page < pages_.size(); ++page) {
      const std::size_t bank = banks_[0] ^ 0x1FU;
      pages_[page] = (page < 2 ? page : bank + page - 2) % pages * kPageSize;
    }
    break;
  }
}

int Cartridge::ram_place(std::uint16_t address) const {
  constexpr std::uint8_t kRamOn = 0x08;
  constexpr std::uint8_t kUpperRam = 0x04;
  constexpr std::uint8_t kCodemastersRamOn = 0x80;
  if (board_ == Board::Codemasters) {
    return address >= 0xA000 && (banks_[1] & kCodemastersRamOn) != 0
               ? (banks_[1] & 3) * static_cast<int>(kPageSize) + (address & 0x1FFF)
               : -1;
  }
  const bool sega = board_ == Board::Sega || board_ == Board::Korean;
  return sega && address >= 0x8000 && (control_ & kRamOn) != 0
             ? ((control_ & kUpperRam) != 0 ? static_cast<int>(kLargePage) : 0) + (address & 0x3FFF)
             : -1;
}

std::uint8_t Cartridge::read(std::uint16_t address) const {
  constexpr std::uint16_t kFixed = 0x400; // the first 1K, which holds the interrupts' places, is always there
  constexpr std::uint8_t kSeoJinChange = 0x80;
  if (rom_.empty()) {
    return kFloating;
  }
  if (address < kFixed) {
    const std::uint8_t value = rom_[first_ + address];
    return board_ == Board::SeoJin ? value ^ kSeoJinChange : value;
  }
  const int ram = ram_place(address);
  if (ram >= 0) {
    return ram_[static_cast<std::size_t>(ram)];
  }
  if (board_ == Board::Eeprom && address == kSerial && (control_ & kSerialOn) != 0) {
    constexpr std::uint8_t kLines = 0xFC;
    return static_cast<std::uint8_t>((serial_lines_ & kLines) | 0x02 | (serial_.output() ? 1 : 0));
  }
  const std::size_t page = address / kPageSize;
  const std::uint8_t value = rom_[pages_[page] + address % kPageSize];
  if (turned_[page]) {
    return turn_round(value);
  }
  return board_ == Board::SeoJin ? value ^ kSeoJinChange : value;
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (rom_.empty()) {
    return;
  }
  const int ram = ram_place(address);
  if (ram >= 0) {
    ram_[static_cast<std::size_t>(ram)] = value;
  }
  constexpr std::array<std::uint8_t, 4> kZeminaPages = {4, 5, 2, 3};
  switch (board_) {
  case Board::Eeprom:
    if (address == kSerial && (control_ & kSerialOn) != 0) {
      write_serial(value);
    }
    return;
  case Board::Codemasters:
    if (address < 0xC000 && address % kLargePage == 0) {
      banks_[address / kLargePage] = value;
    }
    break;
  case Board::Korean:
    if (address == 0xA000) {
      banks_[2] = value;
    }
    break;
  case Board::Zemina:
  case Board::Nemesis:
    if (address < kZeminaPages.size()) {
      banks_[kZeminaPages[address]] = value;
    }
    break;
  case Board::Janggun:
    if (address >= kLargePage && address % kPageSize == 0) {
      banks_[address / kPageSize] = value;
    }
    break;
  case Board::Korean188:
    if ((address & 0x6000) == 0x2000) {
      banks_[0] = value;
    }
    break;
  case Board::FourPak:
    if (address == 0x3FFE || address == 0x7FFF || address == 0xBFFF) {
      banks_[address / kLargePage] = value;
    }
    break;
  default:
    return;
  }
  map();
}

// The words are kept turned over, so that a blank memory is all noughts, which the battery's file leaves out.
void Cartridge::write_serial(std::uint8_t value) {
  constexpr unsigned kData = 0;
  constexpr unsigned kClock = 1;
  constexpr unsigned kSelect = 2;
  constexpr unsigned kBlank = 0xFFFF;
  const auto on = [value](unsigned line) { return (value >> line & 1) != 0; };
  serial_lines_ = value;
  std::array<std::uint16_t, devices::Nmc93c46::kWords> words{};
  for (std::size_t word = 0; word < words.size(); ++word) {
    words[word] =
        static_cast<std::uint16_t>((ram_[2 * word] | static_cast<unsigned>(ram_[2 * word + 1]) << 8) ^ kBlank);
  }
  serial_.set_words(words);
  serial_.set_lines(on(kSelect), on(kClock), on(kData));
  for (std::size_t word = 0; word < words.size(); ++word) {
    const unsigned now = serial_.words()[word] ^ kBlank;
    ram_[2 * word] = static_cast<std::uint8_t>(now);
    ram_[2 * word + 1] = static_cast<std::uint8_t>(now >> 8);
  }
}

void Cartridge::write_above(std::uint16_t address, std::uint8_t value) {
  constexpr std::uint16_t kControl = 0xFFFC;
  constexpr std::uint16_t kSeoJinGame = 0xFFF0;
  if (rom_.empty() || address < kSeoJinGame) {
    return;
  }
  const std::size_t bank = address - kControl - 1U; // for those above the control
  constexpr std::uint8_t kSerialReset = 0x80;
  switch (board_) {
  case Board::Eeprom:
    if (address == kControl && (value & kSerialReset) != 0) {
      write_serial(0);
    }
    [[fallthrough]];
  case Board::Sega:
  case Board::Korean:
    if (address == kControl) {
      control_ = value;
    } else if (address > kControl) {
      banks_[bank] = value;
    }
    break;
  case Board::SeoJin:
    if (address == kSeoJinGame) {
      control_ = value;
    } else if (address > kControl) {
      banks_[bank] = value;
    }
    break;
  case Board::Janggun:
    if (address > kControl) {
      banks_[bank * 2] = static_cast<std::uint8_t>(value * 2);
      banks_[bank * 2 + 1] = static_cast<std::uint8_t>(value * 2 + 1);
    }
    break;
  case Board::HiCom:
    if (address == 0xFFFF) {
      banks_[0] = value;
    }
    break;
  default:
    return;
  }
  map();
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("banks", std::span(banks_));
    archive.sync("control", control_);
    if (board_ == Board::Eeprom) {
      serial_.sync_state(archive);
      archive.sync("serial_lines", serial_lines_);
    }
  });
  if (archive.is_reading()) {
    map();
  }
}

} // namespace vitrine::cores::sms
