// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/ctvboy.cpp (the map, the ports, the sound's decay), copyright-holders
// hap

// Gakken's Compact Vision TV Boy of 1983: an MC6847, 2K of RAM, a stick and two buttons. The processor is in the
// cartridge, an MC6801U4 with the game in its own 4K of ROM.
//
//   0040h  192 bytes of RAM in the processor
//   1000h  the console's 2K, which the picture is read from
//   2000h  written: the 6847's mode
//   F000h  the processor's ROM
//
// See docs/ctvboy.md.

#include "cores/ctvboy/ctvboy.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/hd6301_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/video/mc6847/mc6847.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
namespace vdg = devices::vdg;

constexpr int kTicksHz = 14'318'180; // the 6847's half dots, four to a period of the console's crystal
constexpr int kTicksPerCycle = 16;
constexpr int kClockHz = kTicksHz / kTicksPerCycle;
constexpr int kFrameTicks = vdg::kLineDuration * vdg::kFrameDuration;
constexpr int kFrameCycles = kFrameTicks / kTicksPerCycle;

constexpr std::size_t kRomSize = 0x1000;
constexpr std::uint16_t kRomBase = 0xF000;
constexpr std::uint16_t kRamBase = 0x1000;
constexpr std::size_t kRamSize = 0x800;
constexpr std::uint16_t kModeAddress = 0x2000;
constexpr std::uint8_t kFloating = 0xFF;

// The picture: the 6847's with 26 dots of its border on the left and 28 on the right, twice as wide as they are high.
constexpr int kBorder = 48;
constexpr int kFirstTick = vdg::kActiveLineStart - kBorder;
constexpr int kWidth = 512 + 2 * kBorder;
constexpr int kTop = 24;
constexpr int kHeight = 192 + 2 * kTop;

// By devices::Vdg6847Colour.
constexpr std::array<std::uint32_t, devices::kVdgColours> kColours = {0xFF00C000, 0xFFFFFF00, 0xFF0000FF, 0xFFFF0000,
                                                                      0xFFFFFFFF, 0xFF00FFFF, 0xFFFF00FF, 0xFFFF8000,
                                                                      0xFF000000, 0xFF008000, 0xFF804000, 0xFFFFC000};

// Port 1 chooses one of two lines, port 2 reads it in bits 1 to 4.
struct Contact {
  const char* control;
  std::size_t line;
  unsigned bit;
};
constexpr std::array<Contact, 7> kContacts = {{{"P1 Up", 1, 0x02},
                                               {"P1 Down", 1, 0x04},
                                               {"P1 Left", 1, 0x08},
                                               {"P1 Right", 1, 0x10},
                                               {"P1 A", 0, 0x02},
                                               {"P1 Start/B", 0, 0x04},
                                               {"P1 Pause", 0, 0x08}}};

class Console final : public MachineBase {
  using Cpu = devices::Mc6801u4<Console>;
  using Vdg = devices::Mc6847<Console>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Compact Vision TV Boy", kClockHz, kFrameCycles), cpu_(*this), vdg_(*this),
        pixels_(static_cast<std::size_t>(kWidth) * kHeight, kColours[8]),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.size() != kRomSize) {
                throw std::runtime_error("a TV Boy cartridge has 4K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              cartridge_domain_.rebind(std::span(cartridge_));
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override { return {kTicksHz, kFrameTicks}; }

  // From one field of the 6847's to the next, to the end of the instruction.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    lines_ = {};
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      const Contact& contact = kContacts[index];
      if (input.pressed(contacts_[index])) {
        lines_[contact.line] = static_cast<std::uint8_t>(lines_[contact.line] | contact.bit);
      }
    }
    field_over_ = false;
    while (!field_over_) {
      const int cycles = cartridge_.empty() ? 1 : cpu_.step(); // without a cartridge there is no processor
      advance_clock(cycles);
      const std::int64_t now = ticks();
      while (vdg_.next_event() <= now) {
        vdg_.run_event(vdg_.next_event());
      }
      if (now >= irq_ends_) {
        cpu_.set_irq(false);
      }
      fade(cycles);
    }
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    // A half dot is 3/7 as wide as a line is high.
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth * 6 / 7, kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ctvboy", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      vdg_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("mode", mode_);
      archive.sync("port", port_);
      archive.sync("hs", hs_);
      archive.sync("fetched", fetched_);
      archive.sync("out_line", out_line_);
      archive.sync("irq_ends", irq_ends_);
      archive.sync("loudness", loudness_);
      archive.sync("until_quieter", until_quieter_);
      archive.sync("level", level_);
    });
  }

  // ---- the processor's side (devices::M6801) ----
  std::uint8_t read(std::uint16_t address) {
    if (is_ram(address)) {
      debug_.ram_access(address, false);
    }
    return peek_outside(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      debug_.ram_access(address, true);
    } else if (address == kModeAddress) {
      debug_.port_write(address, value);
      set_mode(value);
    }
    poke_outside(address, value);
  }
  void instruction_start(std::uint16_t pc) { debug_.instruction(pc); }
  void interrupt_taken(std::uint16_t /*vector*/) { debug_.interrupt(); }
  std::uint8_t port_in(int port) {
    if (port == 0) {
      return hs_ ? kFloating : kFloating & 0x7F;
    }
    if (port == 1) {
      polled_ = true;
      const unsigned held = ((port_ & 1) == 0 ? lines_[0] : 0U) | ((port_ & 2) == 0 ? lines_[1] : 0U);
      return static_cast<std::uint8_t>(~held);
    }
    return kFloating;
  }
  void port_out(int port, std::uint8_t value, std::uint8_t /*direction*/) {
    if (port == 0) {
      constexpr std::uint8_t kLoud = 0x20;
      port_ = value;
      if ((value & kLoud) != 0) {
        loudness_ = kFull;
        until_quieter_ = 0;
      }
      play();
    }
  }
  void io_write(std::uint16_t reg, std::uint8_t value) { debug_.port_write(reg, value); }

  // ---- the picture's side (devices::Mc6847) ----
  void vdg_hs(bool level) {
    hs_ = level;
    if (!level) {
      fetched_ = 0;
    }
  }
  void vdg_fs(bool level) {
    if (level) {
      field_over_ = true;
      out_line_ = 0;
      return;
    }
    constexpr int kIrqTicks = 215; // 15 us
    cpu_.set_irq(true);
    irq_ends_ = ticks() + kIrqTicks;
  }
  void vdg_fetch(int count, std::uint16_t* into) {
    // The graphics modes as the wiring allows them, GM2 being low: 64 by 64, 128 by 64, 128 by 64 in colour, 128 by 96.
    constexpr std::array<int, 4> kLinesPerRow = {3, 3, 3, 2};
    const auto shown = static_cast<int>(vdg_.scanline()) - vdg::kActiveAreaStart;
    const unsigned graphics = graphics_mode();
    const bool text = (mode_ & kGraphics) == 0;
    const int row = shown / (text ? 12 : kLinesPerRow[graphics]);
    const int width = text || graphics == 2 ? 32 : 16;
    for (int index = 0; index < count; ++index) {
      const unsigned value = ram_[static_cast<std::size_t>(row * width + fetched_ + index) % kRamSize];
      into[index] =
          static_cast<std::uint16_t>(value | ((value & 0x40) << 2) | ((mode_ & kSemigraphics) != 0 ? 0x200 : 0) |
                                     ((mode_ & kExternal) != 0 ? 0x400 : 0));
    }
    fetched_ += count;
  }
  void vdg_render_line(unsigned /*burst*/, const std::uint8_t* colours) {
    const int y = out_line_ - (vdg::kActiveAreaStart - kTop);
    ++out_line_;
    if (y < 0 || y >= kHeight) {
      return;
    }
    std::uint32_t* row = &pixels_[static_cast<std::size_t>(y) * kWidth];
    for (std::size_t x = 0; x < kWidth; ++x) {
      row[x] = kColours[colours[x + kFirstTick]];
    }
  }

private:
  // The mode register: the 6847's pins.
  static constexpr unsigned kGm1 = 0x01;
  static constexpr unsigned kGm0 = 0x02;
  static constexpr unsigned kExternal = 0x04;
  static constexpr unsigned kSemigraphics = 0x08;
  static constexpr unsigned kGraphics = 0x10;
  static constexpr unsigned kCss = 0x20;

  static constexpr std::int32_t kFull = 1 << 16;
  static constexpr int kFadeCycles = kClockHz / 1000;

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    set_mode(0);
    loudness_ = 0;
    port_ = kFloating & ~0x40;
    if (!cartridge_.empty()) {
      cpu_.power_on();
    }
    play();
  }
  void reset_line() override {
    if (!cartridge_.empty()) {
      cpu_.reset();
    }
  }

  [[nodiscard]] std::int64_t ticks() const { return clock_ * kTicksPerCycle; }

  // ---- memory ----
  [[nodiscard]] static bool is_ram(std::uint16_t address) {
    return address >= kRamBase && address < kRamBase + kRamSize;
  }
  [[nodiscard]] std::uint8_t peek_outside(std::uint16_t address) const {
    if (address >= kRomBase && !cartridge_.empty()) {
      return cartridge_[address - kRomBase];
    }
    return is_ram(address) ? ram_[address % kRamSize] : kFloating;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    std::uint8_t value = 0;
    return cpu_.peek_internal(address, value) ? value : peek_outside(address);
  }
  void poke_outside(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      ram_[address % kRamSize] = value;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!cpu_.poke_internal(address, value)) {
      poke_outside(address, value);
    }
  }

  // ---- the picture ----
  [[nodiscard]] unsigned graphics_mode() const {
    return ((mode_ & kGm1) != 0 ? 2U : 0U) | ((mode_ & kGm0) != 0 ? 1U : 0U);
  }
  void set_mode(std::uint8_t value) {
    mode_ = value;
    vdg_.set_mode(((mode_ & kGraphics) != 0 ? 0x80U : 0U) | (graphics_mode() << 4) | ((mode_ & kCss) != 0 ? 0x08U : 0U),
                  ticks());
  }

  // ---- the sound: a square wave by the program, which dies away when its other bit goes low ----
  void fade(int cycles) {
    constexpr std::uint8_t kLoud = 0x20;
    if ((port_ & kLoud) != 0 || loudness_ == 0) {
      return;
    }
    until_quieter_ -= cycles;
    if (until_quieter_ <= 0) {
      until_quieter_ += kFadeCycles;
      loudness_ = loudness_ * 100 / 101;
      play();
    }
  }
  void play() {
    constexpr std::uint8_t kHigh = 0x40;
    constexpr int kLoudest = 12000;
    const int level =
        (port_ & kHigh) != 0 ? static_cast<int>(std::int64_t{loudness_} * kLoudest * volume_ / 100 / kFull) : 0;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> cartridge_; // empty without one
  Cpu cpu_;
  Vdg vdg_;
  std::vector<std::uint32_t> pixels_;
  std::array<std::size_t, kContacts.size()> contacts_{};
  std::array<std::uint8_t, 2> lines_{};

  std::uint8_t mode_ = 0;
  std::uint8_t port_ = 0; // port 1's latch: the lines, the sound
  bool hs_ = true;
  bool field_over_ = false;
  std::int32_t fetched_ = 0;  // bytes of the line
  std::int32_t out_line_ = 0; // of the field
  std::int64_t irq_ends_ = 0;
  std::int32_t loudness_ = 0; // of kFull
  std::int32_t until_quieter_ = 0;
  int volume_ = 75;
  int level_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  Hd6301Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class CtvboyFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "ctvboy",
        "",
        "TV Boy",
        "Gakken Compact Vision TV Boy",
        "Vitrine contributors",
        "Gakken's cheap console of 1983 with its stick on the case and the processor in each of "
        "its six cartridges.",
        "Gakken",
        1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Motorola MC6801U4, 0.89 MHz, in the cartridge", "Motorola MC6847",
                                             "beeper", "2K and 192 bytes in the processor", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "Z, Space, Pad1 A, Pad1 X"},
            {"P1 Start/B", "X, Return, Pad1 B, Pad1 Start"},
            {"P1 Pause", "P, Pad1 Back"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& ctvboy_factory() {
  static const CtvboyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
