// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Transam Triton (Transam Components with the magazine Electronics Today International, London, 1978): an 8080A kit
// with a monitor and BASIC in EPROMs, sold in "levels" by what those held.
//
//   &0000  EPROMs, 4K: the monitor's first, two that may be the user's, the monitor's second
//   &1000  the picture's RAM, 1K
//   &1400  RAM, 3K
//   &2000  8K RAM cards, up to five
//   &C000  8K EPROM card: the TRAP assembler (levels 5.2 and 7.2)
//   &E000  8K EPROM card: the 8K BASIC (level 7.2)
//
// The connections are documented by MAME's driver (src/mame/transam/triton.cpp, BSD-3-Clause, Nigel Barnes), whose
// cassette doesn't work yet. See docs/triton.md.

#include "cores/triton/triton.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/triton/keyboard.h"
#include "cores/triton/tape_port.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/kr2376/kr2376.h"
#include "devices/printer/serial_printer/serial_printer.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/sff96364/sff96364.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// The video controller's crystal is 1.008 MHz: 64 of its cycles a line, 312 lines.
constexpr std::int64_t kVideoClockHz = 1'008'000;
constexpr int kLines = 312;
constexpr std::int64_t kFieldClocks = 64 * kLines;
constexpr int frame_states(int clock_hz) {
  return static_cast<int>((kFieldClocks * clock_hz + kVideoClockHz / 2) / kVideoClockHz);
}

constexpr int kColumns = devices::Sff96364::kColumns;
constexpr int kRows = devices::Sff96364::kRows;
constexpr int kRowLines = devices::Sff96364::kRowLines;
constexpr int kCharacterLines = 8;
constexpr int kDots = 8;
// What a television shows round it. The text takes about 43 of a line's 52 visible microseconds.
constexpr int kVisibleWidth = 624;
constexpr int kVisibleLines = 288;
constexpr int kLeftBorder = (kVisibleWidth - kColumns * kDots) / 2;
constexpr int kTopBorder = (kVisibleLines - kRows * kRowLines) / 2;
constexpr int kVirtualWidth = 384;
constexpr int kFirstPictureLine = (kLines - kRows * kRowLines) / 2;

constexpr std::size_t kEpromSize = 0x400;
constexpr std::size_t kCardSize = 0x2000;
constexpr std::uint16_t kPictureBase = 0x1000;
constexpr std::uint16_t kRamBase = 0x1400;
constexpr std::uint16_t kCardBase = 0x2000;
constexpr std::uint16_t kEpromCards = 0xC000;

constexpr int kToneHz = 800; // the panel's buzzer

// Lines beyond the encoder's eight hold what isn't a key of its own.
constexpr std::size_t kOtherKeys = 8;
constexpr std::uint32_t kShiftKey = 0x01;
constexpr std::uint32_t kControlKey = 0x02;
constexpr std::uint32_t kShiftLock = 0x04;
constexpr std::uint32_t kClearScreen = 0x08;
constexpr std::uint32_t kInitialise = 0x10;
constexpr std::uint32_t kMenu = 0x20;
constexpr std::uint32_t kPause = 0x40;

struct Rom {
  const char* firmware;
  const char* label;
  const char* sha1;
  std::size_t size;
};
constexpr Rom kMonitor41{"triton.monitor41", "Triton monitor 4.1", "0e92fa1c0a1327dd77b6f9403a5f34aa8b464e9b", 0x400};
constexpr Rom kBasic41a{"triton.basic41a", "Triton BASIC 4.1, first half", "bcd2705be359eb727f00ae54562afd75028ee34f",
                        0x400};
constexpr Rom kBasic41b{"triton.basic41b", "Triton BASIC 4.1, second half", "a49bf12a1f11d9c04ef30b4ca0278782e93bd95c",
                        0x400};
constexpr Rom kHumbug51a{"triton.humbug51a", "Triton Humbug 5.1, first half",
                         "b2e4dc177676c528c5f11518e0d0d4b40385be25", 0x400};
constexpr Rom kHumbug51b{"triton.humbug51b", "Triton Humbug 5.1, second half",
                         "c672ce87944a91f481c66202b7f1109348c3c6d1", 0x400};
constexpr Rom kBasic51a{"triton.basic51a", "Triton BASIC 5.1, first half", "1467e35aa8e4d5c7e73a7b5bc0d1ef06ef1e0b4b",
                        0x400};
constexpr Rom kBasic51b{"triton.basic51b", "Triton BASIC 5.1, second half", "a7aa5b900f33a4e7e973ccf4fc07cc7b02dbd336",
                        0x400};
constexpr Rom kHumbug52a{"triton.humbug52a", "Triton Humbug 5.2, first half",
                         "ad0561c51b20684e49b180fb5d2535e2cf0e05e7", 0x400};
constexpr Rom kHumbug52b{"triton.humbug52b", "Triton Humbug 5.2, second half",
                         "37f5c09e43f84227e6b4b76e02ba95721dcbf2f1", 0x400};
constexpr Rom kMonitor72a{"triton.monitor72a", "Triton monitor 7.2, first half",
                          "40fd2d435879dbb4931eec1c091c8c7531a1a96f", 0x400};
constexpr Rom kMonitor72b{"triton.monitor72b", "Triton monitor 7.2, second half",
                          "bfc9c68dc8e86503c5ecacd454b633f95b407727", 0x400};
constexpr std::array<Rom, 8> kTrap = {{
    {"triton.trap21a", "Triton TRAP 2.1, part 1", "6b7a5b9f75432c012f1cc37ad3fe82d92adcd1e7", 0x400},
    {"triton.trap21b", "Triton TRAP 2.1, part 2", "e89b087630bf1deb4542a2ab6d697047430bd8a1", 0x400},
    {"triton.trap21c", "Triton TRAP 2.1, part 3", "95dac006c1e22bb9e820d9aee9b0ab0fdc745045", 0x400},
    {"triton.trap21d", "Triton TRAP 2.1, part 4", "9ad965f17589490753fb81e7781dc1bf4c82663d", 0x400},
    {"triton.trap21e", "Triton TRAP 2.1, part 5", "e4cbd7b852ecd4fe46557efa0b3b2db24f83d5a1", 0x400},
    {"triton.trap21f", "Triton TRAP 2.1, part 6", "4218328b697d52a5b85cf3c0280e0e097af3bf44", 0x400},
    {"triton.trap21g", "Triton TRAP 2.1, part 7", "17e01b3a9b0a358cc483952d25a92823ced15698", 0x400},
    {"triton.trap21h", "Triton TRAP 2.1, part 8", "fdae9a762d10be5a69e0c5f889ffc86d370b2ae4", 0x400},
}};
constexpr std::array<Rom, 8> kBasic72 = {{
    {"triton.basic72a", "Triton BASIC 7.2, part 1", "f56ad2af91f25b86737f70c25e08d3aa358eb009", 0x400},
    {"triton.basic72b", "Triton BASIC 7.2, part 2", "103cbf0a9f8706cf6a8e0e759bab587636a4fff6", 0x400},
    {"triton.basic72c", "Triton BASIC 7.2, part 3", "6cb76813a3604c4fcc689fdf861b9e1de361f3fa", 0x400},
    {"triton.basic72d", "Triton BASIC 7.2, part 4", "da0b185707fe30596b25a560709a1eeb535070ed", 0x400},
    {"triton.basic72e", "Triton BASIC 7.2, part 5", "5d1758a4cf6741e1e5ef6f655f21a4704ac72125", 0x400},
    {"triton.basic72f", "Triton BASIC 7.2, part 6", "146ff347d893d4aba4148fc2ce88bbe08abab479", 0x400},
    {"triton.basic72g", "Triton BASIC 7.2, part 7", "dde0d26713b3a346c8bbcff9c40e2c1d448fb8d5", 0x400},
    {"triton.basic72h", "Triton BASIC 7.2, part 8", "7f18375147eb18f90b15606cd9b1578fd3fb3e76", 0x400},
}};
constexpr Rom kControlProm{"triton.vducontrol", "Triton VDU control PROM", "3db409fe7e3e9fc350acd5500594965c5f2bb5be",
                           0x100};
constexpr Rom kCharacters{"triton.characters", "Triton character generator (RO-3-2513)",
                          "b18aae0a2d4f92f5a7e22640719bbc4652f3f4ee", 0x200};
constexpr Rom kGraphics{"triton.graphics", "Triton graphics PROM", "b6ec6543acacab544e8568f700a1b581025897a1", 0x200};
constexpr Rom kLowerCase{"triton.lowercase", "Triton lower case PROM", "7d5a907f97df1f7f7379df3eedbd36c5c071abd1",
                         0x200};

struct Level {
  const char* id;
  const char* name;
  int clock_hz;
  std::array<const Rom*, 4> eproms; // from &0000; null for an empty socket
  bool trap;
  bool large_basic;
};
constexpr int kSlowClockHz = 800'000;   // 7.2 MHz by 9
constexpr int kFastClockHz = 2'000'000; // 18 MHz by 9
constexpr std::array<Level, 4> kLevels = {{
    {"l4.1", "Triton L4.1", kSlowClockHz, {&kMonitor41, &kBasic41a, &kBasic41b, nullptr}, false, false},
    {"l5.1", "Triton L5.1", kSlowClockHz, {&kHumbug51a, &kBasic51a, &kBasic51b, &kHumbug51b}, false, false},
    {"l5.2", "Triton L5.2", kFastClockHz, {&kHumbug52a, &kBasic51a, &kBasic51b, &kHumbug52b}, true, false},
    {"l7.2", "Triton L7.2", kFastClockHz, {&kMonitor72a, nullptr, nullptr, &kMonitor72b}, true, true},
}};

const Level& level_of(std::string_view id) {
  const auto found = std::ranges::find_if(kLevels, [&](const Level& level) { return id == level.id; });
  return found != kLevels.end() ? *found : kLevels.back();
}

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const Rom& rom) {
  auto data = params.firmware ? params.firmware(rom.firmware) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error(std::string("The Transam Triton needs its firmware (") + rom.firmware +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<devices::TapeBlock> no_tape_format(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("not a tape recording: the Triton takes WAV and CSW files");
}

class Triton;

struct Link {
  Triton* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Triton final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Triton(const CoreCreateParams& params)
      : Triton(params, level_of(params.sync_settings.get_string("model"))) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.clear_printed();
    keyboard_.sample(input);
    cassette_.sample(input);
    sample_keys();
    next_row_ = 0;
    while (frame_cycle_ < frame_cycles_) {
      constexpr int kIdleStates = 64;
      const bool halted = reset_held_ || (keyboard_.line(kOtherKeys) & kPause) != 0;
      advance_clock(halted ? kIdleStates : static_cast<int>(cpu_.step()));
      update_tone();
      if (cassette_.light_on()) {
        tape_port_.advance(clock_); // the tape's edges are seen, or made, when they come
      }
      draw_rows(frame_cycle_);
    }
    draw_rows(frame_cycles_);
    video_.end_field();
    tape_port_.advance(clock_);
    printer_.advance(clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleWidth, kVisibleLines, kVisibleWidth, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    tone_.set_volume(static_cast<int>(settings.get_int("volume")));
    make_characters(settings.get_string("characters") == "lowercase");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("triton", 1, [&] {
      archive.sync_array("picture", std::span(picture_));
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("card_ram", std::span(card_ram_));
      archive.sync("character", character_);
      archive.sync("strobe", strobe_);
      archive.sync("shift_locked", shift_locked_);
      archive.sync("lock_held", lock_held_);
      archive.sync("tone_on", tone_on_);
      archive.sync("tone_level", tone_level_);
      archive.sync("next_tone_edge", next_tone_edge_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      encoder_.sync_state(archive);
      tape_port_.sync_state(archive);
      cassette_.sync_state(archive);
      printer_.sync_state(archive);
      tone_.sync_state(archive);
      for (ImageSlot& socket : sockets_) {
        socket.sync_state(archive);
      }
    });
  }

private:
  Triton(const CoreCreateParams& params, const Level& level)
      : MachineBase("Transam Triton", level.clock_hz, frame_states(level.clock_hz)), link_{this}, cpu_(link_),
        keyboard_(controller_, triton::keyboard_rows()), cassette_({}, no_tape_format, clock_, level.clock_hz),
        tape_port_(cassette_, level.clock_hz), printer_(static_cast<std::uint32_t>(level.clock_hz), kPrinterBaud),
        card_ram_(static_cast<std::size_t>(std::stoi(std::string(params.sync_settings.get_string("ram_cards")))) *
                  kCardSize),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params, level);
    make_sockets();
    cassette_.add_buttons(controller_);
    add_power_buttons();
    for (ImageSlot& socket : sockets_) {
      bay_.attach(socket);
    }
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    if (!card_ram_.empty()) {
      add_domain(card_domain_);
    }
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  void load_firmware(const CoreCreateParams& params, const Level& level) {
    roms_.fill(0xFF);
    const auto place = [&](const Rom& rom, std::size_t at) {
      const auto data = firmware_data(params, rom);
      std::copy(data.begin(), data.end(), roms_.begin() + static_cast<std::ptrdiff_t>(at));
    };
    for (std::size_t index = 0; index < level.eproms.size(); ++index) {
      if (level.eproms[index] != nullptr) {
        place(*level.eproms[index], index * kEpromSize);
      }
    }
    for (std::size_t index = 0; index < kTrap.size(); ++index) {
      if (level.trap) {
        place(kTrap[index], kLowRoms + index * kEpromSize);
      }
      if (level.large_basic) {
        place(kBasic72[index], kLowRoms + kCardSize + index * kEpromSize);
      }
    }
    built_in_ = roms_;
    control_prom_ = firmware_data(params, kControlProm);
    letters_ = firmware_data(params, kCharacters);
    graphics_ = firmware_data(params, kGraphics);
    lower_case_ = firmware_data(params, kLowerCase);
  }

  // The second and third EPROM sockets are the user's: what is put in one hides what the machine came with.
  void make_sockets() {
    constexpr int kSockets = 2;
    sockets_.reserve(kSockets);
    for (int index = 1; index <= kSockets; ++index) {
      const auto check = [](std::span<const std::uint8_t> image, const std::string& /*name*/) {
        if (image.empty() || image.size() > kEpromSize) {
          throw std::runtime_error("not a Triton EPROM: they hold up to 1K");
        }
      };
      const auto apply = [this, index](std::span<const std::uint8_t> image, const std::string& /*name*/,
                                       bool restored) {
        const auto at = static_cast<std::ptrdiff_t>(index) * static_cast<std::ptrdiff_t>(kEpromSize);
        std::copy_n(built_in_.begin() + at, kEpromSize, roms_.begin() + at);
        std::copy(image.begin(), image.end(), roms_.begin() + at);
        if (!restored) {
          power_on();
        }
      };
      const std::string number = std::to_string(index);
      sockets_.emplace_back(MediaSlot{"rom" + number, "User EPROM " + number, {"bin", "rom"}, false}, check, apply);
    }
  }

  // Codes 0-31 and 96-127 come from a PROM of graphics, or its alternative with small letters; the rest from the
  // character generator. The PROMs' data lines are wired in an order of their own.
  void make_characters(bool lower_case) {
    constexpr std::size_t kThird = 0x100; // 32 characters
    const auto& prom = lower_case ? lower_case_ : graphics_;
    for (std::size_t index = 0; index < kThird; ++index) {
      shapes_[index] = in_order(prom[index]);
      shapes_[kThird + index] = letters_[kThird + index];
      shapes_[2 * kThird + index] = letters_[index];
      shapes_[3 * kThird + index] = in_order(prom[kThird + index]);
    }
  }
  static std::uint8_t in_order(std::uint8_t value) {
    constexpr std::array<int, 8> kLinesFromTop = {4, 3, 5, 2, 6, 1, 7, 0};
    int out = 0;
    for (const int line : kLinesFromTop) {
      out = (out << 1) | (value >> line & 1);
    }
    return static_cast<std::uint8_t>(out);
  }

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(card_ram_, std::uint8_t{0});
    video_.power_on();
    printer_.power_on();
    shift_locked_ = false;
    lock_held_ = false;
    reset_line();
  }
  void reset_line() override {
    cpu_.reset();
    encoder_.reset();
    tape_port_.reset();
    cassette_.motor(false);
    character_ = 0;
    strobe_ = false;
    tone_on_ = false;
    set_tone(false);
  }

  // ---- memory ----
  [[nodiscard]] const std::uint8_t* memory_at(std::uint16_t address) const {
    if (address < kPictureBase) {
      return &roms_[address];
    }
    if (address < kRamBase) {
      return &picture_[address - kPictureBase];
    }
    if (address < kCardBase) {
      return &ram_[address - kRamBase];
    }
    if (address >= kEpromCards) {
      return &roms_[kLowRoms + (address - kEpromCards)];
    }
    const auto offset = static_cast<std::size_t>(address - kCardBase);
    return offset < card_ram_.size() ? &card_ram_[offset] : nullptr;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const std::uint8_t* memory = memory_at(address);
    return memory != nullptr ? *memory : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kPictureBase || address >= kEpromCards) {
      return;
    }
    if (const std::uint8_t* memory = memory_at(address)) {
      *const_cast<std::uint8_t*>(memory) = value;
    }
  }

  // ---- the ports ----
  std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0:
      polled_ = true;
      return static_cast<std::uint8_t>(encoder_.code() | (encoder_.strobe(clock_) ? 0x80 : 0));
    case 1:
      tape_port_.advance(clock_);
      return tape_port_.status();
    case 4:
      tape_port_.advance(clock_);
      return tape_port_.receive();
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    constexpr std::uint8_t kTopBit = 0x80;
    constexpr std::uint8_t kTone = 0x40;
    switch (port) {
    case 2:
      tape_port_.advance(clock_);
      tape_port_.transmit(value);
      break;
    case 5:
      write_video(value);
      break;
    case 6:
      printer_.line(clock_, (value & kTopBit) == 0);
      break;
    case 7:
      tape_port_.advance(clock_);
      cassette_.motor((value & kTopBit) != 0);
      if (((value & kTone) != 0) != tone_on_) {
        tone_on_ = !tone_on_;
        next_tone_edge_ = clock_;
        if (!tone_on_) {
          set_tone(false);
        }
      }
      break;
    default:
      break; // port 3 lights eight lamps on the board
    }
  }

  // A character goes to a latch, then again with the top bit set as the strobe. A PROM makes the controller's command
  // from it.
  void write_video(std::uint8_t value) {
    constexpr std::uint8_t kStrobe = 0x80;
    constexpr std::uint8_t kWrite = 0x08;
    const auto character = static_cast<std::uint8_t>(value & 0x7F);
    if ((value & kStrobe) == 0) {
      character_ = character;
      strobe_ = false;
      return;
    }
    if (!strobe_) {
      const std::uint8_t command = control_prom_[character];
      video_.strobe(static_cast<devices::Sff96364::Command>(command & 7), (command & kWrite) != 0, character_);
    }
    strobe_ = true;
  }

  // ---- the keyboard and the panel ----
  void sample_keys() {
    const std::uint32_t others = keyboard_.line(kOtherKeys);
    const bool lock = (others & kShiftLock) != 0;
    if (lock && !lock_held_) {
      shift_locked_ = !shift_locked_;
    }
    lock_held_ = lock;
    std::array<std::uint32_t, devices::Kr2376::kLines> lines{};
    for (std::size_t index = 0; index < lines.size(); ++index) {
      lines[index] = keyboard_.line(index);
    }
    const std::int64_t gap = clock_hz_ / 1000;
    encoder_.scan(lines, shift_locked_ || (others & kShiftKey) != 0, (others & kControlKey) != 0, clock_, gap);

    // Three of the panel's buttons interrupt, each with an RST of its own.
    constexpr std::uint8_t kFirstRestart = 0xCF;
    constexpr std::uint8_t kSecondRestart = 0xD7;
    constexpr std::uint8_t kThirdRestart = 0xDF;
    if ((others & kClearScreen) != 0) {
      cpu_.set_interrupt(true, kFirstRestart);
    } else if ((others & kInitialise) != 0) {
      cpu_.set_interrupt(true, kSecondRestart);
    } else {
      cpu_.set_interrupt((others & kMenu) != 0, kThirdRestart);
    }
  }

  // ---- the buzzer ----
  void set_tone(bool level) {
    tone_level_ = level;
    tone_.set_level(synth_, sound_time(), level);
  }
  void update_tone() {
    while (tone_on_ && clock_ >= next_tone_edge_) {
      set_tone(!tone_level_);
      next_tone_edge_ += clock_hz_ / (2 * kToneHz);
    }
  }

  // ---- the picture ----
  // Draws each row of characters as the beam gets to its first line.
  void draw_rows(int states) {
    while (next_row_ < kRows) {
      const int line = kFirstPictureLine + next_row_ * kRowLines;
      if (static_cast<std::int64_t>(states) * kLines < static_cast<std::int64_t>(line) * frame_cycles_) {
        return;
      }
      draw_row(next_row_);
      ++next_row_;
    }
  }
  void draw_row(int row) {
    constexpr int kCursorLine = 7;
    for (int line = 0; line < kRowLines; ++line) {
      std::uint32_t* out = framebuffer_.data() +
                           static_cast<std::ptrdiff_t>(kTopBorder + row * kRowLines + line) * kVisibleWidth +
                           kLeftBorder;
      for (int column = 0; column < kColumns; ++column) {
        const std::size_t character = picture_[video_.address(row, column)] & 0x7F;
        // The four lines below a character show its first again, which is blank in letters and joins graphics up.
        const std::size_t shape_line = line < kCharacterLines ? static_cast<std::size_t>(line) : 0;
        std::uint8_t dots = shapes_[character * kCharacterLines + shape_line];
        if (video_.cursor_at(row, column)) {
          dots = line == kCursorLine ? 0xFF : 0;
        }
        for (int dot = 0; dot < kDots; ++dot) {
          *out++ = (dots << dot & 0x80) != 0 ? kWhite : kBlack;
        }
      }
    }
  }

  // ---- emu::OnScreenKeyboard and emu::Printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"triton"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printer_.printed(); }

  static constexpr std::uint32_t kBlack = 0xFF000000u;
  static constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
  static constexpr std::size_t kLowRoms = 0x1000;
  static constexpr std::uint32_t kPrinterBaud = 110; // the monitor's own timing

  using Roms = std::array<std::uint8_t, kLowRoms + 2 * kCardSize>;

  Link link_;
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  devices::Kr2376 encoder_{devices::Kr2376::Variant::Twelve};
  Cassette cassette_;
  triton::TapePort tape_port_;
  devices::SerialPrinter printer_;
  devices::OneBitBeeper tone_{"tone"};
  std::vector<ImageSlot> sockets_;
  SlotBay bay_;

  std::array<std::uint8_t, devices::Sff96364::kPage> picture_{};
  devices::Sff96364 video_{picture_};
  std::array<std::uint8_t, kCardBase - kRamBase> ram_{};
  std::vector<std::uint8_t> card_ram_;
  Roms roms_{};
  Roms built_in_{}; // without the user's EPROMs
  std::vector<std::uint8_t> control_prom_;
  std::vector<std::uint8_t> letters_;
  std::vector<std::uint8_t> graphics_;
  std::vector<std::uint8_t> lower_case_;
  std::array<std::uint8_t, 0x400> shapes_{};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleWidth) * kVisibleLines, kBlack);
  int next_row_ = 0;

  std::uint8_t character_ = 0;
  bool strobe_ = false;
  bool shift_locked_ = false;
  bool lock_held_ = false;
  bool tone_on_ = false;
  bool tone_level_ = false;
  std::int64_t next_tone_edge_ = 0;

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain card_domain_{"RAM cards", std::span(card_ram_)};
  ByteSpanDomain picture_domain_{"Video RAM", std::span(picture_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(roms_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (address >= kPictureBase && address < kEpromCards) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kPictureBase && address < kEpromCards) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

class TritonFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"triton",
                                "",
                                "Transam Triton",
                                "Transam Triton",
                                "Vitrine contributors",
                                "The British kit computer of Electronics Today International: an 8080 with a monitor, "
                                "BASIC and an assembler in EPROMs.",
                                "Transam",
                                1978};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr const char* kVideo = "Thomson SF.F96364, 64x16 characters and block graphics";
    static constexpr const char* kSound = "800 Hz buzzer";
    static constexpr const char* kMedia = "EPROM sockets, cassette";
    static constexpr emu::ModelParts kParts[] = {
        {"l4.1", "Intel 8080A, 0.8 MHz", kVideo, kSound, "4K to 44K", kMedia},
        {"l5.1", "Intel 8080A, 0.8 MHz", kVideo, kSound, "4K to 44K", kMedia},
        {"l5.2", "Intel 8080A, 2 MHz", kVideo, kSound, "4K to 44K", kMedia},
        {"l7.2", "Intel 8080A, 2 MHz", kVideo, kSound, "4K to 44K", kMedia},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Level& level : kLevels) {
        models.push_back({level.id, level.name});
      }
      schema.add_enum("model", "Model",
                      "The level: the ROMs. 5.2 and 7.2 are of the faster machine and have the TRAP assembler; 7.2 has "
                      "an 8K BASIC.",
                      kLevels.back().id, std::move(models));
      schema.add_enum("ram_cards", "RAM cards", "8K each, from &2000, beside the board's own 3K.", "5",
                      {{"0", "None"}, {"1", "8K"}, {"2", "16K"}, {"3", "24K"}, {"4", "32K"}, {"5", "40K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Buzzer volume", "The board's 800 Hz buzzer.", 60, 0, 100);
      schema.add_enum("characters", "Second character PROM",
                      "What codes 0 to 31 and 96 to 127 show: the PROM of graphics, or its alternative.", "graphics",
                      {{"graphics", "Graphics"}, {"lowercase", "Lower case"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const Rom& rom, bool required) {
        const bool listed = std::ranges::any_of(
            list, [&](const FirmwareRequirement& requirement) { return requirement.id == rom.firmware; });
        if (!listed) {
          list.push_back({rom.firmware, rom.label, required, {{rom.sha1, rom.size, rom.label}}});
        }
      };
      add(kControlProm, true);
      add(kCharacters, true);
      add(kGraphics, true);
      add(kLowerCase, true);
      for (const Rom* rom : kLevels.back().eproms) {
        if (rom != nullptr) {
          add(*rom, true);
        }
      }
      for (std::size_t index = 0; index < kTrap.size(); ++index) {
        add(kTrap[index], true);
        add(kBasic72[index], true);
      }
      for (const Level& level : kLevels) {
        for (const Rom* rom : level.eproms) {
          if (rom != nullptr) {
            add(*rom, false);
          }
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(triton::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Triton>(params);
  }
};

} // namespace

const emu::CoreFactory& triton_factory() {
  static const TritonFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
