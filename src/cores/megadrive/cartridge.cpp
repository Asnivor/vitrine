// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/megadrive/, ares @ 620acad1fa mia/medium/mega-drive.cpp (see
// cartridge.h), copyright-holders Fabio Priuli, MetalliC; Copyright (c) 2004-2025 ares team, Near et al

#include "cores/megadrive/cartridge.h"

#include "common/sha1.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <string_view>

namespace vitrine::cores::megadrive {
namespace {

// The boards are those of MAME's hash/megadriv.xml.
constexpr auto kGames = std::to_array<Game>({
    {0xca02845fa49cd46c, Board::Quack},                    // QuackShot - Starring Donald Duck (World, rev. A)
    {0xaaeaa6cdc7e69c44, Board::Many},                     // 12 in 1
    {0x1524762a122b887b, Board::TwoInOne},                 // 2 in 1 - Fantastic Dizzy & Cosmic Spacehead (Europe)
    {0xbfec2413b16af4f0, Board::TwoInOne},                 // 2 in 1 - Psycho Pinball & Micro Machines (Europe)
    {0x2aceca16f13d6a7a, Board::Many},                     // 4 in 1
    {0xb620c2bebd5bab39, Board::Answers, Extra::BugsLife}, // A Bug's Life (bootleg?)
    {0x423fdfb037c4a3e6, Board::Ram,
     Extra::Ram64}, // Advanced Daisenryaku - Deutsch Dengeki Sakusen (Japan, prototype 19910307)
    {0xdbaa2f60df581102, Board::Ram, Extra::Ram16},   // ATP Tour Championship Tennis (prototype, 19940509)
    {0x6d49a0db7687ccad, Board::Ram, Extra::Ram16},   // Barver Battle Saga - Tàikōng Zhànshì - Mófǎ Zhànshì (Taiwan)
    {0xf481b970756c482d, Board::Beggar},              // Beggar Prince (Europe, USA)
    {0x1aeaef203c7d55fa, Board::Beggar},              // Beggar Prince (rev 1) (Europe, USA)
    {0x2bbb454900ac9917, Board::Eeprom, Extra::Arts}, // Bill Walsh College Football (Europe, USA)
    {0x1a06213a3a26c910, Board::Eeprom, Extra::Tournament},    // Blockbuster World Video Game Championship II (USA)
    {0x0f4bec98af08027f, Board::Eeprom, Extra::Cricket},       // Brian Lara Cricket (Europe, 199503)
    {0x032eb1a15c95540b, Board::Eeprom, Extra::Cricket},       // Brian Lara Cricket (Europe, 199506)
    {0x0b08788a0f8214c5, Board::Eeprom, Extra::Cricket96},     // Brian Lara Cricket 96 (Europe, 199603)
    {0x3e1ef39e9008a4a5, Board::Eeprom, Extra::Cricket96},     // Brian Lara Cricket 96 (Europe, 199604)
    {0x89c39f00745f2a87, Board::Ram, Extra::Ram16},            // Buck Rogers - Countdown to Doomsday (Europe, USA)
    {0xbe1a66bd1f75f5b1, Board::Ram, Extra::Ram16},            // Chāojí Dà Fùwēng (Taiwan, unprotected)
    {0x48017a7fd32593e6, Board::Answers, Extra::MahjongClub},  // Chāojí Májiàng Club (Taiwan)
    {0x2aa4f27b2be3d980, Board::Answers, Extra::SmartMouse},   // Chāojí Pūkè (Taiwan)
    {0x0dbbe740b14077fe, Board::Eeprom, Extra::Slam},          // College Slam (USA)
    {0x03f48da0541dac5a, Board::Answers, Extra::MahjongLover}, // Dǔ Shén Zhī Mènghuàn Pūkè (Taiwan)
    {0xeb4aca22f8b5837a, Board::Eeprom, Extra::Sega},          // Evander Holyfield's 'Real Deal' Boxing (World)
    {0x9337ad0318061e70, Board::Ram, Extra::Ram16},            // FIFA 97 Gold Edition (Europe, USA)
    {0xad1202a2e4166f82, Board::Ram, Extra::Ram16},            // FIFA Soccer 95 (Korea)
    {0x9c978aaab10e16be, Board::Eeprom, Extra::Slam},          // Frank Thomas Big Hurt Baseball (Europe, USA)
    {0x17481c8327433bfc, Board::Realtec},                      // Funny World & Balloon Boy (USA)
    {0x097811a4c590c885, Board::Answers,
     Extra::Argentina}, // Futbol Argentino 96 (Argentina) (hack of J. League Pro Striker 2)
    {0x59e3cf744636e4a2, Board::Answers, Extra::MahjongLover}, // Fēngkuáng Táohuāyuán (Taiwan)
    {0x7a6e06846a94df2d, Board::Ram, Extra::Ram16},            // Fēngshén Yīngjié Chuán (Taiwan, unprotected)
    {0x9673b519c16883c1, Board::Eeprom, Extra::Sega},          // Game Toshokan (Japan, rev. A)
    {0x7654d10444b68b17, Board::Many},                         // Golden 10 in 1
    {0xdb28d70f9b744004, Board::Eeprom, Extra::Sega},          // Greatest Heavyweights (Europe)
    {0x1d5fe812df75e0dc, Board::Eeprom, Extra::Sega},          // Greatest Heavyweights (Japan)
    {0x4ef7aec80003aab0, Board::Eeprom, Extra::Sega},          // Greatest Heavyweights (USA)
    {0x88812ae494288fbf, Board::Ram, Extra::Ram64},            // HardBall III (USA)
    {0xebdf20fd8aaeb3c7, Board::Eeprom, Extra::Sega},          // Honoo no Toukyuuji - Dodge Danpei (Japan)
    {0xd8936c1023db646e, Board::Lion3},                        // Hua Mu Lan - Mulan (China)
    {0xdf7a252787531740, Board::Answers, Extra::SmartMouse},   // Huānlè Táoqì Shǔ - Smart Mouse (Taiwan)
    {0x59d2352ecb31bc13, Board::Eeprom, Extra::Arts},          // John Madden Football '93 (Europe, USA)
    {0x417acacb9f9ef90d, Board::Eeprom, Extra::Arts},          // John Madden Football '93 - Championship Edition (USA)
    {0x0b4f63b8de2dcc43, Board::Answers, Extra::SmartMouse},   // Ju Ji Ma Jiang II - Ye Yan Bian (China, protected)
    {0xfe9ec21bd206ad1a, Board::Answers, Extra::MahjongLover}, // Jī Májiàng - Zhī Májiàng Qíngrén (China)
    {0x80d0635083351f62, Board::Answers, Extra::MahjongLover}, // Jī Májiàng - Zhī Májiàng Qíngrén (China, alt)
    {0xd05c770312feec38, Board::Ram, Extra::Ram64}, // Jīn Guànjūn Xiōngdì Xiàng - Shìjiè Zhí Bàng Zhēngbà Zhàn (Taiwan)
    {0xaeee33bfc2c440b6, Board::Answers, Extra::Kof98},      // K.O.F 98'
    {0xf190548380691c45, Board::Wukong},                     // Legend of Wukong (Europe, USA)
    {0x3dca68795b6c9a16, Board::Answers, Extra::SmartMouse}, // Lei Dian II - Thunderbolt II (Taiwan)
    {0xc8005e4cf4bd87c0, Board::Lion3},                      // Lion King 3
    {0x5fc4591fbb1acc64, Board::Answers, Extra::ElfWor},     // Líng Huàn Dàoshi - Super Magician (China)
    {0x761e0903798a8d0a, Board::Ram, Extra::Ram64},          // Madden NFL 98 (USA)
    {0xea9ae2043c97db71, Board::Eeprom, Extra::Sega},        // Mega Man - The Wily Wars (Europe)
    {0xab29077a6a5c2ccc, Board::Pads, Extra::Codemasters},   // Micro Machines 2 - Turbo Tournament (Europe, J-Cart)
    {0xcb5fb33212592809, Board::Pads, Extra::Codemasters},  // Micro Machines 2 - Turbo Tournament (Europe, J-Cart, alt)
    {0x6d3df64ab8bb0b55, Board::Pads, Extra::Codemasters},  // Micro Machines Military (Europe, J-Cart)
    {0x9f47fcc7bb2f5921, Board::Pads, Extra::Codemasters},  // Micro Machines Turbo Tournament 96 (Europe, J-Cart)
    {0xe8ff759679a0df2b, Board::Pads, Extra::Codemasters},  // Micro Machines Turbo Tournament 96 (Europe, v1.1, J-Cart)
    {0x52e7ade244d48bc2, Board::Ram, Extra::Ram16},         // Might and Magic - Gates to Another World (Europe, USA)
    {0xd366d05644eb59a1, Board::Ram, Extra::Ram64},         // Might and Magic III - Isles of Terra (USA, prototype)
    {0xe108342d53e1542d, Board::Ram, Extra::Ram16},         // Nakajima Satoru Kanshuu F1 Grand Prix (Japan)
    {0x99c5bc57fdea7f9d, Board::Eeprom, Extra::Jam},        // NBA Jam (Europe, USA)
    {0x55f2b26a932c69b2, Board::Eeprom, Extra::Jam},        // NBA Jam (Europe, USA, v1.1)
    {0x2a88b2e1ecf115fa, Board::Eeprom, Extra::Jam},        // NBA Jam (Japan)
    {0x1aad8b146ec1eb2a, Board::Eeprom, Extra::Jam},        // NBA Jam (prototype 199304xx)
    {0xddbf09c5e6ed5d52, Board::Eeprom, Extra::Tournament}, // NBA Jam T.E. - Tournament Edition (World)
    {0x0f5bb5d5352fe2eb, Board::Eeprom,
     Extra::Tournament},                            // NBA Jam T.E. - Tournament Edition (World, 2002 fix release)
    {0x115c2e8cfa6bc457, Board::Ram, Extra::Ram16}, // NBA Live 95 (Korea)
    {0x89b98867c7393371, Board::Ram, Extra::Ram16}, // NBA Live 98 (USA)
    {0xad0150d0c0cabe1a, Board::Ram, Extra::Ram16}, // NFL Football '94 Starring Joe Montana (USA)
    {0x5c8b6eb2934cb97e, Board::Eeprom, Extra::Tournament},   // NFL Quarterback Club (World)
    {0x2948419532a60794, Board::Eeprom, Extra::Quarterback},  // NFL Quarterback Club 96 (Europe, USA)
    {0x5a11c7e3c925a6e2, Board::Ram, Extra::Ram16},           // NHL '94 (Europe, USA)
    {0x7204633fbb9966ac, Board::Ram, Extra::Ram16},           // NHL 96 (Europe, USA)
    {0x6771e9b660bde010, Board::Ram, Extra::Ram64},           // NHL 98 (USA)
    {0x4e6dd50d0f671b89, Board::Ram, Extra::Ram64},           // NHLPA 2003 (Russia)
    {0x8efc1cacb079ea22, Board::Eeprom, Extra::Arts},         // NHLPA Hockey 93 (Europe, USA)
    {0xaf5dbf3e70417753, Board::Eeprom, Extra::Arts},         // NHLPA Hockey 93 (Europe, USA, v1.1 alt)
    {0x2ab048fc7209df28, Board::Eeprom, Extra::Arts},         // NHLPA Hockey 93 (Europe, USA, v1.1)
    {0x9cc3419ca7ecaf0d, Board::Eeprom, Extra::Sega},         // Ninja Burai Densetsu (Japan)
    {0x139b9cea418c7c93, Board::Pads},                        // Pete Sampras Tennis '96 (Europe, J-Cart)
    {0x4c830ace4590294b, Board::Pads},                        // Pete Sampras Tennis (Europe, USA, J-Cart)
    {0x222a66cdb8865a7f, Board::Pads},                        // Pete Sampras Tennis (Europe, USA, J-Cart, alt 2)
    {0x3f73dcabcdf0d781, Board::Pads},                        // Pete Sampras Tennis (Europe, USA, J-Cart, alt)
    {0x73935bfbdf63d340, Board::Ram, Extra::Ram16},           // PGA Tour Golf (Europe, USA, v1.1)
    {0x1b173a1b674a6d5b, Board::Ram, Extra::Ram16},           // PGA Tour Golf (Europe, USA, v1.2)
    {0x89b50dae5c88f633, Board::Ram, Extra::Ram16},           // PGA Tour Golf II (Europe, USA)
    {0x710b6fd5b965aea6, Board::Ram, Extra::Ram16},           // Phantasy Star II (Europe, USA, rev. A)
    {0xd10de935e099c520, Board::Answers, Extra::Kof99},       // Pocket Monsters
    {0x3d667aea1b6fa980, Board::Answers, Extra::Pocket},      // Pocket Monsters (alt protection)
    {0xdae100dfaee1b5b7, Board::Lion3},                       // Pocket Monsters 2
    {0xf65af5d86aba33bd, Board::Stadium},                     // Pokemon Stadium
    {0x9d446471b8fe37b0, Board::Ram, Extra::Ram16},           // Pro Yakyuu Super League '91 (Japan)
    {0x274d98e0c04caed3, Board::Ram, Extra::Ram64},           // Psy-O-Blade (Japan)
    {0x84851ce4527761b8, Board::Eeprom, Extra::Arts},         // Rings of Power (Europe, USA)
    {0xa435ac53589a29db, Board::Eeprom, Extra::Sega},         // Rockman Mega World (Japan, EEPROM)
    {0x808d29751b572ada, Board::Answers, Extra::Rockman},     // Rockman X3 (Taiwan, Gamtec protection)
    {0x37024d0088fab1d7, Board::Answers, Extra::Rockman},     // Rockman X3 (Taiwan, SMB protection)
    {0x4264625be91c3d96, Board::Eeprom, Extra::Cricket96},    // Shane Warne Cricket (Australia)
    {0x5649fa1fbfb28d58, Board::Lion2},                       // Shi Zi Wang II - Lion King II
    {0xc5278d513ac7b627, Board::Answers, Extra::Mahjong16},   // Shíliù Zhāng Májiàng II (China)
    {0x7714e01819ab4a0f, Board::Answers, Extra::SoulBlade},   // Soul Blade
    {0x28cef4b6829a791c, Board::Lion3},                       // Soul Edge vs Samurai Spirits
    {0xe223513d9bcecb49, Board::Eeprom, Extra::Sega},         // Sports Talk Baseball (USA)
    {0x2a561b6e47c93272, Board::Squirrel},                    // Squirrel King (Taiwan)
    {0x791ee690b2929d4e, Board::Star},                        // Star Odyssey (USA)
    {0x24252ca934be3f00, Board::Ram, Extra::Ram16},           // Starflight (Europe, USA)
    {0x41722d8c0b4865ca, Board::Ram, Extra::Ram16},           // Starflight (Europe, USA, v1.1)
    {0x6b2a6de2622735f6, Board::Many},                        // Super 15 in 1
    {0x83b48e13b56e7f4b, Board::Many},                        // Super 19 in 1
    {0x03f40c14624f1522, Board::Answers, Extra::SuperBubble}, // Super Bubble Bobble MD (Taiwan?)
    {0x03511210bee6fdce, Board::Lion3},                       // Super Donkey Kong 99 (protected)
    {0x8c4689b23e1975ae, Board::Lion3},                       // Super King Kong 99
    {0xde10115ce6a7eb41, Board::Answers, Extra::Mario2},      // Super Mario 2 1998
    {0x2ccf970fffd173f1, Board::Mario64},                     // Super Mario World 64
    {0x5011e16f0ab3a648, Board::Answers, Extra::Rockman},     // Super Mario World ~ Super Mario Bros.
    {0x957850ce688dcf9c, Board::Pads},                        // Super Skidmarks (Europe, J-Cart)
    {0x1ec5fb1e7c8adfaf, Board::Pads},                        // Super Skidmarks (USA, prototype)
    {0xbf1015cb580a5b69, Board::Answers, Extra::RedCliff},    // Sānguó Yǎnyì - Huǒshāo Chìbì (Taiwan)
    {0x654024f969e4b1ee, Board::Pads},                        // Tachki (Russia)
    {0xd117b85ba12f5148, Board::Truco},                       // TC 2000 (Argentina, protected)
    {0x403a33cfbf72cc98, Board::Tekken},                      // Tekken Special
    {0x9bf4cda850495d78, Board::Realtec},                     // The Earth Defense (USA)
    {0xcdef3008dec2ce1a, Board::Answers, Extra::Kof99},       // The King of Fighters '99
    {0x3947f8b784eb00fb, Board::Answers, Extra::Kof99},       // The King of Fighters '99 (alt)
    {0x717ed1edea0116c0, Board::Ram, Extra::Ram16},           // The Story of Thor - A Successor of The Light (France)
    {0x6c68e4c7a5a14f92, Board::Squirrel},                    // Tiny Toon Adventures 3 (Taiwan)
    {0xa17b48e45235a744, Board::Realtec},                     // Tom Clown (USA)
    {0x617be8de1444ae0c, Board::Lion3},                       // Top Fighter 2000 MK VIII
    {0xc0981b524d5e1c53, Board::TriplePlay},                  // Triple Play '96 (USA)
    {0x007bee242384db18, Board::TriplePlay},                  // Triple Play Gold (USA)
    {0x51013c30ae736bd4, Board::Truco},                       // Truco '96 (Argentina, protected)
    {0x80fc2a6a6b8b943f, Board::Eeprom, Extra::Sega},         // Turma da Mônica na Terra dos Monstros (Brazil)
    {0x2c3812f8a010571e, Board::Svp},                         // Virtua Racing (Europe)
    {0x0ad38a3ab1cc99ed, Board::Svp},                         // Virtua Racing (Japan)
    {0xff969ae53120cc4e, Board::Svp},                         // Virtua Racing (USA)
    {0x840e6d38f9ef3e56, Board::Ram, Extra::Ram16},           // Wayne Gretzky and the NHLPA All-Stars (prototype)
    {0x4b45801b112a641f, Board::Realtec},                     // Whac-a-Critter (USA)
    {0xe68bb4302a5450d3, Board::Many},                        // Wisdom Tree Collection
    {0x772c3c71973762ea, Board::Eeprom, Extra::Sega},         // Wonder Boy in Monster World (Europe, USA)
    {0x1582f159e1969ff0, Board::Eeprom, Extra::Sega},         // Wonder Boy V - Monster World III (Japan, Korea)
    {0x1677039ede9a4cf5, Board::Eeprom, Extra::Sega},  // Wonder Boy V - Monster World III (Japan, prototype 19910725)
    {0x7e35547d0505e83e, Board::Answers, Extra::YaSe}, // Wùkōng Wàizhuàn (China)
    {0x4a7494d8601149f4, Board::XinQi},                // Xīn Qǐgài Wángzǐ (China)
    {0x75f8003a6388814c, Board::XinQi},                // Xīn Qǐgài Wángzǐ (China, alt)
    {0x8fe0806427e12371, Board::Answers, Extra::YaSe}, // Yàsè Chuánshuō (China)
    {0xbc256272419564c4, Board::Answers, Extra::MahjongLover}, // Zhàn Qí - Chinese Battle Chess (Taiwan)
});

struct SerialMemory {
  Extra extra = Extra::None;
  std::uint32_t read = 0; // the word where its line can be read
  int read_bit = 0;
  std::uint32_t write = 0;
  int data_bit = 0;
  int clock_bit = 0;
  std::size_t size = 0; // 128 is the X24C01, which has orders of its own
};
constexpr std::array<SerialMemory, 9> kSerial = {{
    {Extra::Sega, 0x200000, 0, 0x200000, 0, 1, 128},
    {Extra::Arts, 0x200000, 7, 0x200000, 7, 6, 128},
    {Extra::Jam, 0x200000, 1, 0x200000, 0, 1, 256},
    {Extra::Tournament, 0x200000, 0, 0x200000, 0, 8, 512},
    {Extra::Quarterback, 0x200000, 0, 0x200000, 0, 8, 2048},
    {Extra::Slam, 0x200000, 0, 0x200000, 0, 8, 8192},
    {Extra::Cricket, 0x380000, 7, 0x380000, 8, 9, 1024},
    {Extra::Cricket96, 0x380000, 7, 0x380000, 8, 9, 8192},
    {Extra::Codemasters, 0x380000, 7, 0x300000, 8, 9, 2048},
}};
const SerialMemory* serial_memory(Extra extra) {
  const auto found = std::ranges::find(kSerial, extra, &SerialMemory::extra);
  return found == kSerial.end() ? nullptr : &*found;
}
constexpr std::size_t kSmallSerial = 128;

struct Answer {
  Extra extra = Extra::None;
  std::uint32_t address = 0;
  std::uint16_t value = 0;
};
constexpr auto kAnswers = std::to_array<Answer>({
    {Extra::Mahjong16, 0x400004, 0xC900},    {Extra::ElfWor, 0x400000, 0x5500},
    {Extra::ElfWor, 0x400002, 0x0F00},       {Extra::ElfWor, 0x400004, 0xC900},
    {Extra::ElfWor, 0x400006, 0x1800},       {Extra::SmartMouse, 0x400000, 0x5500},
    {Extra::SmartMouse, 0x400002, 0x0F00},   {Extra::SmartMouse, 0x400004, 0xAA00},
    {Extra::SmartMouse, 0x400006, 0xF000},   {Extra::YaSe, 0x400000, 0x6300},
    {Extra::YaSe, 0x400002, 0x9800},         {Extra::YaSe, 0x400004, 0xC900},
    {Extra::YaSe, 0x400006, 0x1800},         {Extra::Kof98, 0x480000, 0xAA00},
    {Extra::Kof98, 0x4800E0, 0xAA00},        {Extra::Kof98, 0x4824A0, 0xAA00},
    {Extra::Kof98, 0x488880, 0xAA00},        {Extra::Kof98, 0x4A8820, 0x0A00},
    {Extra::Kof98, 0x4F8820, 0x0000},        {Extra::MahjongLover, 0x400000, 0x9000},
    {Extra::MahjongLover, 0x401000, 0xD300}, {Extra::MahjongClub, 0x400000, 0x9000},
    {Extra::MahjongClub, 0x400002, 0xD300},  {Extra::SuperBubble, 0x400000, 0x5500},
    {Extra::SuperBubble, 0x400002, 0x0F00},  {Extra::SoulBlade, 0x400002, 0x9800},
    {Extra::SoulBlade, 0x400004, 0xC900},    {Extra::SoulBlade, 0x400006, 0xF000},
    {Extra::RedCliff, 0x400000, 0x5500},     {Extra::RedCliff, 0x400004, 0xAA00},
    {Extra::BugsLife, 0xA13000, 0x0028},     {Extra::BugsLife, 0xA13002, 0x0001},
    {Extra::BugsLife, 0xA1303E, 0x001F},     {Extra::Kof99, 0xA13000, 0x0000},
    {Extra::Kof99, 0xA13002, 0x0001},        {Extra::Kof99, 0xA1303E, 0x001F},
    {Extra::Pocket, 0xA13000, 0x0014},       {Extra::Pocket, 0xA13002, 0x0001},
    {Extra::Pocket, 0xA1303E, 0x001F},       {Extra::Rockman, 0xA13000, 0x000C},
    {Extra::Mario2, 0xA13000, 0x000A},       {Extra::Argentina, 0x4C6200, 0x000A},
    {Extra::Argentina, 0x4C6600, 0x0009},    {Extra::Argentina, 0x4C6A00, 0x0007},
});

constexpr std::size_t kPageBytes = 0x10000;
constexpr std::size_t kPageWords = kPageBytes / 2;
constexpr std::size_t kMegabyte = 0x100000;
constexpr std::size_t kBankPages = 8;          // 512K
constexpr std::uint32_t kRegisters = 0xA13000; // the bus' line for the cartridge's own
constexpr std::uint32_t kSwitch = 0xA130F0;

// ---- the header ----
constexpr std::size_t kHeader = 0x100;
constexpr std::size_t kSerialNumber = 0x180;
constexpr std::size_t kDevices = 0x190;
constexpr std::size_t kExtraMemory = 0x1B0;
constexpr std::size_t kRegions = 0x1F0;
constexpr std::size_t kHeaderEnd = 0x200;

std::string_view text(std::span<const std::uint8_t> image, std::size_t at, std::size_t length) {
  if (at + length > image.size()) {
    return {};
  }
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): bytes as characters
  return {reinterpret_cast<const char*>(image.data()) + at, length};
}
std::uint32_t long_word(std::span<const std::uint8_t> image, std::size_t at) {
  return static_cast<std::uint32_t>(image[at]) << 24 | static_cast<std::uint32_t>(image[at + 1]) << 16 |
         static_cast<std::uint32_t>(image[at + 2]) << 8 | image[at + 3];
}
bool is_lock_on(std::span<const std::uint8_t> image) {
  return text(image, kSerialNumber, 10) == "GM MK-1563" && image.size() >= 2 * kMegabyte;
}

// A ROM whose size isn't a power of two is mirrored part by part.
std::size_t mirror(std::size_t at, std::size_t size) {
  std::size_t base = 0;
  std::size_t bit = std::bit_floor(at);
  while (at >= size) {
    while ((at & bit) == 0) {
      bit >>= 1;
    }
    at -= bit;
    if (size > bit) {
      size -= bit;
      base += bit;
    }
    bit >>= 1;
  }
  return base + at;
}

std::uint8_t turn_round(std::uint16_t value) {
  unsigned result = 0;
  for (int bit = 0; bit < 8; ++bit) {
    result |= (static_cast<unsigned>(value) >> bit & 1U) << (7 - bit);
  }
  return static_cast<std::uint8_t>(result);
}

} // namespace

std::vector<std::uint8_t> as_in_cartridge(std::span<const std::uint8_t> file) {
  constexpr std::size_t kCopierHeader = 512;
  constexpr std::size_t kBlock = 0x4000;
  if (file.size() % kBlock == kCopierHeader) {
    const bool interleaved = file[8] == 0xAA && file[9] == 0xBB;
    file = file.subspan(kCopierHeader);
    if (interleaved) { // Super Magic Drive: of each 16K, the odd bytes come first
      std::vector<std::uint8_t> image(file.size());
      for (std::size_t block = 0; block < file.size(); block += kBlock) {
        for (std::size_t i = 0; i < kBlock / 2; ++i) {
          image[block + (2 * i) + 1] = file[block + i];
          image[block + (2 * i)] = file[block + (kBlock / 2) + i];
        }
      }
      return image;
    }
  }
  std::vector<std::uint8_t> image(file.begin(), file.end());
  if (const std::string_view name = text(image, kHeader, 4); name == "ESAG" || name == "ES G" || name == "EAGS") {
    for (std::size_t i = 0; i + 1 < image.size(); i += 2) {
      std::swap(image[i], image[i + 1]);
    }
  }
  return image;
}

Game find_game(std::span<const std::uint8_t> image) {
  constexpr std::size_t kDigits = 16;
  constexpr int kHexadecimal = 16;
  const std::string digest = sha1_hex(std::as_bytes(image));
  Game game;
  std::from_chars(digest.data(), digest.data() + kDigits, game.sha1, kHexadecimal);
  if (const auto found = std::ranges::find(kGames, game.sha1, &Game::sha1); found != kGames.end()) {
    return *found;
  }
  const std::string_view name = text(image, kHeader, 8);
  if (is_lock_on(image)) {
    game.board = Board::LockOn;
  } else if (image.size() > 4 * kMegabyte || name == "SEGA SSF" || name == "SEGA DOA") {
    game.board = Board::Banked;
  } else if (text(image, kExtraMemory, 2) == "RA" && (image[kExtraMemory + 2] & 0x40) != 0 &&
             long_word(image, kExtraMemory + 8) - long_word(image, kExtraMemory + 4) < 2) {
    game.board = Board::Eeprom;
    game.extra = Extra::Sega;
  }
  return game;
}

Header read_header(std::span<const std::uint8_t> image) {
  Header header;
  if (is_lock_on(image) && image.size() == 4 * kMegabyte) {
    image = image.subspan(2 * kMegabyte);
  }
  if (image.size() < kHeaderEnd) {
    return header;
  }
  constexpr std::size_t kTitle = 0x150;
  header.title = text(image, kTitle, 48);
  for (const char letter : text(image, kDevices, 16)) {
    if (letter > ' ' && letter <= '~') {
      header.devices.push_back(letter);
    }
  }
  // Either the letters of the regions, or one digit whose bits they are
  std::string_view regions = text(image, kRegions, 16);
  if (regions.starts_with("EUROPE")) {
    header.regions = Header::kEurope;
    return header;
  }
  regions = regions.substr(0, 3);
  const auto has = [&](char letter) { return regions.find(letter) != std::string_view::npos; };
  const bool alone = regions.substr(1) == "  " || (regions[1] == '\0' && regions[2] == '\0');
  const char digit = regions[0];
  if (has('J') || has('K')) {
    header.regions |= Header::kJapan;
  }
  if (has('U')) {
    header.regions |= Header::kAmerica;
  }
  if (has('E')) {
    header.regions |= Header::kEurope;
  }
  if (header.regions == 0 && alone) {
    const unsigned bits = digit >= '0' && digit <= '9'   ? static_cast<unsigned>(digit - '0')
                          : digit >= 'A' && digit <= 'F' ? static_cast<unsigned>(digit - 'A') + 10
                                                         : 0;
    header.regions = bits & (Header::kJapan | Header::kAmerica | Header::kEurope);
  }
  return header;
}

std::span<const std::uint8_t> locked_part(std::span<const std::uint8_t> image) {
  if (!is_lock_on(image) || image.size() < 3 * kMegabyte) {
    return {};
  }
  return image.subspan(2 * kMegabyte, image.size() >= 4 * kMegabyte ? 2 * kMegabyte : kMegabyte);
}

// ---- in and out ----
void Cartridge::insert(std::span<const std::uint8_t> image, const Game& game) {
  game_ = game;
  patch_.clear();
  ram_.clear();
  kept_.clear();
  svp_.reset();
  ram_place_ = {};
  turn_ = 0;

  std::vector<std::uint8_t> bytes(image.begin(), image.end());
  const auto as_words = [](std::span<const std::uint8_t> from, std::size_t words) {
    std::vector<std::uint16_t> result(words, std::uint16_t{0xFFFF});
    for (std::size_t i = 0; i < from.size(); ++i) {
      std::uint16_t& word = result[i / 2];
      word = static_cast<std::uint16_t>((i & 1) == 0 ? (word & 0x00FF) | from[i] << 8 : (word & 0xFF00) | from[i]);
    }
    return result;
  };
  if (game.board == Board::LockOn && bytes.size() > 2 * kMegabyte) {
    if (const std::size_t rest = bytes.size() % kMegabyte; rest != 0) {
      constexpr std::size_t kPatchWords = 0x20000;
      patch_ = as_words(std::span(bytes).last(std::min(rest, 2 * kPatchWords)), kPatchWords);
    }
    bytes.resize(2 * kMegabyte);
  } else if (game.board == Board::Quack) { // the upper half begins at 1M, and both are there four times
    std::vector<std::uint8_t> whole;
    for (int part = 0; part < 8; ++part) {
      const auto half = std::span(bytes).subspan(part < 4 ? 0 : bytes.size() / 2, bytes.size() / 2);
      whole.insert(whole.end(), half.begin(), half.end());
    }
    bytes = std::move(whole);
  } else if (const std::string_view serial = text(bytes, kSerialNumber, 11);
             serial == "GM T-172026" || serial == "GM T-172116") { // Triple Play, perhaps without the gap for its RAM
    if (bytes.size() == 3 * kMegabyte) {
      bytes.resize(4 * kMegabyte);
      std::copy_n(bytes.begin() + 2 * kMegabyte, kMegabyte, bytes.begin() + 3 * kMegabyte);
    }
    game_.board = Board::TriplePlay;
  }
  size_ = bytes.size();
  rom_ = as_words(bytes, (size_ + kPageBytes - 1) / kPageBytes * kPageWords);
  if (!bytes.empty()) {
    place_ram();
  }
  if (game.board == Board::Svp) {
    svp_ = std::make_unique<Svp>();
    svp_->insert(rom_);
  }
  if (const SerialMemory* const serial = serial_memory(game.extra)) {
    eeprom_ = devices::I2cEeprom(serial->size);
    small_eeprom_ = {};
    kept_.assign(serial->size, 0xFF);
    restore_kept();
  }
  power_on();
}

void Cartridge::add_ram(std::uint32_t first, std::uint32_t last, Lanes lanes, std::size_t size, bool always) {
  ram_place_ = {first & ~1U, last | 1U, lanes, always};
  ram_.assign(size, 0xFF);
}

void Cartridge::place_ram() {
  constexpr std::uint32_t kUsual = 0x200000;
  switch (game_.board) {
  case Board::Ram: {
    const std::uint32_t size = game_.extra == Extra::Ram64 ? 0x10000 : 0x4000;
    add_ram(kUsual, kUsual + size - 1, Lanes::Both, size);
    return;
  }
  case Board::TriplePlay:
    add_ram(kUsual, kUsual + 0xFFFF, Lanes::Lower, 0x8000, true);
    return;
  case Board::XinQi:
    add_ram(0x400000, 0x40FFFF, Lanes::Both, 0x10000, true);
    return;
  case Board::Beggar:
    add_ram(0x400000, 0x40FFFF, Lanes::Both, 0x8000, true);
    return;
  case Board::Wukong:
    add_ram(0x3C0000, 0x3C3FFF, Lanes::Both, 0x4000, true);
    return;
  case Board::Star:
    add_ram(kUsual, 0x2FFFFF, Lanes::Both, 0x8000, true);
    return;
  case Board::Eeprom:
  case Board::Pads:
  case Board::LockOn:
  case Board::Svp:
    return;
  default:
    break;
  }
  // As the header says
  std::array<std::uint8_t, kHeaderEnd> header{};
  for (std::size_t i = 0; i < kHeaderEnd; ++i) {
    const std::uint16_t word = i / 2 < rom_.size() ? rom_[i / 2] : std::uint16_t{0};
    header[i] = static_cast<std::uint8_t>((i & 1) == 0 ? word >> 8 : word);
  }
  constexpr std::uint8_t kInUse = 0xA0;
  if (text(header, kExtraMemory, 2) != "RA" || (header[kExtraMemory + 2] & kInUse) != kInUse) {
    return;
  }
  const std::uint32_t first = long_word(header, kExtraMemory + 4);
  std::uint32_t last = long_word(header, kExtraMemory + 8);
  if (first < kUsual || first >= 0x400000 || last < first || last - first < 2) {
    return;
  }
  constexpr std::uint32_t kMost = 0x10000;
  last = std::min(last, (first & ~1U) + kMost - 1);
  const Lanes lanes = (first & 1) != 0 ? Lanes::Lower : (last & 1) != 0 ? Lanes::Both : Lanes::Upper;
  const std::size_t words = (last / 2) - (first / 2) + 1;
  add_ram(first, last, lanes, lanes == Lanes::Both ? words * 2 : words);
}

void Cartridge::power_on() {
  registers_.fill(0);
  for (std::size_t i = 0; i < banks_.size(); ++i) {
    banks_[i] = static_cast<std::uint8_t>(i);
  }
  if (game_.board == Board::Mario64) {
    constexpr std::uint16_t kLastBank = 15;
    registers_[9] = registers_[10] = kLastBank;
  }
  if (game_.board == Board::Star) {
    registers_[2] = 1; // the RAM is there
  }
  ram_on_ = ram_place_.always || size_ <= ram_place_.first;
  upper_ = false;
  serial_clock_ = serial_data_ = true;
  if (svp_) {
    svp_->reset();
  }
  map();
}

void Cartridge::reset() {
  if (game_.board == Board::TwoInOne) {
    turn_ ^= 1;
  } else if (game_.board == Board::Many) {
    registers_.fill(0);
  }
  upper_ = false;
  map();
}

// ---- the ROM's pages ----
std::uint16_t Cartridge::rom_word(std::size_t byte) const {
  return rom_.empty() ? std::uint16_t{0xFFFF} : rom_[mirror(byte, rom_.size() * 2) / 2];
}

std::int32_t Cartridge::rom_page(std::size_t page) const {
  constexpr std::size_t kRomPages = 64; // to 3FFFFFh
  if (rom_.empty()) {
    return kOther;
  }
  if (ram_on_ && !ram_.empty() && page >= ram_place_.first / kPageBytes && page <= ram_place_.last / kPageBytes) {
    return kOther;
  }
  std::size_t from = page;
  switch (game_.board) {
  case Board::Banked:
    from = (static_cast<std::size_t>(banks_[page / kBankPages & 7]) * kBankPages) + (page % kBankPages);
    break;
  case Board::Many:
    from += registers_[0];
    break;
  case Board::TwoInOne:
    from = (page % 32) + (turn_ * std::size_t{32});
    break;
  case Board::LockOn:
    if (page >= 32) {
      return kOther;
    }
    break;
  case Board::Svp:
    if (page >= 32) {
      return kOther;
    }
    break;
  case Board::Eeprom:
  case Board::Pads:
    if (page == 0x20 || page >= 0x30) {
      return kOther;
    }
    break;
  case Board::Lion3:
  case Board::Stadium:
    if (page < 16) {
      return kOther;
    }
    break;
  case Board::Mario64:
  case Board::Truco:
    if (page >= 16) {
      return kOther;
    }
    break;
  case Board::Realtec:
    return kOther;
  case Board::Beggar:
    if (page < 4 && registers_[0] != 0) {
      from = page + 0x38;
    }
    break;
  case Board::Wukong:
    if (page < 32 || page >= 34 || registers_[0] != 0) {
      from = page % 32;
    }
    break;
  case Board::Star:
    if (page >= 32) {
      from = page % 32;
    } else if (registers_[0] == 0) {
      from = page % 8;
    } else if (registers_[0] == 1 && page < 20) {
      from = page + (registers_[1] * std::size_t{4});
    } else {
      return kOther;
    }
    break;
  default:
    break;
  }
  if (page >= kRomPages) {
    return kOther;
  }
  return static_cast<std::int32_t>(mirror(from * kPageBytes, rom_.size() * 2) / 2);
}

void Cartridge::map() {
  for (std::size_t page = 0; page < kPages; ++page) {
    pages_[page] = rom_page(page);
  }
}

// ---- the RAM ----
std::uint16_t Cartridge::read_ram(std::uint32_t address) const {
  const std::size_t word = (address - ram_place_.first) / 2;
  switch (ram_place_.lanes) {
  case Lanes::Lower:
    return static_cast<std::uint16_t>(0xFF00 | ram_[word % ram_.size()]);
  case Lanes::Upper:
    return static_cast<std::uint16_t>(ram_[word % ram_.size()] << 8 | 0x00FF);
  default:
    return static_cast<std::uint16_t>(ram_[word * 2 % ram_.size()] << 8 | ram_[((word * 2) + 1) % ram_.size()]);
  }
}
void Cartridge::write_ram(std::uint32_t address, std::uint16_t value, int lanes) {
  const std::size_t word = (address - ram_place_.first) / 2;
  const bool both = ram_place_.lanes == Lanes::Both;
  if ((lanes & 2) != 0 && ram_place_.lanes != Lanes::Lower) {
    ram_[(both ? word * 2 : word) % ram_.size()] = static_cast<std::uint8_t>(value >> 8);
  }
  if ((lanes & 1) != 0 && ram_place_.lanes != Lanes::Upper) {
    ram_[(both ? (word * 2) + 1 : word) % ram_.size()] = static_cast<std::uint8_t>(value);
  }
}

// ---- the bus ----
std::uint16_t Cartridge::read_other(std::uint32_t address, std::uint16_t open) {
  address &= ~1U;
  if (rom_.empty()) {
    return open;
  }
  if (in_ram(address) && !(game_.board == Board::Star && registers_[2] == 0)) {
    return read_ram(address);
  }
  if (game_.board == Board::LockOn) {
    if (address < 0x200000 || address >= 0x400000) {
      return open;
    }
    const bool locked = other_ != nullptr && other_->present();
    if (upper_ && address >= 0x300000) {
      return patch_.empty() ? open : patch_[(address >> 1) % patch_.size()];
    }
    if (!locked) {
      return rom_word(address - 0x200000);
    }
    return other_->read(upper_ ? address : address - 0x200000, open);
  }
  if (game_.board == Board::Svp) {
    return svp_->read(address);
  }
  if (const SerialMemory* const serial = serial_memory(game_.extra); serial != nullptr && address == serial->read) {
    // The console and the chip pull the same line low.
    const bool line = serial_data_ && (serial->size == kSmallSerial ? small_eeprom_.data() : eeprom_.data());
    const unsigned byte = line ? 1U << serial->read_bit : 0U;
    return static_cast<std::uint16_t>(byte << 8 | byte);
  }
  if (game_.board >= Board::Realtec) {
    return read_unlicensed(address, open);
  }
  return address < 0x400000 ? rom_word(address) : open;
}

std::uint16_t Cartridge::read_copying(std::uint32_t address) {
  constexpr std::uint16_t kNothing = 0xFFFF;
  return svp_ ? svp_->read_copying(address) : read(address, kNothing);
}

void Cartridge::write_eeprom(std::uint16_t value, int lanes) {
  const SerialMemory& serial = *serial_memory(game_.extra);
  // With both lines in one byte, it is the only one connected.
  const bool both = serial.data_bit / 8 == serial.clock_bit / 8;
  if (both || (lanes & 1 << serial.data_bit / 8) != 0) {
    serial_data_ = (value >> serial.data_bit & 1) != 0;
  }
  if (both || (lanes & 1 << serial.clock_bit / 8) != 0) {
    serial_clock_ = (value >> serial.clock_bit & 1) != 0;
  }
  if (serial.size == kSmallSerial) {
    small_eeprom_.update(serial_clock_, serial_data_);
  } else {
    eeprom_.update(serial_clock_, serial_data_);
  }
}

void Cartridge::write(std::uint32_t address, std::uint16_t value, int lanes) {
  address &= ~1U;
  if (in_ram(address) && !(game_.board == Board::Star && registers_[2] == 0)) {
    write_ram(address, value, lanes);
  } else if (game_.board == Board::LockOn) {
    if (other_ != nullptr && other_->present() && address >= 0x200000) {
      other_->write(upper_ ? address : address - 0x200000, value, lanes);
    }
  } else if (svp_) {
    svp_->write(address, value, lanes);
  } else if (const SerialMemory* const serial = serial_memory(game_.extra);
             serial != nullptr && address == serial->write) {
    write_eeprom(value, lanes);
  }
  if (game_.board >= Board::Realtec) {
    write_unlicensed(address, value);
  }
}

std::uint16_t Cartridge::read_register(std::uint32_t address, std::uint16_t open) {
  address &= ~1U;
  if (svp_ && address >= 0xA15000 && address < 0xA15010) {
    return svp_->read_register(address, open);
  }
  if (address < kRegisters || address >= kRegisters + 0x100) {
    return open;
  }
  if (game_.board == Board::LockOn && other_ != nullptr && other_->present()) {
    return other_->read_register(address, open);
  }
  if (address == kSwitch && !ram_.empty()) {
    return ram_on_ ? 1 : 0;
  }
  if (game_.board == Board::Star) {
    return static_cast<std::uint16_t>(registers_[1] << 4);
  }
  return answer(address).value_or(open);
}

void Cartridge::write_register(std::uint32_t address, std::uint16_t value, int lanes) {
  address &= ~1U;
  if (svp_ && address >= 0xA15000 && address < 0xA15010) {
    svp_->write_register(address, value);
    return;
  }
  if (address < kRegisters || address >= kRegisters + 0x100) {
    return;
  }
  if (game_.board == Board::Many) {
    if (address < kRegisters + 0x40) {
      registers_[0] = static_cast<std::uint16_t>(address & 0x3E);
      map();
    }
    return;
  }
  if (address < kSwitch || (lanes & 1) == 0) {
    return;
  }
  if (address == kSwitch) {
    if (game_.board == Board::LockOn) {
      if (other_ != nullptr && other_->present()) {
        other_->write_register(address, value, lanes);
      }
      upper_ = (value & 1) != 0;
    }
    ram_on_ = ram_place_.always || (value & 1) != 0;
  } else if (game_.board == Board::Banked) {
    banks_[address >> 1 & 7] = static_cast<std::uint8_t>(value & 0x3F);
  }
  map();
}

// ---- the boards of others ----
std::optional<std::uint16_t> Cartridge::answer(std::uint32_t address) const {
  if (game_.board != Board::Answers) {
    return std::nullopt;
  }
  const auto found = std::ranges::find_if(
      kAnswers, [&](const Answer& one) { return one.extra == game_.extra && one.address == address; });
  if (found != kAnswers.end()) {
    return found->value;
  }
  return game_.extra == Extra::Argentina && address < kRegisters ? std::optional<std::uint16_t>(0) : std::nullopt;
}

std::uint16_t Cartridge::read_unlicensed(std::uint32_t address, std::uint16_t open) {
  switch (game_.board) {
  case Board::Answers:
    return answer(address).value_or(open);
  case Board::Realtec: {
    constexpr std::uint32_t kUnit = 0x20000;
    constexpr std::uint32_t kLast = 0x7E000;
    return address < registers_[1] * 2 * kUnit ? rom_word(address + (registers_[0] * kUnit))
                                               : rom_word((address & 0x1FFF) + kLast);
  }
  case Board::Many:
    return rom_word((address & 0x3FFFFF) + (registers_[0] * kPageBytes));
  case Board::Lion2:
    return address == 0x400002 ? registers_[0] : address == 0x400006 ? registers_[1] : open;
  case Board::Lion3:
    if (address >= 0x600000 && address < 0x700000) {
      const std::size_t number = address >> 1 & 7;
      return number < 3 ? registers_[number] : std::uint16_t{0};
    }
    [[fallthrough]];
  case Board::Stadium:
    return address < 0x100000 ? rom_word((address | registers_[3] << 15) & (rom_.size() * 2 - 1)) : open;
  case Board::Squirrel:
    return address >= 0x400000 && address < 0x400008 ? registers_[0] : open;
  case Board::Mario64:
    return read_mario64(address);
  case Board::Truco:
    return registers_[0];
  case Board::Tekken:
    return address >= 0x400000 && (address >> 1 & 7) == 1 && registers_[0] != 0
               ? static_cast<std::uint16_t>((registers_[0] - 1) << 8)
               : open;
  default:
    return address < 0x400000 && game_.board != Board::Star ? rom_word(address) : open;
  }
}

void Cartridge::write_unlicensed(std::uint32_t address, std::uint16_t value) {
  switch (game_.board) {
  case Board::Realtec:
    if (address == 0x400000) {
      registers_[0] = static_cast<std::uint16_t>((registers_[0] & 7) | (value >> 9 & 7) << 3);
    } else if (address == 0x402000) {
      registers_[0] = 0;
      registers_[1] = value >> 8 & 0x1F;
    } else if (address == 0x404000) {
      registers_[0] = static_cast<std::uint16_t>((registers_[0] & 0xF8) | (value >> 8 & 3));
    }
    break;
  case Board::Lion2:
    if (address == 0x400000) {
      registers_[0] = value;
    } else if (address == 0x400004) {
      registers_[1] = value;
    }
    break;
  case Board::Lion3:
    write_lion3(address, value);
    break;
  case Board::Stadium:
    if (address >= 0x700000 && address < 0x800000) {
      registers_[3] = value & 0x7F;
    }
    break;
  case Board::Squirrel:
    if (address >= 0x400000 && address < 0x400008) {
      registers_[0] = value;
    }
    break;
  case Board::Mario64:
    write_mario64(address, value);
    break;
  case Board::Truco:
    if (address >= 0x100000) {
      const std::uint32_t low = address & 0xF;
      registers_[0] = low == 0 ? 0 : low == 8 ? 0x5000 : low == 0xC ? 0xA000 : registers_[0];
    }
    break;
  case Board::Tekken:
    if (const std::uint32_t number = address >> 1 & 7; address >= 0x400000 && number == 0) {
      registers_[0] = 0;
    } else if (address >= 0x400000 && number >= 2 && number < 6 && (value & 0x100) != 0) {
      registers_[0] = static_cast<std::uint16_t>(registers_[0] | 1U << (number - 2));
    }
    break;
  case Board::Beggar:
    if ((address & 0xFFFF00) == 0x0E00) {
      registers_[0] = value >> 7 & 1;
      map();
    }
    break;
  case Board::Wukong:
    if (address < 0x100000) {
      registers_[0] = value >> 7 & 1;
      map();
    }
    break;
  case Board::Star:
    write_star(address, value);
    break;
  default:
    break;
  }
}

void Cartridge::write_lion3(std::uint32_t address, std::uint16_t value) {
  if (address >= 0x700000 && address < 0x800000) {
    registers_[3] = value & 0xFF;
  }
  if (address < 0x600000 || address >= 0x700000) {
    return;
  }
  if (const std::size_t number = address >> 1 & 7; number < 2) {
    registers_[number] = value & 0xFF;
  }
  const std::uint16_t from = registers_[0];
  switch (registers_[1] & 3) {
  case 0:
    registers_[2] = static_cast<std::uint16_t>(from << 1);
    break;
  case 1:
    registers_[2] = from >> 1;
    break;
  case 2:
    registers_[2] = static_cast<std::uint16_t>(from >> 4 | (from & 0x0F) << 4);
    break;
  default:
    registers_[2] = turn_round(from);
    break;
  }
}

// Its registers here: the ROM's mode, its bank, whether the RAM is on, and the lock.
void Cartridge::write_star(std::uint32_t address, std::uint16_t value) {
  if (address >= kPageBytes || registers_[3] != 0) {
    return;
  }
  switch (address & 0xF00) {
  case 0xD00:
    registers_[2] = value >> 7 & 1;
    break;
  case 0xE00:
    registers_[0] = (value & 0x20) != 0 ? 2 : (value & 0x40) != 0 ? 1 : 0;
    registers_[3] = (value & 0x80) == 0 ? 1 : 0;
    break;
  case 0xF00:
    registers_[1] = value >> 4 & 7;
    registers_[0] = 1;
    break;
  default:
    return;
  }
  map();
}

// Its registers here: six of data, three of control, and the two banks.
std::uint16_t Cartridge::read_mario64(std::uint32_t address) {
  const std::uint32_t area = address >> 16;
  const std::uint32_t number = address >> 1 & 7;
  switch (area) {
  case 0x60:
  case 0x61:
    return rom_word((registers_[area == 0x60 ? 9 : 10] * kPageBytes) + (address & 0xFFFF));
  case 0x62:
  case 0x63:
    return (address & 0x1000) != 0 ? 0x0000 : 0xFFFF;
  case 0x64:
  case 0x65:
    return 0;
  case 0x66:
    return static_cast<std::uint16_t>(number < 6 ? registers_[number / 2] + (number & 1) : registers_[2] + number - 4);
  case 0x67: {
    const std::uint16_t fifth = registers_[4];
    const std::uint16_t control = registers_[8];
    const auto data = static_cast<std::uint16_t>((registers_[7] & 0x80) == 0 ? 0
                                                 : (control & 0x40) != 0     ? fifth & registers_[5]
                                                                             : fifth ^ 0xFF);
    if ((number & 1) != 0) {
      return data & 0x7F;
    }
    if ((control & 0x80) != 0) {
      if ((control & 0x20) != 0) {
        registers_[2] = static_cast<std::uint16_t>(registers_[5] << 2 & 0xFC);
      } else {
        registers_[0] = static_cast<std::uint16_t>(((fifth << 1) ^ registers_[3]) & 0xFE);
      }
    }
    return data;
  }
  default:
    return 0xFFFF;
  }
}

void Cartridge::write_mario64(std::uint32_t address, std::uint16_t value) {
  const bool odd = (address & 2) != 0;
  switch (address >> 16) {
  case 0x60:
    if (!odd) {
      registers_[6] = value;
      break;
    }
    switch (registers_[6] & 7) {
    case 0:
      registers_[0] = static_cast<std::uint16_t>((registers_[0] ^ registers_[3] ^ value) & 0xFE);
      break;
    case 1:
      registers_[1] = value & 0xFE;
      break;
    case 7:
      registers_[10] = static_cast<std::uint16_t>(8 + (value >> 2 & 7));
      break;
    default:
      break;
    }
    registers_[3] = value;
    break;
  case 0x61:
    if (odd) {
      registers_[7] = value;
    }
    break;
  case 0x64:
    registers_[odd ? 5 : 4] = value;
    break;
  case 0x67:
    if (!odd) {
      registers_[8] = value;
      if ((registers_[7] & 0x80) != 0) {
        registers_[9] = static_cast<std::uint16_t>(8 + (value >> 2 & 7));
      }
    }
    break;
  default:
    break;
  }
}

// ---- what outlives the power ----
std::span<std::uint8_t> Cartridge::kept() { return kept_.empty() ? std::span(ram_) : std::span(kept_); }

void Cartridge::store_kept() {
  if (kept_.size() == kSmallSerial) {
    std::ranges::copy(small_eeprom_.contents(), kept_.begin());
  } else if (!kept_.empty()) {
    std::ranges::copy(eeprom_.contents(), kept_.begin());
  }
}
void Cartridge::restore_kept() {
  if (kept_.size() == kSmallSerial) {
    std::ranges::copy(kept_, small_eeprom_.contents().begin());
  } else if (!kept_.empty()) {
    eeprom_.set_contents(kept_);
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("megadrive_cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("kept", std::span(kept_));
    archive.sync("ram_on", ram_on_);
    archive.sync("upper", upper_);
    archive.sync_array("banks", std::span(banks_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("turn", turn_);
    archive.sync("serial_clock", serial_clock_);
    archive.sync("serial_data", serial_data_);
    if (kept_.size() == kSmallSerial) {
      small_eeprom_.sync_state(archive);
    } else if (!kept_.empty()) {
      eeprom_.sync_state(archive);
    }
    if (svp_) {
      svp_->sync_state(archive);
    }
  });
  if (archive.is_reading()) {
    turn_ &= 1;
    registers_[9] &= 0x0F;
    registers_[10] &= 0x0F;
    map();
  }
}

} // namespace vitrine::cores::megadrive
