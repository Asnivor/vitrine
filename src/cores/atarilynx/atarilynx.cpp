// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/gearlynx_core.cpp, src/gearlynx_core_inline.h, src/memory.cpp,
// src/memory_inline.h, src/bus.h,
//   src/input_inline.h, src/m6502_inline.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// Atari's Lynx of 1989, which Epyx designed, and the Lynx II of 1991: a 65C02 inside Mikey, Suzy, 64K of RAM, a colour
// panel, a cross, two pairs of buttons, two option buttons and Pause, and a slot for a card.
//
//   0000h  RAM, which the picture and the collisions are in as well
//   FC00h  Suzy         (MAPCTL bit 0 has RAM there instead)
//   FD00h  Mikey        (bit 1)
//   FE00h  the console's first program, 512 bytes (bit 2, and bit 3 for the vectors at its end)
//   FFF9h  MAPCTL
//
// See docs/atarilynx.md.

#include "cores/atarilynx/atarilynx.h"

#include "common/sha1.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/soc/atari_lynx/cartridge.h"
#include "devices/soc/atari_lynx/mikey.h"
#include "devices/soc/atari_lynx/suzy.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::LynxCartridge;
using devices::Mikey;
using devices::Suzy;
using Rotation = LynxCartridge::Rotation;

constexpr int kClockHz = 16'000'000;
// 105 lines of 159 us, as the console's first program and most games set the timers. Games that set others have their
// pictures at their own rate, and each frame shows the last.
constexpr int kFrameTicks = 105 * 159 * 16;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kBootRomSize = 0x200;
constexpr std::size_t kDots = static_cast<std::size_t>(Mikey::kWidth) * Mikey::kHeight;
constexpr std::uint32_t kBlack = 0xFF000000;

struct Button {
  const char* control;
  unsigned bit;
};
constexpr std::array<Button, 9> kButtons = {{{"P1 Up", Suzy::kUp},
                                             {"P1 Down", Suzy::kDown},
                                             {"P1 Left", Suzy::kLeft},
                                             {"P1 Right", Suzy::kRight},
                                             {"P1 A", Suzy::kA},
                                             {"P1 B", Suzy::kB},
                                             {"P1 Option 1", Suzy::kOption1},
                                             {"P1 Option 2", Suzy::kOption2},
                                             {"P1 Pause", Suzy::kPause}}};
constexpr std::size_t kCross = 4; // the first four

class Console final : public MachineBase {
public:
  Console(bool second, const CoreCreateParams& params)
      : MachineBase(second ? "Atari Lynx II" : "Atari Lynx", kClockHz, kFrameTicks), second_(second),
        rotation_setting_(params.sync_settings.get_string("rotation")), suzy_(ram_, cartridge_),
        mikey_(ram_, cartridge_, synth_, second),
        cpu_(link_, second ? devices::M6502Variant::Rockwell65C02 : devices::M6502Variant::Cmos65C12),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); },
            second ? devices::M6502Variant::Rockwell65C02 : devices::M6502Variant::Cmos65C12),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { store(address, value); }),
        cartridge_slot_(
            {"cartridge", "Card", {"lnx", "lyx", "o", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { LynxCartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }) {
    if (params.sync_settings.get_bool("boot_rom") && params.firmware) {
      if (const auto rom = params.firmware("atarilynx.boot"); rom && rom->size() == kBootRomSize) {
        std::ranges::copy(*rom, boot_rom_.begin());
        has_boot_rom_ = true;
      }
    }
    if (!has_boot_rom_) {
      put_stand_in();
    }
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      buttons_[index] = controller_.add_button(kButtons[index].control, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(cartridge_domain_);
    add_domain(kept_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    constexpr unsigned kSleepStep = 8;
    begin_frame(input);
    suzy_.set_buttons(held(input));
    while (frame_cycle_ < kFrameTicks) {
      if (asleep_) {
        spend(kSleepStep);
      } else {
        cpu_.set_irq(mikey_.interrupts());
        debug_.tick();
        if (!has_boot_rom_ && cpu_.sync() && cpu_.address() == kLoadMore) {
          load_more();
        }
      }
    }
    polled_ = suzy_.take_polled();
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    if (rotation() == Rotation::None) {
      return {pixels_.data(), Mikey::kWidth, Mikey::kHeight, Mikey::kWidth, Mikey::kWidth, Mikey::kHeight};
    }
    return {turned_.data(), Mikey::kHeight, Mikey::kWidth, Mikey::kHeight, Mikey::kHeight, Mikey::kWidth};
  }

  void put_settings(const SettingsValues& settings) override {
    mikey_.set_volume(static_cast<int>(settings.get_int("volume")));
    slow_ = settings.get_bool("slow_lcd");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("atarilynx", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      suzy_.sync_state(archive);
      mikey_.sync_state(archive);
      cpu_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("mapctl", mapctl_);
      archive.sync("asleep", asleep_);
      archive.sync("in_stream", in_stream_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync_array("pixels", std::span(pixels_));
    });
    if (archive.is_reading()) {
      turn();
    }
  }

private:
  enum Map : std::uint8_t { kNoSuzy = 0x01, kNoMikey = 0x02, kNoRom = 0x04, kNoVectors = 0x08, kNoPageMode = 0x80 };
  static constexpr std::uint16_t kSuzyAt = 0xFC00;
  static constexpr std::uint16_t kMikeyAt = 0xFD00;
  static constexpr std::uint16_t kRomAt = 0xFE00;
  static constexpr std::uint16_t kRomEnd = 0xFFF8;
  static constexpr std::uint16_t kLoadMore = 0xFE4A; // where cards expect it; the other is at the ROM's start
  static constexpr std::uint16_t kStill = 0xFE9D;
  static constexpr std::uint16_t kMapctl = 0xFFF9;

  struct Link {
    Console& console;
    std::uint8_t read(std::uint16_t address) { return console.read(address); }
    void write(std::uint16_t address, std::uint8_t value) { console.write(address, value); }
  };
  using Cpu = devices::M6502<Link>;

  // ---- power ----
  void power_on() override {
    ram_.fill(0);
    mapctl_ = 0;
    asleep_ = false;
    in_stream_ = false;
    last_fetch_ = 0;
    cartridge_.power_on();
    suzy_.power_on();
    mikey_.power_on();
    cpu_.power_on();
    if (cartridge_.program()) {
      start(*cartridge_.program());
      mapctl_ = kNoRom | kNoVectors;
    } else if (!has_boot_rom_ || cartridge_.is_prototype()) {
      if (const auto loader = cartridge_.decipher_loader()) {
        start(*loader);
        mapctl_ = cartridge_.is_prototype() ? kNoRom | kNoVectors : 0;
      }
    }
  }
  // The console has a switch for its power and nothing else.
  void reset_line() override { power_on(); }

  // Without the console's own program: one of ours with the two routines that cards call. Everything else, and the
  // vectors, stand still.
  void put_stand_in() {
    constexpr std::array<std::uint8_t, 2> kBranchToItself = {0x80, 0xFE};
    constexpr std::array<std::uint8_t, 33> kSelectPage = {
        0x5A,             //        PHY
        0xA0, 0x08,       //        LDY #8
        0xA2, 0x00,       // bit:   LDX #0
        0x0A,             //        ASL A
        0x90, 0x02,       //        BCC low
        0xA2, 0x02,       //        LDX #2
        0x8E, 0x8B, 0xFD, // low:   STX IODAT    the page's bits, the highest first
        0xA2, 0x03,       //        LDX #3
        0x8E, 0x87, 0xFD, //        STX SYSCTL1  and the strobe for each
        0xA2, 0x02,       //        LDX #2
        0x8E, 0x87, 0xFD, //        STX SYSCTL1
        0x88,             //        DEY
        0xD0, 0xE9,       //        BNE bit
        0x9C, 0x8B, 0xFD, //        STZ IODAT
        0x7A,             //        PLY
        0xA9, 0x00,       //        LDA #0
        0x60};            //        RTS
    constexpr std::size_t kVectors = kBootRomSize - 6;
    boot_rom_.fill(0);
    std::ranges::copy(kSelectPage, boot_rom_.begin());
    std::ranges::copy(kBranchToItself, boot_rom_.begin() + (kLoadMore - kRomAt));
    std::ranges::copy(kBranchToItself, boot_rom_.begin() + (kStill - kRomAt));
    for (std::size_t vector = kVectors; vector < kBootRomSize; vector += 2) {
      boot_rom_[vector] = kStill & 0xFF;
      boot_rom_[vector + 1] = kStill >> 8;
    }
  }

  static constexpr std::size_t kPointer = 5; // where the next byte would go, which loaders count on
  void put_program(const LynxCartridge::Program& program) {
    std::uint16_t address = program.address;
    for (const std::uint8_t byte : program.bytes) {
      ram_[address++] = byte;
    }
    ram_[kPointer] = static_cast<std::uint8_t>(address);
    ram_[kPointer + 1] = static_cast<std::uint8_t>(address >> 8);
  }

  // The other routine: more of a loader, to where the pointer at 5 says, and then from the loader's start again.
  void load_more() {
    const auto to = static_cast<std::uint16_t>(ram_[kPointer] | ram_[kPointer + 1] << 8);
    const auto more = cartridge_.read_loader(to);
    if (!more) {
      return;
    }
    put_program(*more);
    mikey_.write(Mikey::kIodat, 0x02);
    cpu_.A = 0;
    cpu_.X = 0;
    cpu_.Y = 2;
    cpu_.jump(LynxCartridge::kLoaderAddress, ram_[LynxCartridge::kLoaderAddress]);
  }

  // As the console's program leaves things when it jumps to a card's loader.
  void start(const LynxCartridge::Program& program) {
    static constexpr std::array<std::pair<std::uint8_t, std::uint8_t>, 16> kSetUp = {
        {{0x00, 0x9E}, // the line's timer
         {0x01, 0x18},
         {0x08, 0x68}, // and the frame's
         {0x09, 0x1F},
         {0x93, 0x29},
         {0x94, 0x00}, // the picture is at 2000h
         {0x95, 0x20},
         {Mikey::kDispctl, 0x0D},
         {Mikey::kSdoneack, 0x00},
         {Mikey::kIodat, 0x02},
         {Mikey::kIodir, 0x03},
         {Mikey::kSysctl1, 0x02},
         {0xA0, 0x00}, // two pens
         {0xB0, 0x00},
         {0xAF, 0x00},
         {0xBF, 0x00}}};
    constexpr std::uint8_t kInterruptsOff = 0x34;
    for (const auto& [address, value] : kSetUp) {
      mikey_.write(address, value);
    }
    put_program(program);
    cpu_.A = 0;
    cpu_.X = 0;
    cpu_.Y = 2;
    cpu_.S = 0xFF;
    cpu_.P = kInterruptsOff;
    cpu_.jump(program.address, ram_[program.address]);
  }

  void insert(std::span<const std::uint8_t> image) {
    batteries_.remove();
    cartridge_.remove();
    if (!image.empty()) {
      cartridge_.insert(image);
      if (!cartridge_.kept_memory().empty()) {
        batteries_.insert(sha1_hex(std::as_bytes(image)), cartridge_.kept_memory());
      }
    }
    cartridge_domain_.rebind(cartridge_.rom());
    kept_domain_.rebind(cartridge_.kept_memory());
  }

  // ---- time: 5 ticks for a cycle, 4 when the program's next byte is in the same row of the memory ----
  void begin_access(std::uint16_t address) {
    constexpr unsigned kCycle = 5;
    constexpr unsigned kRow = 16;
    const bool begins = cpu_.sync();
    if (!begins && address == cpu_.PC) { // it reads the next byte and doesn't use it
      spend(kCycle);
      return;
    }
    const bool fetches = begins || address == static_cast<std::uint16_t>(cpu_.PC - 1);
    const bool in_row = fetches && in_stream_ && address == static_cast<std::uint16_t>(last_fetch_ + 1) &&
                        address % kRow != 0 && (mapctl_ & kNoPageMode) == 0;
    in_stream_ = fetches;
    last_fetch_ = address;
    spend(in_row ? kCycle - 1 : kCycle);
  }

  void spend(unsigned ticks) {
    ticks += mikey_.take_refresh();
    const unsigned suzys = suzy_.give_bus(ticks, mikey_.take_stolen());
    const auto now = static_cast<std::uint32_t>(frame_cycle_);
    if (!asleep_) {
      suzy_.run(suzys, false);
    }
    mikey_.run(ticks, now);
    if (asleep_) {
      asleep_ = !mikey_.interrupts();
      if (asleep_) {
        suzy_.run(suzys, true);
      }
    }
    if (suzy_.take_finished()) {
      mikey_.suzy_finished();
      asleep_ = false;
    }
    if (mikey_.take_picture_done()) {
      take_picture();
    }
    advance_clock(static_cast<int>(ticks));
  }

  // ---- the map ----
  [[nodiscard]] bool is_suzy(std::uint16_t address) const {
    return address >= kSuzyAt && address < kMikeyAt && (mapctl_ & kNoSuzy) == 0;
  }
  [[nodiscard]] bool is_mikey(std::uint16_t address) const {
    return address >= kMikeyAt && address < kRomAt && (mapctl_ & kNoMikey) == 0;
  }
  [[nodiscard]] bool is_rom(std::uint16_t address) const {
    return (address >= kRomAt && address < kRomEnd && (mapctl_ & kNoRom) == 0) ||
           (address > kMapctl && (mapctl_ & kNoVectors) == 0);
  }
  [[nodiscard]] std::uint8_t read_mapctl() const {
    constexpr std::uint8_t kUnused = 0x70;
    return second_ ? static_cast<std::uint8_t>((mapctl_ | kUnused) ^ kNoPageMode) : mapctl_;
  }

  std::uint8_t read(std::uint16_t address) {
    constexpr unsigned kSuzyWait = 3;
    constexpr unsigned kCardWait = 7;
    constexpr std::uint8_t kCards = 0xB2;
    begin_access(address);
    const auto low = static_cast<std::uint8_t>(address);
    if (is_suzy(address)) {
      spend(kSuzyWait + (low == kCards || low == kCards + 1 ? kCardWait : 0));
      return suzy_.read(low);
    }
    if (is_mikey(address)) {
      wait_for_mikey(low);
      return mikey_.read(low);
    }
    debug_.ram_access(address, false);
    return peek(address);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    begin_access(address);
    if (is_mikey(address)) {
      wait_for_mikey(static_cast<std::uint8_t>(address));
    }
    if (is_suzy(address) || is_mikey(address)) {
      debug_.port_write(address, value);
    } else {
      debug_.ram_access(address, true);
    }
    store(address, value);
  }

  void wait_for_mikey(std::uint8_t register_address) {
    if (const unsigned ticks = mikey_.wait(register_address); ticks > 0) {
      spend(ticks);
    }
  }

  void store(std::uint16_t address, std::uint8_t value) {
    const auto low = static_cast<std::uint8_t>(address);
    if (is_suzy(address)) {
      suzy_.write(low, value);
    } else if (is_mikey(address)) {
      mikey_.write(low, value);
      asleep_ = asleep_ || (low == Mikey::kCpusleep && value == 0 && suzy_.can_draw() && mikey_.may_sleep());
    } else if (address == kMapctl) {
      mapctl_ = value;
    } else {
      ram_[address] = value; // under the ROM as well
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (is_suzy(address)) {
      return suzy_.peek(static_cast<std::uint8_t>(address));
    }
    if (is_mikey(address)) {
      return mikey_.peek(static_cast<std::uint8_t>(address));
    }
    if (is_rom(address)) {
      return boot_rom_[address % kBootRomSize];
    }
    return address == kMapctl ? read_mapctl() : ram_[address];
  }

  // ---- the player ----
  [[nodiscard]] Rotation rotation() const {
    if (rotation_setting_ == "left") {
      return Rotation::Left;
    }
    if (rotation_setting_ == "right") {
      return Rotation::Right;
    }
    return rotation_setting_ == "none" ? Rotation::None : cartridge_.rotation();
  }

  // The cross goes by the picture as it is seen, however the console is held.
  [[nodiscard]] unsigned held(const InputFrame& input) const {
    static constexpr std::array<unsigned, kCross> kTurnedLeft = {Suzy::kRight, Suzy::kLeft, Suzy::kUp, Suzy::kDown};
    static constexpr std::array<unsigned, kCross> kTurnedRight = {Suzy::kLeft, Suzy::kRight, Suzy::kDown, Suzy::kUp};
    constexpr unsigned kAcross = Suzy::kLeft | Suzy::kRight;
    constexpr unsigned kUpright = Suzy::kUp | Suzy::kDown;
    const Rotation turned = rotation();
    unsigned bits = 0;
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      if (!input.pressed(buttons_[index])) {
        continue;
      }
      if (index < kCross && turned != Rotation::None) {
        bits |= (turned == Rotation::Left ? kTurnedLeft : kTurnedRight)[index];
      } else {
        bits |= kButtons[index].bit;
      }
    }
    for (const unsigned both : {kAcross, kUpright}) { // it rocks: it can't be down on both sides
      if ((bits & both) == both) {
        bits &= ~both;
      }
    }
    if (suzy_.left_handed()) {
      const unsigned cross = bits & (kAcross | kUpright);
      bits = (bits & ~cross) | (cross & (Suzy::kLeft | Suzy::kUp)) >> 1 | (cross & (Suzy::kRight | Suzy::kDown)) << 1;
    }
    return bits;
  }

  // ---- the panel ----
  void take_picture() {
    constexpr int kSpeed = 10; // sixteenths of the way that a dot goes in a picture
    const auto& picture = mikey_.picture();
    for (std::size_t at = 0; at < kDots; ++at) {
      constexpr std::uint32_t kLevel = 17; // from 4 bits to 8
      const std::uint32_t value = picture[at];
      const std::uint32_t red = value & 0x0F;
      const std::uint32_t blue = value >> 4 & 0x0F;
      const std::uint32_t green = value >> 8;
      const std::uint32_t wanted = kBlack | (red << 16 | green << 8 | blue) * kLevel;
      pixels_[at] = slow_ ? slow_dot(pixels_[at], wanted, kSpeed) : wanted;
    }
  }
  void draw() {
    if (!mikey_.powered()) {
      std::ranges::fill(pixels_, kBlack);
    }
    turn();
  }
  void turn() {
    const Rotation way = rotation();
    if (way == Rotation::None) {
      return;
    }
    constexpr std::size_t kWidth = Mikey::kWidth;
    constexpr std::size_t kHeight = Mikey::kHeight;
    for (std::size_t y = 0; y < kHeight; ++y) {
      for (std::size_t x = 0; x < kWidth; ++x) {
        const std::size_t to = way == Rotation::Left ? (kWidth - 1 - x) * kHeight + y : x * kHeight + kHeight - 1 - y;
        turned_[to] = pixels_[y * kWidth + x];
      }
    }
  }

  const bool second_;
  const std::string rotation_setting_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kBootRomSize> boot_rom_{};
  bool has_boot_rom_ = false;
  LynxCartridge cartridge_;
  Suzy suzy_;
  Mikey mikey_;
  Link link_{*this};
  Cpu cpu_;
  CartridgeBatteries batteries_{"AtariLynx-cards"};
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kDots, kBlack);
  std::vector<std::uint32_t> turned_ = std::vector<std::uint32_t>(kDots, kBlack);
  std::array<std::size_t, kButtons.size()> buttons_{};
  std::uint8_t mapctl_ = 0;
  bool asleep_ = false;    // the processor, while Suzy draws
  bool in_stream_ = false; // the last access was the program's
  std::uint16_t last_fetch_ = 0;
  bool slow_ = true;

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain cartridge_domain_{"Card", std::span<std::uint8_t>{}, false};
  ByteSpanDomain kept_domain_{"Card's memory", std::span<std::uint8_t>{}};
};

class AtariLynxFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "atarilynx",
        "",
        "Atari Lynx",
        "Atari Lynx and Lynx II",
        "Vitrine contributors",
        "The first handheld with a colour screen, which Epyx designed and Atari sold from 1989, and "
        "the smaller Lynx II of 1991 with stereo sound.",
        "Atari",
        1989};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Dark; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kVideo =
        "Suzy, which draws scaled sprites; liquid crystal display of 160 by 102 dots, 16 of "
        "4096 colours";
    static constexpr ModelParts kParts[] = {
        {"lynx", "65SC02 in Mikey, 4 MHz", kVideo, "4 channels in Mikey", "64K", "card"},
        {"lynx2", "65C02 in Mikey, 4 MHz", kVideo, "4 channels in Mikey, in stereo", "64K", "card"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Lynx II has stereo sound, which some games use. Every game plays on both.",
                      "lynx2", {{"lynx", "Lynx"}, {"lynx2", "Lynx II"}});
      schema.add_bool("boot_rom", "Start-up",
                      "Start with the console's own program, which needs its ROM file. Without it the game starts at "
                      "once.",
                      true);
      schema.add_enum(
          "rotation", "Held",
          "Some games are played with the console upright. \"As the game wants\" turns the picture for those, and "
          "the cross with it.",
          "auto",
          {{"auto", "As the game wants"},
           {"none", "Level"},
           {"left", "Turned to the left"},
           {"right", "Turned to the right"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("slow_lcd", "Slow LCD",
                      "The panel is slow: what moves leaves a trail. Games that show something in every other picture "
                      "flicker without this.",
                      true);
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"atarilynx.boot",
         "Boot ROM",
         false,
         {{"e4ed47fae31693e016b081c6bda48da5b70d7ccb", kBootRomSize, "lynxa.bin", KnownDump::Status::Ideal},
          {"de60f2263851bbe10e5801ef8f6c357a4bc077e6", kBootRomSize, "lynx.bin", KnownDump::Status::Acceptable}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "X, Pad1 A"},
            {"P1 B", "Z, Pad1 X, Pad1 B"},
            {"P1 Option 1", "1, Pad1 LB"},
            {"P1 Option 2", "2, Pad1 RB"},
            {"P1 Pause", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params.sync_settings.get_string("model") == "lynx2", params);
  }
};

} // namespace

const emu::CoreFactory& atarilynx_factory() {
  static const AtariLynxFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
