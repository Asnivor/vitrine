// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Agat (Агат), the Soviet Union's first mass-produced personal computer: a 6502 at 1 MHz in a machine that takes
// after the Apple II, with slots and soft switches, but has its own memory maps, colours and Russian characters. The
// Agat-7 of 1984 has 32K and gets the rest on cards. The Agat-9 of 1986 maps 128K and more through eight 8K windows
// and can turn into an Apple II.
//
// The hardware is described by the Agat-9's technical description and the disk controllers' manuals (agatcomp.ru) and
// by MAME's driver (src/mame/ussr/agat.cpp, BSD-3-Clause, Sergey Svishchev). See docs/agat.md.

#include "cores/agat/agat.h"

#include "cores/agat/disks.h"
#include "cores/agat/keyboard.h"
#include "cores/agat/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using agat::kLineDots;
using agat::kLines;
using agat::kPictureLines;

// The CPU's 1.0214 MHz comes from a 14.3 MHz crystal and the picture's 10.5 MHz from another. The machine counts in a
// clock that both divide.
constexpr int kDotClocks = 143;
constexpr int kCpuClocks = 1470;
constexpr int kClockHz = 10'500'000 * kDotClocks;
constexpr int kLineClocks = kLineDots * kDotClocks;
constexpr int kFrameClocks = kLineClocks * kLines;

constexpr const char* kModel7 = "agat7";
constexpr const char* kModel9 = "agat9";

constexpr std::size_t kPageSize = 0x1000;
constexpr std::size_t kPages = 16;
constexpr std::size_t kSegmentSize = 0x2000; // the Agat-9's windows
constexpr std::size_t kSegments = 8;
constexpr std::size_t kCardSize = 0x20000;
constexpr std::size_t kMostCards = 3;
constexpr std::size_t kFirstCardSlot = 2;

constexpr std::size_t kMonitorSize = 0x800;
constexpr std::size_t kFontSize = 0x800;
constexpr std::size_t kBootSize = 0x100;
constexpr std::size_t kUpperSize = 0x3000; // &D000 to &FFFF
constexpr std::uint8_t kFloating = 0xFF;

// The Agat-7's memory: its own, the 32K card and the language card in slot 2.
constexpr std::size_t kMain7 = 0x8000;
constexpr std::size_t kExtra7 = 0x8000; // where the card's 32K begin
constexpr std::size_t kLanguage7 = 0x10000;
constexpr std::size_t kMemory7 = 0x20000; // a power of two; the last 32K stay unused
constexpr std::size_t kCardBank = 0x4000;

// ---- firmware ----

struct RomFile {
  const char* id;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr RomFile kMonitor7 = {"agat.monitor7", "Agat-7: monitor ROM", kMonitorSize,
                               "6089d46b7addc4e2ae096b2cf81124681bd2b27a"};
constexpr RomFile kFont7 = {"agat.font7", "Agat-7: character ROM", kFontSize,
                            "0bda26ae7ad75f74da835c0cf6d9928f9508844c"};
constexpr RomFile kSmallBoot7 = {"agat.boot140_7", "Agat-7: 140K disk controller", kBootSize,
                                 "71626d3d2d4bbeeac2b77585b45a5566d20b8d34"};
constexpr RomFile kMonitor9 = {"agat.monitor9", "Agat-9: monitor ROM", kMonitorSize,
                               "02217f0785913b41fc25eabcff70fa814799c69a"};
constexpr RomFile kMonitor91 = {"agat.monitor91", "Agat-9: monitor ROM, the other version", kMonitorSize,
                                "7fe1ede32b5525255f82597ca9c3c2034c5996fa"};
constexpr RomFile kFont9 = {"agat.font9", "Agat-9: character ROM", kFontSize,
                            "5a5a202000576b88b4ae2e180dd2d1b9b337b594"};
constexpr RomFile kSmallBoot9 = {"agat.boot140_9", "Agat-9: 140K disk controller", kBootSize,
                                 "bf955189ebffe874c20ef649a3db8177dc16af61"};
constexpr RomFile kLargeBoot = {"agat.boot840", "Agat: 840K disk controller", kBootSize,
                                "5d369bad6cdd6a70b0bb16480eba69640de87a2e"};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("An Agat's tapes are recordings: WAV or CSW files.");
}

// ---- the machine ----

class Agat;

struct Link {
  Agat* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

class Agat final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6502<Link>;
  friend Link;

public:
  explicit Agat(const CoreCreateParams& params)
      : MachineBase("Agat", kClockHz, kFrameClocks), is_9_(params.sync_settings.get_string("model") == kModel9),
        cards_(card_count(params, is_9_)), ram_(is_9_ ? kCardSize * (1 + cards_) : kMemory7), link_{this},
        cpu_(link_, devices::M6502Variant::Nmos6502), keyboard_(controller_),
        cassette_({}, read_cassette, clock_, kClockHz), disks_(params.sync_settings.get_string("drives") != "large",
                                                               params.sync_settings.get_string("drives") != "small"),
        video_(is_9_ ? agat::Video::Kind::Agat9 : agat::Video::Kind::Agat7,
               std::span(ram_).first(is_9_ ? kCardSize : kMain7), font_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_{"RAM", std::span(ram_)} {
    load_roms(params);
    accelerate_ = params.sync_settings.get_bool("accelerate");
    extra_slot_ = params.sync_settings.get_string("card") == "6" ? 6 : 4;
    add_game_port();
    cassette_.add_buttons(controller_);
    add_power_buttons();
    disks_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(font_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(disks_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    cassette_.sample(input);
    video_.start_frame();
    line_ = 0;
    start_line();
    while (frame_cycle_ < kFrameClocks) {
      if (frame_cycle_ >= (line_ + 1) * kLineClocks) {
        ++line_;
        start_line();
      }
      if (!reset_held_) {
        debug_.tick();
      }
      disks_.tick();
      advance_clock(kCpuClocks);
    }
    video_.end_frame();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 416; // 592 dots at 10.5 MHz are this many square pixels of a 7.375 MHz PAL line
    return {video_.pixels().data(),
            agat::Video::kWidth,
            agat::Video::kHeight,
            agat::Video::kWidth,
            kVirtualWidth,
            agat::Video::kHeight,
            1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("agat", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("extra_control", extra_control_);
      archive.sync("language_control", language_control_);
      archive.sync("language_on", language_on_);
      archive.sync_array("banks", std::span(banks_));
      for (Card& card : card_maps_) {
        archive.sync_array("card", std::span(card.windows));
      }
      archive.sync("upper", upper_);
      archive.sync("apple", apple_);
      archive.sync("apple_upper", apple_upper_);
      archive.sync("apple_write", apple_write_);
      archive.sync("interrupts_on", interrupts_on_);
      archive.sync("tape_out", tape_out_);
      archive.sync("key", key_);
      archive.sync("key_waits", key_waits_);
      archive.sync("reset_combination", reset_combination_);
      archive.sync_array("paddle_until", std::span(paddle_until_));
      cpu_.sync_state(archive);
      keyboard_.sync_state(archive);
      video_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      disks_.sync_state(archive);
      cassette_.sync_state(archive);
    });
    if (archive.is_reading()) {
      map_memory();
    }
  }

private:
  // A 128K card of the Agat-9: for each window, the address its register was last touched at.
  struct Card {
    std::array<std::uint8_t, kSegments> windows{};
  };
  static constexpr std::uint8_t kWindowOn = 0x80;

  // ---- what is fitted ----
  static std::size_t card_count(const CoreCreateParams& params, bool is_9) {
    const std::string memory = params.sync_settings.get_string("memory");
    if (!is_9 || memory == "128") {
      return 0;
    }
    return memory == "256" ? 1 : memory == "384" ? 2 : kMostCards;
  }

  template <std::size_t Size>
  static void load(const CoreCreateParams& params, const RomFile& file, std::span<std::uint8_t, Size> to) {
    const auto data = params.firmware ? params.firmware(file.id) : std::nullopt;
    if (!data || data->size() != to.size()) {
      throw std::runtime_error(std::string("The Agat needs its firmware (") + file.id + "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), to.begin());
  }

  void load_roms(const CoreCreateParams& params) {
    upper_rom_.fill(kFloating);
    const auto monitor = std::span(upper_rom_).last<kMonitorSize>();
    if (is_9_) {
      load(params, params.sync_settings.get_string("monitor") == "91" ? kMonitor91 : kMonitor9, monitor);
      // Its address decoder leaves a bit out: the monitor is at &F000 too.
      std::copy(monitor.begin(), monitor.end(), upper_rom_.end() - 2 * std::ptrdiff_t{kMonitorSize});
      load(params, kFont9, std::span(font_));
    } else {
      load(params, kMonitor7, monitor);
      load(params, kFont7, std::span(font_));
    }
    if (disks_.has_small()) {
      load(params, is_9_ ? kSmallBoot9 : kSmallBoot7, std::span(small_boot_));
    }
    if (disks_.has_large()) {
      load(params, kLargeBoot, std::span(large_boot_));
    }
  }

  void add_game_port() {
    for (std::size_t index = 0; index < paddles_.size(); ++index) {
      paddles_[index] = controller_.add_axis("Paddle " + std::to_string(index), {0, 255, 127}, "Game port");
    }
    constexpr std::array<const char*, 4> kDirections = {"Left", "Right", "Up", "Down"};
    for (std::size_t stick = 0; stick < directions_.size(); ++stick) {
      for (std::size_t direction = 0; direction < kDirections.size(); ++direction) {
        directions_[stick][direction] =
            controller_.add_button("P" + std::to_string(stick + 1) + " " + kDirections[direction], "Game port");
      }
    }
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      buttons_[index] = controller_.add_button("Button " + std::to_string(index), "Game port");
    }
  }

  // ---- power and reset ----
  void power_on() override {
    // Dynamic memory comes up in stripes.
    for (std::size_t address = 0; address < ram_.size(); ++address) {
      ram_[address] = (address & 0x80) != 0 ? 0xFF : 0x00;
    }
    apple_ = false;
    key_ = 0;
    paddle_until_.fill(0);
    keyboard_.reset();
    video_.power_on();
    cpu_.power_on();
    reset_line();
  }

  void reset_line() override {
    interrupts_on_ = false;
    key_waits_ = false;
    extra_control_ = 0;
    language_control_ = 0;
    language_on_ = false;
    if (!apple_) {
      for (std::size_t window = 0; window < banks_.size(); ++window) {
        banks_[window] = static_cast<std::uint8_t>((window << 4) | window);
      }
      for (Card& card : card_maps_) {
        card.windows.fill(0);
      }
      upper_ = 0x81;
    }
    apple_write_ = false;
    disks_.reset();
    cpu_.reset();
    cpu_.set_irq(false);
    cpu_.set_nmi(false);
    map_memory();
  }

  // ---- input ----
  void sample(const InputFrame& input) {
    keyboard_.sample(input);
    if (const auto code = keyboard_.code()) {
      key_ = *code;
      key_waits_ = true;
    }
    const bool combination = keyboard_.reset_pressed();
    if (combination && !reset_combination_) {
      reset_line();
    }
    reset_combination_ = combination;
    for (std::size_t index = 0; index < paddles_.size(); ++index) {
      const auto& stick = directions_[index / 2];
      const std::size_t axis = index % 2 * 2;
      const bool low = input.pressed(stick[axis]);
      const bool high = input.pressed(stick[axis + 1]);
      paddle_values_[index] = low == high ? std::clamp(input.axis(paddles_[index]), 0, 255) : low ? 0 : 255;
    }
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      button_down_[index] = input.pressed(buttons_[index]);
    }
  }

  // ---- the picture's interrupts ----
  // The Agat-7 counts every sixteenth line and the end of the picture; the Agat-9 every eighth line and the frame's
  // start.
  void start_line() { update_interrupts(); }
  void update_interrupts() {
    const bool lines = is_9_ ? (line_ & 7) == 7 : (line_ & 16) != 0;
    const bool frame = is_9_ ? line_ == 0 : line_ == kPictureLines;
    cpu_.set_irq(interrupts_on_ && lines);
    cpu_.set_nmi(interrupts_on_ && frame);
  }
  void set_interrupts(bool on) {
    interrupts_on_ = on;
    update_interrupts();
  }

  void draw_to_beam() { video_.draw_until(line_, (frame_cycle_ - line_ * kLineClocks) / kDotClocks); }

  // ---- the memory maps ----
  void map_memory() {
    read_pages_.fill(nullptr);
    write_pages_.fill(nullptr);
    if (is_9_) {
      map_9();
    } else {
      map_7();
    }
  }
  // `both` maps a page for writing as well as reading.
  void map(std::size_t page, std::uint8_t* memory) {
    read_pages_[page] = memory;
    write_pages_[page] = memory;
  }
  void map_upper_rom() {
    for (std::size_t page = 0; page < kUpperSize / kPageSize; ++page) {
      read_pages_[kUpperPage + page] = upper_rom_.data() + page * kPageSize;
    }
  }

  void map_7() {
    constexpr std::uint8_t kExtraOn = 0x08;
    constexpr std::uint8_t kExtraProtected = 0x10;
    for (std::size_t page = 0; page < kMain7 / kPageSize; ++page) {
      map(page, ram_.data() + page * kPageSize);
    }
    if ((extra_control_ & kExtraOn) != 0) {
      std::uint8_t* bank = ram_.data() + kExtra7 + (extra_control_ & 1) * kCardBank;
      for (std::size_t page = 0; page < kCardBank / kPageSize; ++page) {
        read_pages_[kExtraPage + page] = bank + page * kPageSize;
        write_pages_[kExtraPage + page] = (extra_control_ & kExtraProtected) != 0 ? nullptr : bank + page * kPageSize;
      }
    }
    map_upper_rom();
    if (!language_on_) {
      return;
    }
    // Its memory is read or written, never both.
    constexpr std::uint8_t kReadMemory = 0x20;
    constexpr std::uint8_t kSecondHalf = 0x40;
    std::uint8_t* bank = ram_.data() + kLanguage7 + (language_control_ & 1) * kCardBank;
    const std::array<std::uint8_t*, 3> pages = {bank + ((language_control_ & kSecondHalf) != 0 ? kPageSize : 0),
                                                bank + 2 * kPageSize, bank + 3 * kPageSize};
    for (std::size_t page = 0; page < pages.size(); ++page) {
      if ((language_control_ & kReadMemory) != 0) {
        read_pages_[kUpperPage + page] = pages[page];
      } else {
        write_pages_[kUpperPage + page] = pages[page];
      }
    }
  }

  // Where a window of the Agat-9 leads: a card's memory, the highest slot's first, or the machine's own.
  [[nodiscard]] std::uint8_t* window(std::size_t index) {
    constexpr std::uint8_t kBank = 0x0F;
    for (std::size_t card = cards_; card > 0; --card) {
      const std::uint8_t setting = card_maps_[card - 1].windows[index % kSegments];
      if ((setting & kWindowOn) != 0) {
        return ram_.data() + card * kCardSize + (setting & kBank) * kSegmentSize;
      }
    }
    return ram_.data() + (banks_[index] & kBank) * kSegmentSize;
  }

  void map_9() {
    constexpr std::size_t kLowWindows = 6;
    constexpr std::uint8_t kSecondHalf = 0x08;
    for (std::size_t index = 0; index < kLowWindows; ++index) {
      std::uint8_t* memory = window(index);
      map(index * 2, memory);
      map(index * 2 + 1, memory + kPageSize);
    }
    const std::array<std::uint8_t*, 3> own = {window(6) + ((upper_ & kSecondHalf) != 0 ? kPageSize : 0), window(7),
                                              window(7) + kPageSize};
    if (!apple_) {
      const int way = upper_ & 3;
      if (way == 1) {
        map_upper_rom();
      }
      for (std::size_t page = 0; page < own.size(); ++page) {
        if (way != 1) {
          read_pages_[kUpperPage + page] = own[page];
        }
        write_pages_[kUpperPage + page] = (way & 1) != 0 ? own[page] : nullptr;
      }
      return;
    }
    // As an Apple II: windows 6 and 7 stand for its ROM, 14 and 15 for its language card.
    constexpr std::uint8_t kBank = 0x0F;
    std::uint8_t* first = ram_.data() + (banks_[14] & kBank) * kSegmentSize;
    std::uint8_t* second = ram_.data() + (banks_[15] & kBank) * kSegmentSize;
    const std::array<std::uint8_t*, 3> card = {first + ((apple_upper_ & kSecondHalf) != 0 ? kPageSize : 0), second,
                                               second + kPageSize};
    const int way = apple_upper_ & 3;
    const bool read_card = way == 0 || way == 3;
    for (std::size_t page = 0; page < own.size(); ++page) {
      read_pages_[kUpperPage + page] = read_card ? card[page] : own[page];
      write_pages_[kUpperPage + page] = (way & 1) != 0 && apple_armed() ? card[page] : nullptr;
    }
  }

  // An odd switch of the language card read twice running lets it be written.
  [[nodiscard]] bool apple_armed() const { return (apple_upper_ & kArmed) != 0; }

  // ---- memory ----
  [[nodiscard]] static constexpr std::size_t page_of(std::uint16_t address) { return address >> 12; }
  [[nodiscard]] static constexpr std::size_t in_page(std::uint16_t address) { return address & (kPageSize - 1); }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (page_of(address) == kPortPage) {
      return read_port(address);
    }
    debug_.ram_access(address, false);
    const std::uint8_t* page = read_pages_[page_of(address)];
    return page != nullptr ? page[in_page(address)] : kFloating;
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (page_of(address) == kPortPage) {
      debug_.port_write(address, value);
      write_port(address, value);
      return;
    }
    debug_.ram_access(address, true);
    if (std::uint8_t* page = write_pages_[page_of(address)]) {
      page[in_page(address)] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (page_of(address) == kPortPage) {
      const int slot = (address >> 8) & 0x0F;
      return slot == small_slot() || slot == kLargeSlot ? boot_rom(slot, address & 0xFF) : kFloating;
    }
    const std::uint8_t* page = read_pages_[page_of(address)];
    return page != nullptr ? page[in_page(address)] : kFloating;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* page = write_pages_[page_of(address)]) {
      page[in_page(address)] = value;
    }
  }

  // ---- the ports ----
  static constexpr std::size_t kUpperPage = 0xD;
  static constexpr std::size_t kExtraPage = 0x8;
  static constexpr std::size_t kPortPage = 0xC;
  static constexpr int kLargeSlot = 5;
  static constexpr int kVideoPage = 7;
  static constexpr int kLanguageSlot = 2;      // the Agat-7's cards
  static constexpr std::uint8_t kArmed = 0x10; // beside the language card's mode in apple_upper_

  [[nodiscard]] int small_slot() const { return is_9_ ? 6 : 3; }

  [[nodiscard]] std::uint8_t boot_rom(int slot, int offset) const {
    const auto at = static_cast<std::size_t>(offset);
    if (slot == kLargeSlot && disks_.has_large()) {
      return large_boot_[at];
    }
    if (slot == small_slot() && disks_.has_small()) {
      return small_boot_[at];
    }
    return kFloating;
  }

  [[nodiscard]] std::uint8_t read_port(std::uint16_t address) {
    const int block = (address >> 8) & 0x0F;
    const int offset = address & 0xFF;
    if (block == 0) {
      return read_switch(offset);
    }
    if (block == kVideoPage) {
      draw_to_beam();
      video_.choose(static_cast<std::uint8_t>(offset));
      return is_9_ ? video_.mode() : 0;
    }
    if (block > kVideoPage) {
      return kFloating; // no card here has a ROM of 2K
    }
    if (is_9_) {
      if (block == 1) {
        return banks_[static_cast<std::size_t>(offset >> 4)];
      }
      if (const auto card = card_in(block)) {
        return card_maps_[*card].windows[static_cast<std::size_t>(offset >> 4) % kSegments];
      }
    } else if (block == kLanguageSlot) {
      return static_cast<std::uint8_t>(0x80 | language_control_);
    } else if (block == extra_slot_) {
      return extra_control_;
    }
    return boot_rom(block, offset);
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    const int block = (address >> 8) & 0x0F;
    const auto offset = static_cast<std::uint8_t>(address & 0xFF);
    if (block == 0) {
      write_switch(offset, value);
    } else if (block == kVideoPage) {
      draw_to_beam();
      video_.choose(offset);
    } else if (is_9_ && block == 1) {
      if (!apple_) {
        banks_[static_cast<std::size_t>(offset >> 4)] = offset;
        map_memory();
      }
    } else if (is_9_) {
      if (const auto card = card_in(block)) {
        card_maps_[*card].windows[static_cast<std::size_t>(offset >> 4) % kSegments] = offset;
        map_memory();
      }
    } else if (block == kLanguageSlot) {
      language_control_ = static_cast<std::uint8_t>(offset & 0x7F);
      language_on_ = true;
      map_memory();
    } else if (block == extra_slot_) {
      extra_control_ = static_cast<std::uint8_t>(offset & 0x7F);
      map_memory();
    }
  }

  // The Agat-9's memory card in a slot.
  [[nodiscard]] std::optional<std::size_t> card_in(int slot) const {
    const auto number = static_cast<std::size_t>(slot);
    const bool fitted = number >= kFirstCardSlot && number < kFirstCardSlot + cards_;
    return fitted ? std::optional<std::size_t>(number - kFirstCardSlot) : std::nullopt;
  }

  [[nodiscard]] std::uint8_t read_switch(int offset) {
    const int slot = (offset >> 4) & 7;
    if (offset >= 0x80) {
      if (is_9_ && slot == 0) {
        return read_upper(static_cast<std::uint8_t>(offset & 0x0F));
      }
      if (slot == small_slot() && disks_.has_small()) {
        return disks_.small().access(static_cast<unsigned>(offset & 0x0F), kFloating);
      }
      if (slot == kLargeSlot && disks_.has_large()) {
        return disks_.large().read(offset & 0x0F);
      }
      return kFloating;
    }
    switch (slot) {
    case 0:
      polled_ = true;
      if (key_waits_) {
        return static_cast<std::uint8_t>(key_ | 0x80);
      }
      return is_9_ ? key_ : std::uint8_t{0};
    case 1: {
      const std::uint8_t waited = key_waits_ ? 0x80 : 0;
      key_waits_ = false;
      return waited;
    }
    case 6:
      return read_flag(offset & 7);
    default:
      touch(slot, offset & 0x0F);
      return is_9_ && slot == 5 ? video_.mode() : kFloating;
    }
  }

  void write_switch(int offset, std::uint8_t value) {
    const int slot = (offset >> 4) & 7;
    if (offset < 0x80) {
      if (slot == 1) {
        key_waits_ = false;
      } else if (slot != 0 && slot != 6) {
        touch(slot, offset & 0x0F);
      }
    } else if (is_9_ && slot == 0) {
      write_upper(static_cast<std::uint8_t>(offset & 0x0F));
    } else if (is_9_ && slot == 7) {
      become_apple();
    } else if (slot == small_slot() && disks_.has_small()) {
      disks_.small().access(static_cast<unsigned>(offset & 0x0F), kFloating, true, value);
    } else if (slot == kLargeSlot && disks_.has_large()) {
      disks_.large().write(offset & 0x0F, value);
    }
  }

  // The switches that any access works: &C020 to &C05F and &C070.
  void touch(int row, int port) {
    switch (row) {
    case 2:
      tape_out_ = !tape_out_;
      cassette_.output(tape_out_);
      tape_sound_.set_level(synth_, sound_time(), tape_out_);
      if (is_9_) {
        set_interrupts(false);
      }
      break;
    case 3:
      speaker_.set_level(synth_, sound_time(), !speaker_.level());
      break;
    case 4:
      set_interrupts(true);
      break;
    case 5:
      if (is_9_) {
        draw_to_beam();
        video_.choose_apple(port);
      } else {
        set_interrupts(false);
      }
      break;
    default:
      start_paddles();
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_flag(int index) {
    constexpr std::uint8_t kSet = 0x80;
    if (index == 0) {
      // Asked once: a tape that ends gives its last level only to the first who asks.
      const bool playing = cassette_.playing();
      const bool level = playing && cassette_.ear();
      if (accelerate_ && playing) {
        skip_tape_wait(level);
      }
      return level ? kSet : 0;
    }
    polled_ = true;
    bool set = false;
    if (index <= 2) {
      set = button_down_[static_cast<std::size_t>(index - 1)];
    } else if (index == 3) {
      // Set for ЛАТ, as the Agat-9's monitors and the Agat-7's software take it; the TsIK's description has it
      // reversed.
      set = !keyboard_.russian();
    } else {
      set = clock_ < paddle_until_[static_cast<std::size_t>(index - 4)];
    }
    return static_cast<std::uint8_t>(set ? 0xFF : 0x7F);
  }

  void start_paddles() {
    constexpr std::int64_t kUnit = std::int64_t{12} * kCpuClocks;
    for (std::size_t index = 0; index < paddle_until_.size(); ++index) {
      if (clock_ >= paddle_until_[index]) { // a timer that runs can't be started again
        paddle_until_[index] = clock_ + paddle_values_[index] * kUnit;
      }
    }
  }

  // ---- the Agat-9's upper memory ----
  void write_upper(std::uint8_t port) {
    if (apple_) {
      apple_write_ = false;
    } else {
      const int way = (port & 3) == 0 ? 2 : port & 3;
      upper_ = static_cast<std::uint8_t>(0x80 | (port & 8) | way);
    }
    map_memory();
  }

  [[nodiscard]] std::uint8_t read_upper(std::uint8_t port) {
    if (!apple_) {
      return upper_;
    }
    const bool odd = (port & 1) != 0;
    const bool armed = odd && (apple_write_ || apple_armed());
    apple_write_ = odd;
    apple_upper_ = static_cast<std::uint8_t>((port & 0x0B) | (armed ? kArmed : 0));
    map_memory();
    return static_cast<std::uint8_t>(0xC0 | (odd ? port : port ^ 2));
  }

  void become_apple() {
    if (apple_) {
      return;
    }
    apple_ = true;
    apple_upper_ = 1 | kArmed; // its ROM is read and its card written
    apple_write_ = true;
    map_memory();
  }

  // ---- tape acceleration ----
  // Both monitors wait for the tape's next edge in one loop of twelve cycles, counting in Y:
  //   DEY; LDA &C060; EOR level; BPL loop
  // The passes that would end before the edge are taken out of the tape and the count brought on by as many.
  void skip_tape_wait(bool level) {
    constexpr int kPassCycles = 12;
    constexpr std::int64_t kPass = std::int64_t{kPassCycles} * kCpuClocks;
    const std::uint16_t pc = cpu_.instruction_pc();
    const auto at = [&](int offset) { return peek(static_cast<std::uint16_t>(pc + offset)); };
    constexpr std::array<std::uint8_t, 5> kLoop = {0x88, 0xAD, 0x60, 0xC0, 0x45};
    for (int index = 0; index < static_cast<int>(kLoop.size()); ++index) {
      if (at(index - 1) != kLoop[static_cast<std::size_t>(index)]) {
        return;
      }
    }
    if (at(5) != 0x10 || at(6) != 0xF8) {
      return;
    }
    const bool last = (peek(at(4)) & 0x80) != 0;
    if (level != last) {
      return; // the edge has come
    }
    const std::int64_t edge = cassette_.deck().cycles_to_next_edge(clock_);
    const std::int64_t passes = edge > 0 ? (edge - 1) / kPass : 0;
    if (passes > 0) {
      cpu_.Y = static_cast<std::uint8_t>(cpu_.Y - passes);
      cassette_.deck().advance(clock_, passes * kPass);
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {is_9_ ? "agat9" : "agat7"}; }

  const bool is_9_;
  const std::size_t cards_; // of 128K, from slot 2 up
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kUpperSize> upper_rom_{};
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, kBootSize> small_boot_{};
  std::array<std::uint8_t, kBootSize> large_boot_{};
  std::array<const std::uint8_t*, kPages> read_pages_{};
  std::array<std::uint8_t*, kPages> write_pages_{};

  Link link_;
  Cpu cpu_;
  agat::Keyboard keyboard_;
  Cassette cassette_;
  agat::Disks disks_;
  SlotBay bay_;
  agat::Video video_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  int line_ = 0;
  bool accelerate_ = true;
  int extra_slot_ = 4; // where the Agat-7's 32K card is
  bool interrupts_on_ = false;
  bool tape_out_ = false;

  // The Agat-7's cards: the address each was last written at.
  std::uint8_t extra_control_ = 0;
  std::uint8_t language_control_ = 0;
  bool language_on_ = false; // it has been, since the reset

  // The Agat-9's windows: its own (14 and 15 are the Apple's language card) and the cards'.
  std::array<std::uint8_t, 16> banks_{};
  std::array<Card, kMostCards> card_maps_{};
  std::uint8_t upper_ = 0x81; // what stands at &D000 to &FFFF
  bool apple_ = false;
  std::uint8_t apple_upper_ = 0;
  bool apple_write_ = false; // the last access to the language card's switches was an odd one

  std::uint8_t key_ = 0;
  bool key_waits_ = false;
  bool reset_combination_ = false;
  std::array<std::size_t, 4> paddles_{};
  std::array<std::array<std::size_t, 4>, 2> directions_{};
  std::array<std::size_t, 2> buttons_{};
  std::array<int, 4> paddle_values_{};
  std::array<bool, 2> button_down_{};
  std::array<std::int64_t, 4> paddle_until_{};

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain rom_domain_{"ROM", std::span(upper_rom_), false};
  ByteSpanDomain font_domain_{"Font ROM", std::span(font_), false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read_memory(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }

class AgatFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"agat",
                                "",
                                "Agat",
                                "Agat",
                                "Vitrine contributors",
                                "The Agat-7 and Agat-9, the Soviet Union's first mass-produced personal computers: a "
                                "6502, colour and Russian text, 140K and 840K disks, and the Agat-9's Apple II mode.",
                                "USSR",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1.02 MHz", "discrete logic, 256x256 in 2 colours, 128x128 in 16, 32 or 64 columns of text",
         "beeper", "96K", "cassette, floppy disk (140K Disk II type and 840K)"},
        {kModel9, "", "discrete logic, 512x256 in 2 colours, 256x256 in 4, 128x128 in 16, and the Apple II's", "",
         "128K to 512K", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Agat-7 of 1984 or the Agat-9 of 1986.", kModel7,
                      {{kModel7, "Agat-7"}, {kModel9, "Agat-9"}});
      schema.add_enum("drives", "Disk drives",
                      "Two of each kind, on a controller each. With both, a machine switched on waits for a disk in "
                      "the 840K drive.",
                      "both", {{"both", "840K and 140K"}, {"large", "840K only"}, {"small", "140K only"}});
      schema.add_enum("memory", "Memory", "The Agat-9's: 128K of its own and up to three cards of as much.", "128",
                      {{"128", "128K"}, {"256", "256K"}, {"384", "384K"}, {"512", "512K"}});
      schema.add_enum("card", "Memory card's slot",
                      "The Agat-7's 32K card. Most programs look for it; some expect it in slot 4.", "4",
                      {{"4", "Slot 4"}, {"6", "Slot 6"}});
      schema.add_enum("monitor", "Monitor ROM", "The Agat-9's.", "9",
                      {{"9", "The usual version"}, {"91", "The other version"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The monitor's waiting loop is cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomFile& file, bool required) {
        list.push_back({file.id, file.label, required, {{file.sha1, file.size, file.label}}});
      };
      for (const RomFile& file : {kMonitor7, kFont7, kSmallBoot7, kLargeBoot, kMonitor9, kFont9, kSmallBoot9}) {
        add(file, true);
      }
      add(kMonitor91, false);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = agat::Keyboard::bindings();
    for (const int player : {1, 2}) {
      const std::string pad = "Pad" + std::to_string(player) + " ";
      const std::string control = "P" + std::to_string(player) + " ";
      for (const char* direction : {"Up", "Down", "Left", "Right"}) {
        bindings[control + direction] = pad + direction;
      }
    }
    bindings["Button 0"] = "Pad1 A, Pad2 A";
    bindings["Button 1"] = "Pad1 B, Pad2 B";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Agat>(params); }
};

} // namespace

const emu::CoreFactory& agat_factory() {
  static const AgatFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
