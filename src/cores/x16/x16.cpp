// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019, 2022 Michael Steil
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/memory.c, src/via.c and
//               src/joystick.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Commander X16: a 65C02 at 8 MHz, 40K of fixed memory and up to 2 MB in banks of 8K, VERA for the picture, sixteen
// voices and the SD card, a YM2151, two 6522s, and a microcontroller that minds the keyboard, the mouse and the power.
// Everything is counted in the 65C02's cycles; VERA's dots are 25 to 8 of them. See docs/x16.md.

#include "cores/x16/x16.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/x16/i2c_bus.h"
#include "cores/x16/keyboard.h"
#include "cores/x16/media.h"
#include "cores/x16/smc.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/mcp7940n/mcp7940n.h"
#include "devices/sound/ym2151/ym2151.h"
#include "devices/storage/sd_card/sd_card.h"
#include "devices/video/vera/vera.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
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
using devices::Vera;
using devices::X16Cartridge;

constexpr int kClockHz = 8'000'000;
constexpr int kDotsNumerator = 25; // VERA's dots to the 65C02's cycles
constexpr int kDotsDenominator = 8;
constexpr int kLineCycles = Vera::kLineDots * kDotsDenominator / kDotsNumerator;
constexpr int kFrameCycles = kLineCycles * Vera::kLines;
// A picture that was started again in the middle ends a line late, and not before.
constexpr int kLongestFrame = kFrameCycles + kLineCycles;

// The YM2151 has a crystal of its own, 3.579545 MHz: this many of its clocks in so many of the 65C02's.
constexpr std::int64_t kFmClocks = 715'909;
constexpr std::int64_t kFmCycles = 1'600'000;
constexpr int kFmGain = 128; // the two sources are mixed as the board's resistors have them

constexpr std::size_t kLowRam = 0x9F00;
constexpr std::size_t kRamBank = 0x2000;
constexpr std::size_t kRomBank = 0x4000;
constexpr std::size_t kRomBanks = 32; // the board's own; the rest are the cartridge's
constexpr int kBankedRam = 0xA000;
constexpr int kRom = 0xC000;
constexpr int kVectors = 0xFFFA;
constexpr std::uint8_t kUnmapped = 0x9F; // what an address in $9F00 to $9FFF without a device leaves on the bus

// The first 6522's port A.
constexpr std::uint8_t kI2cData = 0x01;
constexpr std::uint8_t kI2cClock = 0x02;
constexpr std::uint8_t kPadLatch = 0x04;
constexpr std::uint8_t kPadClock = 0x08;
// Port B has the serial bus, with nothing on it: what goes out comes back, inverted.
constexpr std::uint8_t kSerialClockOut = 0x10;
constexpr std::uint8_t kSerialDataOut = 0x20;
constexpr std::uint8_t kSerialClockIn = 0x40;
constexpr std::uint8_t kSerialDataIn = 0x80;

constexpr std::size_t kMostPads = 4;
constexpr int kPadBits = 16;
// A pad's buttons in the order that it shifts them out.
constexpr std::array<const char*, 12> kPadButtons{"B",    "Y",    "Select", "Start", "Up", "Down",
                                                  "Left", "Right", "A",      "X",     "L",  "R"};

constexpr devices::Mcp7940n::Time kClockStart{24, 1, 1, 1, 0, 0, 0}; // Monday, 1 January 2024

class X16;

struct Link {
  X16& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class X16 final : public MachineBase, private SaveRam, private DriveLight, private CartridgeInfo {
  friend struct Link;

public:
  explicit X16(const CoreCreateParams& params)
      : MachineBase("Commander X16", kClockHz, kFrameCycles), fm_interrupt_(params.sync_settings.get_bool("ym_irq")),
        ram_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024),
        cpu_(link_, devices::M6502Variant::Wdc65C02), keyboard_(controller_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }, devices::M6502Variant::Wdc65C02),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        video_domain_([this](std::uint64_t address) { return vera_.memory()[address]; },
                      [this](std::uint64_t address, std::uint8_t value) {
                        vera_.poke_memory(static_cast<std::uint32_t>(address), value);
                      }) {
    load_rom(params);
    add_controls(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("pads"))));
    add_power_buttons();
    vera_.set_synth(&synth_, kClockHz);
    fm_.set_gain(kFmGain);
    fm_.set_synth_clock(kFmCycles, kFmClocks);

    add_domain(low_ram_domain_);
    add_domain(ram_domain_);
    add_domain(video_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(media_);
    offer<OnScreenKeyboard>(keyboard_);
    offer<SaveRam>(*this);
    offer<DriveLight>(*this);
    offer<CartridgeInfo>(*this);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    if (media_.take_cartridge_change()) {
      power_on(); // the slot is inside the case, and nobody opens it with the power on
    }
    begin_frame(input);
    read_input(input);
    vera_.begin_frame(clock_ - frame_cycle_, flags.render_video);
    int cycles = kFrameCycles;
    if (powered_) {
      cycles = run_powered();
    } else {
      advance_clock(cycles);
      run_vera();
      static_cast<void>(vera_.take_frame_end());
      polled_ = true; // it waits for the power button
    }
    catch_up_fm();
    vera_.end_frame(dots());
    rtc_.advance(static_cast<std::uint64_t>(cycles));
    return end_frame(flags, cycles);
  }

  [[nodiscard]] VideoView video() const override {
    return {powered_ ? vera_.pixels() : black_.data(), Vera::kWidth, Vera::kHeight, Vera::kWidth, Vera::kWidth,
            Vera::kHeight};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    catch_up_vias();
    sync_base(archive);
    archive.section("x16", 1, [&] {
      archive.sync("powered", powered_);
      archive.sync("ram_bank", ram_bank_);
      archive.sync("rom_bank", rom_bank_);
      archive.sync("nmi_held", nmi_held_);
      archive.sync("nmi_cycles", nmi_cycles_);
      archive.sync("wait", wait_);
      archive.sync("pad_lines", pad_lines_);
      archive.sync_array("pad_buttons", std::span(pad_buttons_));
      archive.sync_array("pad_shift", std::span(pad_shift_));
      archive.sync("port_a_pull", port_a_pull_);
      archive.sync("port_b_pull", port_b_pull_);
      archive.sync("ports_written", ports_written_);
      archive.sync_array("low_ram", std::span(low_ram_));
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      via_1_.sync_state(archive);
      via_2_.sync_state(archive);
      media_.sync_state(archive);
      card_.sync_state(archive);
      vera_.sync_state(archive);
      fm_.sync_state(archive);
      smc_.sync_state(archive);
      rtc_.sync_state(archive);
      i2c_.sync_state(archive);
      keyboard_.sync_state(archive);
    });
    if (archive.is_reading()) {
      vias_quiet_ = 0;
      after_vera();
      after_fm();
    }
  }

private:
  // Any memory that isn't an array of the core's own.
  class FunctionDomain final : public MemoryDomain {
  public:
    using Peek = std::function<std::uint8_t(std::uint64_t)>;
    using Poke = std::function<void(std::uint64_t, std::uint8_t)>;
    FunctionDomain(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

    [[nodiscard]] std::string_view name() const override { return "VRAM"; }
    [[nodiscard]] std::uint64_t size() const override { return Vera::kMemoryBytes; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override { return peek_(address); }
    void poke(std::uint64_t address, std::uint8_t value) override { poke_(address, value); }

  private:
    Peek peek_;
    Poke poke_;
  };

  // ---- what is fitted ----
  void load_rom(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware("x16.rom") : std::nullopt;
    if (!rom || rom->size() < kRomBank || rom->size() > kRomBanks * kRomBank) {
      throw std::runtime_error("The Commander X16 needs its system ROM (x16.rom): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
  }

  void add_controls(std::size_t pads) {
    nmi_button_ = controller_.add_button("NMI", "Power");
    mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
    mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_buttons_ = {controller_.add_button("P1 Mouse Left", "Mouse"),
                      controller_.add_button("P1 Mouse Right", "Mouse"),
                      controller_.add_button("P1 Mouse Middle", "Mouse")};
    pads_ = std::min(pads, kMostPads);
    for (std::size_t pad = 0; pad < pads_; ++pad) {
      const std::string player = "P" + std::to_string(pad + 1) + " ";
      for (std::size_t button = 0; button < kPadButtons.size(); ++button) {
        const std::string group = "Pad " + std::to_string(pad + 1);
        pad_controls_[pad][button] = controller_.add_button(player + kPadButtons[button], group);
      }
    }
  }

  // ---- power and reset ----
  void power_on() override {
    powered_ = true;
    std::ranges::fill(low_ram_, std::uint8_t{0});
    std::ranges::fill(ram_, std::uint8_t{0});
    if (X16Cartridge* cartridge = media_.cartridge()) {
      for (auto& bank : cartridge->banks) {
        if (bank.type == X16Cartridge::BankType::kRam) {
          std::ranges::fill(bank.data, std::uint8_t{0});
        }
      }
    }
    vera_.clear_memory();
    smc_.power_on();
    keyboard_.power_on();
    if (!clock_set_) {
      rtc_.set_time(kClockStart); // its battery keeps it going afterwards
      clock_set_ = true;
    }
    cpu_.power_on();
    reset_devices();
  }
  void reset_line() override {
    if (!powered_) {
      return;
    }
    cpu_.reset_now();
    reset_devices();
  }
  void reset_devices() {
    ram_bank_ = 0;
    rom_bank_ = 0;
    vias_behind_ = 0;
    vias_quiet_ = 0;
    via_1_.reset();
    via_2_.reset();
    catch_up_fm();
    fm_.reset();
    vera_.reset(dots());
    smc_.flush();
    i2c_.reset();
    port_a_pull_ = 0;
    port_b_pull_ = 0;
    ports_written_ = true;
    wait_ = 0;
    after_vera();
    after_fm();
  }

  // ---- input ----
  void read_input(const InputFrame& input) {
    keyboard_.update(input, smc_);
    int buttons = 0;
    for (std::size_t button = 0; button < mouse_buttons_.size(); ++button) {
      buttons |= input.pressed(mouse_buttons_[button]) ? 1 << button : 0;
    }
    smc_.mouse(input.axis(mouse_x_), input.axis(mouse_y_), static_cast<std::uint8_t>(buttons));
    for (std::size_t pad = 0; pad < pads_; ++pad) {
      int held = 0;
      for (std::size_t button = 0; button < kPadButtons.size(); ++button) {
        held |= input.pressed(pad_controls_[pad][button]) ? 1 << button : 0;
      }
      pad_buttons_[pad] = static_cast<std::uint16_t>(held);
    }
    nmi_held_ = input.pressed(nmi_button_);
    vias_quiet_ = 0;
    ports_written_ = true; // a pad whose latch is held shows its first button all the time
  }

  void obey_smc() {
    switch (smc_.take_request()) {
    case x16::Smc::Request::kNone:
      return;
    case x16::Smc::Request::kPowerOff:
      powered_ = false;
      return;
    case x16::Smc::Request::kPowerCycle:
      power_on();
      return;
    case x16::Smc::Request::kReset:
      reset_line();
      return;
    case x16::Smc::Request::kNmi:
      nmi_cycles_ = kNmiPulse;
      return;
    }
  }

  // ---- the clock ----
  [[nodiscard]] std::int64_t dots() const { return clock_ * kDotsNumerator / kDotsDenominator; }

  int run_powered() {
    obey_smc(); // from the keyboard
    while (powered_) {
      run_cycle();
      if (vera_ended_ || frame_cycle_ >= kLongestFrame) {
        vera_ended_ = false;
        return frame_cycle_;
      }
    }
    // Switched off: the rest of the frame passes in the dark
    const int rest = std::max(1, kFrameCycles - frame_cycle_);
    advance_clock(rest);
    run_vera();
    vera_ended_ = false;
    return frame_cycle_;
  }

  void run_cycle() {
    vias_asleep_ = vias_quiet_ > 0;
    if (vias_asleep_) {
      --vias_quiet_;
      ++vias_behind_;
    } else {
      wake_vias();
    }
    if (wait_ > 0) {
      --wait_;
    } else {
      cpu_.set_irq(via_interrupt_ || vera_interrupt_ || (fm_interrupt_ && fm_.interrupt()));
      cpu_.set_nmi(nmi_held_ || nmi_cycles_ > 0);
      debug_.tick();
    }
    if (!vias_asleep_) {
      end_via_cycle();
    }
    advance_clock(1);
    if (clock_ >= next_event_) {
      run_vera();
      catch_up_fm();
      after_fm();
      if (nmi_cycles_ > 0) {
        --nmi_cycles_;
      }
    }
  }

  // ---- the 6522s ----
  // At 8 MHz they take most of the time if each cycle is run, and nearly all the time they only count. So they are left
  // alone until something is due in them, and caught up before anybody looks.
  void catch_up_vias() {
    via_1_.skip(vias_behind_);
    via_2_.skip(vias_behind_);
    vias_behind_ = 0;
  }
  // The first half of a cycle that isn't skipped.
  void wake_vias() {
    catch_up_vias();
    vias_asleep_ = false;
    vias_quiet_ = 0;
    const bool first = via_1_.phi2_leading();
    const bool second = via_2_.phi2_leading();
    via_interrupt_ = first || second;
  }
  void end_via_cycle() {
    const bool first = via_1_.phi2_trailing();
    const bool second = via_2_.phi2_trailing();
    via_interrupt_ = first || second;
    if (ports_written_) {
      ports_written_ = false;
      move_lines();
    }
    via_1_.a.p &= static_cast<std::uint8_t>(~port_a_pull_);
    via_1_.b.p &= static_cast<std::uint8_t>(~port_b_pull_);
    vias_quiet_ = std::min(via_1_.quiet_cycles(), via_2_.quiet_cycles());
  }
  // The 65C02 uses one in the middle of a cycle, which is then not to be skipped.
  void use_vias() {
    if (vias_asleep_) {
      --vias_behind_;
      wake_vias();
    }
  }

  // ---- VERA ----
  void run_vera() {
    vera_.run_to(dots());
    after_vera();
  }
  void after_vera() {
    vera_interrupt_ = vera_.interrupt();
    vera_ended_ = vera_.take_frame_end() || vera_ended_;
    vera_event_ = (vera_.next_event() * kDotsDenominator + kDotsNumerator - 1) / kDotsNumerator;
    next_event_ = std::min(vera_event_, fm_event_);
  }

  // ---- the YM2151 ----
  void catch_up_fm() { fm_.run_to(clock_ * kFmClocks / kFmCycles, synth_, clock_ - frame_cycle_); }
  // Its timers only matter to the clock when they can interrupt.
  void after_fm() {
    fm_event_ = kNever;
    const std::int64_t event = fm_.next_event();
    if (fm_interrupt_ && event < kNever / kFmCycles) {
      fm_event_ = std::max(clock_ + 1, (event * kFmCycles + kFmClocks - 1) / kFmClocks);
    }
    next_event_ = std::min(vera_event_, fm_event_);
  }

  // ---- the first 6522's lines ----
  static std::uint8_t pins(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>((port.or_ & port.ddr) | ~port.ddr);
  }

  void move_lines() {
    const std::uint8_t port_a = pins(via_1_.a);
    i2c_.set_lines((port_a & kI2cClock) != 0, (port_a & kI2cData) != 0);
    int pull = i2c_.data() ? 0 : kI2cData;
    polled_ = smc_.take_polled() || polled_;

    const bool latch = (port_a & kPadLatch) != 0;
    const bool clock_rises = (port_a & kPadClock) != 0 && (pad_lines_ & kPadClock) == 0;
    pad_lines_ = port_a;
    for (std::size_t pad = 0; pad < kMostPads; ++pad) {
      if (latch) {
        pad_shift_[pad] = static_cast<std::uint32_t>(pad_buttons_[pad]) | (pad < pads_ ? 0xFFFF0000u : 0u);
      } else if (clock_rises) {
        // Sixteen bits, of which the last four are never pressed; then a pad holds its line low
        pad_shift_[pad] = (pad_shift_[pad] >> 1) | (pad < pads_ ? 0x80000000u : 0u);
      }
      if ((pad_shift_[pad] & 1) != 0) {
        pull |= 0x80 >> pad;
      }
    }
    polled_ = polled_ || latch;
    port_a_pull_ = static_cast<std::uint8_t>(pull);

    const std::uint8_t port_b = pins(via_1_.b);
    port_b_pull_ = static_cast<std::uint8_t>(((port_b & kSerialClockOut) != 0 ? kSerialClockIn : 0) |
                                             ((port_b & kSerialDataOut) != 0 ? kSerialDataIn : 0));
    obey_smc();
  }

  // ---- the bus ----
  [[nodiscard]] std::uint8_t* banked_ram(std::uint16_t address) {
    const std::size_t at = ram_bank_ * kRamBank + (address & (kRamBank - 1));
    return at < ram_.size() ? &ram_[at] : nullptr;
  }
  [[nodiscard]] X16Cartridge::Bank* cartridge_bank() const {
    X16Cartridge* cartridge = media_.cartridge();
    if (cartridge == nullptr || rom_bank_ < kRomBanks) {
      return nullptr;
    }
    auto& bank = cartridge->banks[rom_bank_ - kRomBanks];
    return bank.data.empty() ? nullptr : &bank;
  }
  [[nodiscard]] std::uint8_t read_rom(std::uint16_t address, std::size_t bank_number) const {
    const std::size_t at = address & (kRomBank - 1);
    if (bank_number < kRomBanks) {
      return rom_[bank_number * kRomBank + at];
    }
    const X16Cartridge::Bank* bank = cartridge_bank();
    // Nothing there: the bus still has the address's high byte
    return bank != nullptr ? bank->data[at] : static_cast<std::uint8_t>(address >> 8);
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    if (address < kLowRam) {
      return low_ram_[address];
    }
    if (address >= kRom) {
      return read_rom(address, rom_bank_);
    }
    if (address >= kBankedRam) {
      const std::uint8_t* byte = banked_ram(address);
      return byte != nullptr ? *byte : static_cast<std::uint8_t>(address >> 8);
    }
    const int port = address & 0xFF;
    if (port < 0x20) {
      catch_up_vias();
    }
    if (port < 0x10) {
      return via_1_.peek(port);
    }
    if (port < 0x20) {
      return via_2_.peek(port & 0xF);
    }
    return port < 0x40 ? vera_.peek(port & 0x1F) : kUnmapped;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kLowRam) {
      low_ram_[address] = value;
    } else if (address >= kBankedRam && address < kRom) {
      if (std::uint8_t* byte = banked_ram(address)) {
        *byte = value;
      }
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (address < kLowRam) {
      debug_.ram_access(address, false);
      return low_ram_[address];
    }
    if (address >= kRom) {
      if (address >= kVectors && cpu_.vector_pull()) {
        rom_bank_ = 0; // the KERNAL's, whichever was in
      }
      return read_rom(address, rom_bank_);
    }
    if (address >= kBankedRam) {
      debug_.ram_access(address, false);
      const std::uint8_t* byte = banked_ram(address);
      return byte != nullptr ? *byte : static_cast<std::uint8_t>(address >> 8);
    }
    return read_port(address & 0xFF);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kLowRam) {
      debug_.ram_access(address, true);
      low_ram_[address] = value;
      if (address == 0) {
        ram_bank_ = value;
      } else if (address == 1) {
        rom_bank_ = value;
      }
    } else if (address >= kRom) {
      X16Cartridge::Bank* bank = cartridge_bank();
      if (bank != nullptr && bank->writable()) {
        bank->data[address & (kRomBank - 1)] = value;
        media_.cartridge()->saved = media_.cartridge()->saved || bank->battery();
      }
    } else if (address >= kBankedRam) {
      debug_.ram_access(address, true);
      if (std::uint8_t* byte = banked_ram(address)) {
        *byte = value;
      }
    } else {
      debug_.port_write(address, value);
      write_port(address & 0xFF, value);
    }
  }

  std::uint8_t read_port(int port) {
    add_wait(port);
    if (port < 0x20) {
      use_vias();
    }
    if (port < 0x10) {
      const std::uint8_t value = via_1_.read(port);
      ports_written_ = ports_written_ || port < 2;
      return value;
    }
    if (port < 0x20) {
      return via_2_.read(port & 0xF);
    }
    if (port < 0x40) {
      vera_.run_to(dots());
      const std::uint8_t value = vera_.read(port & 0x1F);
      after_vera();
      return value;
    }
    if (port < 0x60 && (port & 1) != 0) {
      catch_up_fm();
      const std::uint8_t value = fm_.status();
      after_fm();
      return value;
    }
    return kUnmapped;
  }

  void write_port(int port, std::uint8_t value) {
    add_wait(port);
    if (port < 0x20) {
      use_vias();
    }
    if (port < 0x10) {
      via_1_.write(port, value);
      ports_written_ = true;
    } else if (port < 0x20) {
      via_2_.write(port & 0xF, value);
    } else if (port < 0x40) {
      vera_.run_to(dots());
      vera_.write(port & 0x1F, value);
      after_vera();
    } else if (port < 0x60) {
      catch_up_fm();
      if ((port & 1) != 0) {
        fm_.write_data(value);
      } else {
        fm_.write_address(value);
      }
      after_fm();
    }
  }

  // The YM2151 and the slots from $9FA0 on are too slow for the 65C02, which waits three cycles for them.
  void add_wait(int port) {
    constexpr int kSlowWait = 3;
    if ((port >= 0x40 && port < 0x60) || port >= 0xA0) {
      wait_ = kSlowWait;
    }
  }

  // ---- emu::SaveRam: the clock chip's memory, where the KERNAL keeps the machine's settings ----
  [[nodiscard]] std::string save_ram_name() const override { return "X16-nvram"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    return {rtc_.memory().begin(), rtc_.memory().end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto memory = rtc_.memory();
    if (data.size() == memory.size()) {
      std::ranges::copy(data, memory.begin());
    } else {
      std::ranges::fill(memory, std::uint8_t{0});
    }
  }

  // ---- emu::CartridgeInfo: the cartridge panel ----
  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    const X16Cartridge* cartridge = media_.cartridge();
    if (cartridge == nullptr) {
      return std::nullopt;
    }
    CartridgeInfo::Report report;
    report.name = cartridge->title.empty() ? media_.cartridge_name() : cartridge->title;
    report.type = "Commander X16";
    std::size_t rom_banks = 0;
    std::size_t ram_banks = 0;
    for (const auto& bank : cartridge->banks) {
      if (bank.type == X16Cartridge::BankType::kRom) {
        ++rom_banks;
      } else if (bank.type != X16Cartridge::BankType::kNone) {
        ++ram_banks;
      }
    }
    if (rom_banks != 0) {
      report.rom = std::to_string(rom_banks * kRomBank / 1024) + "K: " + std::to_string(rom_banks) +
                    (rom_banks == 1 ? " bank of 16K" : " banks of 16K");
    }
    if (ram_banks != 0) {
      report.ram = std::to_string(ram_banks * kRomBank / 1024) + "K: " + std::to_string(ram_banks) +
                   (ram_banks == 1 ? " bank of 16K" : " banks of 16K");
    }
    return report;
  }

  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override {
    CartridgeInfo::Live live;
    if (media_.cartridge() != nullptr) {
      live.values.push_back({"ROM bank", std::to_string(rom_bank_)});
      live.values.push_back({"RAM bank", std::to_string(ram_bank_)});
    }
    return live;
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return powered_ && smc_.light(); }
  [[nodiscard]] std::string light_label() const override { return "SD card"; }

  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr int kNmiPulse = 2; // of VERA's lines

  bool fm_interrupt_;
  std::array<std::uint8_t, kLowRam> low_ram_{};
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_ = std::vector<std::uint8_t>(kRomBanks * kRomBank, 0xFF);
  std::vector<std::uint32_t> black_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(Vera::kWidth) * Vera::kHeight, 0xFF000000u);
  Link link_{*this};
  Cpu cpu_;
  devices::Via6522 via_1_; // I2C, the pads and the serial bus
  devices::Via6522 via_2_; // the user port
  devices::SdCard card_;
  Vera vera_{card_};
  devices::Ym2151 fm_;
  x16::Smc smc_;
  devices::Mcp7940n rtc_{kClockHz};
  x16::I2cBus i2c_{smc_, rtc_};
  x16::Media media_{card_};
  x16::Keyboard keyboard_;

  bool powered_ = true;
  bool clock_set_ = false;
  std::uint8_t ram_bank_ = 0;
  std::uint8_t rom_bank_ = 0;
  int wait_ = 0; // cycles the 65C02 still stands still
  bool nmi_held_ = false;
  int nmi_cycles_ = 0;

  bool vias_asleep_ = false; // in this cycle
  bool via_interrupt_ = false;
  int vias_quiet_ = 0;  // cycles that can still be skipped
  int vias_behind_ = 0; // ...and those that were

  bool vera_interrupt_ = false;
  bool vera_ended_ = false;
  std::int64_t vera_event_ = 0;
  std::int64_t fm_event_ = kNever;
  std::int64_t next_event_ = 0;

  bool ports_written_ = false;
  std::uint8_t port_a_pull_ = 0; // the lines that something holds low
  std::uint8_t port_b_pull_ = 0;
  std::uint8_t pad_lines_ = 0;
  std::array<std::uint16_t, kMostPads> pad_buttons_{};
  std::array<std::uint32_t, kMostPads> pad_shift_{};

  std::size_t pads_ = 0;
  std::size_t nmi_button_ = 0;
  std::size_t mouse_x_ = 0;
  std::size_t mouse_y_ = 0;
  std::array<std::size_t, 3> mouse_buttons_{};
  std::array<std::array<std::size_t, kPadButtons.size()>, kMostPads> pad_controls_{};

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain low_ram_domain_{"RAM", std::span(low_ram_)};
  ByteSpanDomain ram_domain_{"Banked RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  FunctionDomain video_domain_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class X16Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"x16",
                                "",
                                "Commander X16",
                                "Commander X16",
                                "Vitrine contributors",
                                "David Murray's modern 8-bit computer in the style of the Commodore machines, with a "
                                "65C02 at 8 MHz, BASIC, 640 x 480 graphics, sprites, an FM chip and an SD card.",
                                "TexElec",
                                2023};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"x16", "WDC 65C02, 8 MHz", "VERA, 640x480, 256 of 4096 colours, 128 sprites",
         "Yamaha YM2151 and VERA (16 voices and PCM)", "512K to 2 MB, 128K video", "SD card, cartridge"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The computer as sold, called the Developer Edition.", "x16",
                      {{"x16", "Commander X16"}});
      schema.add_enum("ram", "Banked memory",
                      "The board has 512K, and sockets for three more chips of the same size.", "512",
                      {{"512", "512K"}, {"1024", "1 MB"}, {"1536", "1.5 MB"}, {"2048", "2 MB"}});
      schema.add_enum("pads", "Game pads", "Super Nintendo pads. Two have sockets at the back of the case.", "2",
                      {{"0", "None"}, {"1", "One"}, {"2", "Two"}, {"3", "Three"}, {"4", "Four"}});
      schema.add_bool("ym_irq", "YM2151 interrupts",
                      "Joins the sound chip's interrupt line to the processor, which is a jumper on the board.", false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"x16.rom",
         "Commander X16 system ROM",
         true,
         {{"eaa7b491d412c735a03952405a1112c079948950", 262144, "rom.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = x16::Keyboard::bindings();
    bindings["P1 Mouse Left"] = "Mouse Left";
    bindings["P1 Mouse Right"] = "Mouse Right";
    bindings["P1 Mouse Middle"] = "Mouse Middle";
    // By their places: the lower button of a Super Nintendo pad is B
    static constexpr std::array<std::array<const char*, 2>, 12> kPad{{{"B", "A"},
                                                                      {"A", "B"},
                                                                      {"Y", "X"},
                                                                      {"X", "Y"},
                                                                      {"L", "LB"},
                                                                      {"R", "RB"},
                                                                      {"Select", "Back"},
                                                                      {"Start", "Start"},
                                                                      {"Up", "Up"},
                                                                      {"Down", "Down"},
                                                                      {"Left", "Left"},
                                                                      {"Right", "Right"}}};
    for (std::size_t pad = 1; pad <= kMostPads; ++pad) {
      const std::string host = "Pad" + std::to_string(pad) + " ";
      for (const auto& [button, name] : kPad) {
        std::string& binding = bindings["P" + std::to_string(pad) + " " + button];
        binding = host + name;
        if (std::string_view(name) == button && std::string_view(button) != "Start") {
          binding += ", " + host + "LStick" + name;
        }
      }
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<X16>(params); }
};

} // namespace

const emu::CoreFactory& x16_factory() {
  static const X16Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
