// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Gamate (1990), a handheld by Bit Corporation of Taiwan, later sold by UMC, with games on cards. One chip holds an
// NCR 65CX02, the display's controller (devices/video/gamate_video), an AY-3-8910, a timer, a serial link and a 4K
// BIOS.
//
//   0000-1FFF  1K of RAM, eight times
//   2000-3FFF  a peripheral on the card connector: nothing was made for it
//   4000-43FF  the sound chip's registers, in the address's low four bits; write only
//   4400-47FF  read the buttons, write the byte to send
//   4800-4BFF  the byte received
//   4C00-4FFF  an access sends one bit
//   5000-53FF  the display's eight registers
//   5A00-5AFF  reads 3 in the low two bits; the BIOS looks at it
//   6000-DFFF  the card
//   E000-FFFF  the BIOS, twice
//
// Where nothing answers, a read gives the address's high byte.
//
// Written from Kevin Horton's measurements ("Gamate Inside", V1.00, 2016). That the card's chip is content with any
// bits before it answers is our guess: he gives the exchange as the BIOS makes it.

#include "cores/gamate/gamate.h"

#include "common/sha1.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/video/gamate_video/gamate_video.h"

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
#include <vector>

namespace vitrine::cores {

namespace {

using namespace emu;
using devices::GamateVideo;

constexpr int kMasterClockHz = 4'433'000;
constexpr int kCpuClockHz = kMasterClockHz / 2;
constexpr int kAyClockHz = kMasterClockHz / 4;
constexpr int kLineCycles = GamateVideo::kLineClocks / 2;
constexpr int kFrameCycles = GamateVideo::kFrameClocks / 2;
constexpr int kTimerCycles = 32'768 / 2;

constexpr std::size_t kRamSize = 0x400;
constexpr std::uint16_t kRamEnd = 0x2000;
constexpr std::uint16_t kSoundBase = 0x4000;
constexpr std::uint16_t kButtonsBase = 0x4400;
constexpr std::uint16_t kReceivedBase = 0x4800;
constexpr std::uint16_t kVideoBase = 0x5000;
constexpr std::uint16_t kOutsideBase = 0x5400; // the connector's bus, which floats high
constexpr std::uint16_t kCardCheckBase = 0x5800;
constexpr std::uint16_t kCardCheck = 0x5A00;
constexpr std::uint16_t kCardBase = 0x6000;
constexpr std::uint16_t kBiosBase = 0xE000;
constexpr std::uint16_t kInterruptVector = 0xFFFE;
constexpr std::size_t kBiosSize = 0x1000;
constexpr std::uint16_t kPage = 0x4000; // of a card's banks

// The card's chip keeps the ROM shut at first. The BIOS sends it "BIT CORPORATION" bit by bit, then reads eight bits,
// and wants to see this.
constexpr std::uint8_t kCardAnswer = 0x47;
constexpr int kCardAnswerBits = 8;

constexpr std::array<std::size_t, 6> kCartridgeSizes{0x4000, 0x8000, 0x10000, 0x20000, 0x40000, 0x80000};

struct Button {
  const char* name;
  std::uint8_t bit;
};

// The buttons at 4400h; a pressed one reads 0.
constexpr std::array<Button, 8> kButtons = {{{"P1 Up", 0x01},
                                             {"P1 Down", 0x02},
                                             {"P1 Left", 0x04},
                                             {"P1 Right", 0x08},
                                             {"P1 A", 0x10},
                                             {"P1 B", 0x20},
                                             {"P1 Select", 0x80},
                                             {"P1 Start", 0x40}}};

// The one card whose lower half is switched as well.
constexpr char kFourInOneSha1[] = "4dd20632eb31023e18241290eca7d5a5acb1fa84";
constexpr std::size_t kFourInOneSize = 0x20000;

class Gamate;
struct Link {
  Gamate& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class Gamate final : public MachineBase {
  friend struct Link;

public:
  explicit Gamate(const CoreCreateParams& params)
      : MachineBase("Gamate", kCpuClockHz, kFrameCycles), bios_(load_bios(params, preferred_bios(params))),
        cpu_(link_, devices::M6502Variant::Nmos6502),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, devices::M6502Variant::Nmos6502),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_cartridge(image, restored);
            }),
        framebuffer_(static_cast<std::size_t>(GamateVideo::kWidth) * GamateVideo::kHeight, GamateVideo::kTones[0]),
        ram_domain_{"RAM", std::span(ram_)}, vram_domain_{"Video RAM", std::span<std::uint8_t>{}},
        cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false},
        bios_domain_{"BIOS", std::span(bios_), false} {
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      buttons_[index] = controller_.add_button(kButtons[index].name, "Player 1");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    vram_domain_.rebind(video_.vram());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(vram_domain_);
    add_domain(cartridge_domain_);
    add_domain(bios_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);

    ay_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    ay_.set_pan(devices::Ay3891x::Pan::Stereo);
    ay_.init_variable(kAyClockHz, kCpuClockHz);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    buttons_pressed_ = 0xFF;
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      if (input.pressed(buttons_[index])) {
        buttons_pressed_ = static_cast<std::uint8_t>(buttons_pressed_ & ~kButtons[index].bit);
      }
    }
    int next_line = 0;
    while (frame_cycle_ < kFrameCycles) {
      if (frame_cycle_ >= next_line * kLineCycles) {
        draw_line(next_line++);
      }
      if (++timer_ >= kTimerCycles) {
        timer_ = 0;
        set_interrupt(true);
      }
      debug_.tick();
      advance_clock(1);
    }
    ay_.end_frame(synth_, kFrameCycles);
    panel_.follow(framebuffer_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {panel_.data(),       GamateVideo::kWidth, GamateVideo::kHeight,
            GamateVideo::kWidth, GamateVideo::kWidth, GamateVideo::kHeight};
  }

  void put_settings(const SettingsValues& settings) override { panel_.set_slow(settings.get_bool("slow_lcd")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("gamate", 2, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      ay_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("buttons_pressed", buttons_pressed_);
      archive.sync("card_open", card_open_);
      archive.sync("card_written", card_written_);
      archive.sync("card_bits", card_bits_);
      archive.sync("upper_bank", upper_bank_);
      archive.sync("lower_bank", lower_bank_);
      archive.sync("timer", timer_);
      archive.sync("interrupt", interrupt_);
      archive.sync_array("glass", std::span(framebuffer_));
      if (archive.section_version() >= 2) {
        panel_.sync_state(archive);
      } else {
        panel_.show(framebuffer_);
      }
    });
  }

  // ---- the processor's bus (devices::M6502) ----
  std::uint8_t read(std::uint16_t address) {
    if (address < kRamEnd) {
      debug_.ram_access(address, false);
    } else if (address >= kInterruptVector) {
      set_interrupt(false); // taking the interrupt is what ends it
    } else if (address >= kCardBase && address < kBiosBase) {
      return read_card(address);
    } else if (address >= kVideoBase && address < kOutsideBase && (address & 7) == GamateVideo::Read) {
      return video_.read_data();
    } else if (address >= kButtonsBase && address < kReceivedBase) {
      polled_ = true;
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRamEnd) {
      debug_.ram_access(address, true);
      ram_[address & (kRamSize - 1)] = value;
    } else if (address >= kBiosBase) {
      return;
    } else if (address >= kCardBase) {
      write_card(address, value);
    } else if (address >= kVideoBase && address < kOutsideBase) {
      debug_.port_write(address, value);
      video_.write_register(address & 7, value);
    } else if (address >= kSoundBase && address < kButtonsBase) {
      debug_.port_write(address, value);
      ay_.update(synth_, static_cast<int>(sound_time()));
      ay_.select_register(address & 0x0F);
      ay_.write(value);
    }
  }

private:
  // `preferred`: that version's own id when its file is there; otherwise whichever the combined id finds.
  static const char* preferred_bios(const CoreCreateParams& params) {
    return params.sync_settings.get_string("bios") == "bit" ? "gamate.bios_bit" : "gamate.bios_umc";
  }

  static std::vector<std::uint8_t> load_bios(const CoreCreateParams& params, const char* preferred) {
    std::optional<std::vector<std::uint8_t>> data;
    if (params.firmware) {
      data = params.firmware(preferred);
      if (!data || data->size() != kBiosSize) {
        data = params.firmware("gamate.bios");
      }
    }
    if (!data || data->size() != kBiosSize) {
      throw std::runtime_error("The Gamate needs its BIOS (gamate.bios): see the firmware manager.");
    }
    return std::move(*data);
  }

  static void check_cartridge(std::span<const std::uint8_t> image) {
    if (std::ranges::find(kCartridgeSizes, image.size()) == kCartridgeSizes.end()) {
      throw std::runtime_error("A Gamate card holds 16K, 32K, 64K, 128K, 256K or 512K.");
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0xFF);
    video_.power_on();
    std::ranges::fill(framebuffer_, GamateVideo::kTones[0]);
    panel_.show(framebuffer_);
    clear_hardware();
    cpu_.power_on();
  }
  void reset_line() override {
    video_.reset();
    clear_hardware();
    cpu_.reset();
  }
  void clear_hardware() {
    ay_.reset();
    timer_ = 0;
    set_interrupt(false);
    shut_card();
  }
  void set_interrupt(bool on) {
    if (on != interrupt_) {
      interrupt_ = on;
      cpu_.set_irq(on);
    }
  }

  // ---- the card ----
  void set_cartridge(std::span<const std::uint8_t> image, bool restored) {
    cartridge_.assign(image.begin(), image.end());
    cartridge_domain_.rebind(std::span(cartridge_));
    four_in_one_ = image.size() == kFourInOneSize && sha1_hex(std::as_bytes(image)) == kFourInOneSha1;
    if (!restored) {
      power_on();
    }
  }
  void shut_card() {
    card_open_ = false;
    card_written_ = false;
    card_bits_ = 0;
    upper_bank_ = 0;
    lower_bank_ = 0;
  }

  std::uint8_t read_card(std::uint16_t address) {
    const std::uint8_t value = peek_card(address);
    if (!card_open_ && card_written_ && ++card_bits_ == kCardAnswerBits) {
      card_open_ = true;
    }
    return value;
  }
  [[nodiscard]] std::uint8_t peek_card(std::uint16_t address) const {
    if (cartridge_.empty()) {
      return 0xFF;
    }
    if (!card_open_) {
      return card_written_ ? static_cast<std::uint8_t>(((kCardAnswer >> (kCardAnswerBits - 1 - card_bits_)) & 1) << 1)
                           : std::uint8_t{0};
    }
    const std::size_t offset = address - kCardBase;
    // 32K and less has no banks. Of a bigger card the lower half is its first 16K and the upper half any other.
    const std::size_t bank = cartridge_.size() <= 2 * kPage ? offset / kPage
                             : offset < kPage               ? lower_bank_
                                                            : upper_bank_;
    return cartridge_[(bank * kPage + offset % kPage) % cartridge_.size()];
  }
  void write_card(std::uint16_t address, std::uint8_t value) {
    if (!card_open_) {
      card_written_ = true;
    } else if (address >= 0xC000) {
      upper_bank_ = value;
    } else if (four_in_one_ && address >= 0x8000 && address < 0xA000) {
      lower_bank_ = value;
    }
  }

  // ---- the debugger's side-effect-free view ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamEnd) {
      return ram_[address & (kRamSize - 1)];
    }
    if (address >= kBiosBase) {
      return bios_[address & (kBiosSize - 1)];
    }
    if (address >= kCardBase) {
      return peek_card(address);
    }
    if (address >= kButtonsBase && address < kReceivedBase) {
      return buttons_pressed_;
    }
    if (address >= kReceivedBase && address < kReceivedBase + 0x400) {
      return 0; // nothing was received
    }
    if (address < kSoundBase || (address >= kOutsideBase && address < kCardCheckBase)) {
      return 0xFF;
    }
    if ((address & 0xFF00) == kCardCheck) {
      return (kCardCheck >> 8) | 3;
    }
    return static_cast<std::uint8_t>(address >> 8);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kRamEnd) {
      ram_[address & (kRamSize - 1)] = value;
    }
  }

  void draw_line(int line) {
    video_.draw_line(
        line,
        std::span(framebuffer_).subspan(static_cast<std::size_t>(line) * GamateVideo::kWidth, GamateVideo::kWidth));
  }

  // ---- members ----
  std::vector<std::uint8_t> bios_;
  Link link_{*this};
  Cpu cpu_;
  devices::GamateVideo video_;
  devices::Ay3891x ay_;
  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
  std::vector<std::uint8_t> cartridge_; // empty without one
  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint32_t> framebuffer_;
  SlowPanel panel_{static_cast<std::size_t>(GamateVideo::kWidth) * GamateVideo::kHeight, GamateVideo::kTones[0]};
  std::array<std::size_t, kButtons.size()> buttons_{};
  std::uint8_t buttons_pressed_ = 0xFF;
  bool four_in_one_ = false;
  bool card_open_ = false;
  bool card_written_ = false;
  int card_bits_ = 0;
  std::uint8_t upper_bank_ = 0;
  std::uint8_t lower_bank_ = 0;
  int timer_ = 0;
  bool interrupt_ = false;

  ByteSpanDomain ram_domain_;
  ByteSpanDomain vram_domain_;
  ByteSpanDomain cartridge_domain_;
  ByteSpanDomain bios_domain_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class GamateFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "gamate",
        "",
        "Gamate",
        "Gamate",
        "Vitrine contributors",
        "Bit Corporation's handheld of 1990, a rival to the Game Boy with its games on cards: a "
        "160 by 150 screen in four tones and stereo sound.",
        "Bit Corporation",
        1990};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "NCR 65CX02 (6502), 2.2165 MHz",
                                             "liquid crystal, 160x150 dots, four tones", "AY-3-8910, stereo",
                                             "1K RAM, 16K video RAM", "cartridges"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("bios", "BIOS",
                      "The 1990 version is UMC's, the 1994 one Bit Corporation's. Some games sound a little different.",
                      "umc", {{"umc", "UMC ICASC00002 (1990)"}, {"bit", "BIT ICASC00001 (1994)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"gamate.bios",
         "Gamate BIOS: the UMC ICASC00002 or the BIT ICASC00001",
         true,
         {{"ea449dc607601f9a68d855ad6ab53800d2e99297", kBiosSize, "gamate_bios_umc.bin"},
          {"4e9dfbfe916ca485530ef4221593ab68738e2217", kBiosSize, "gamate_bios_bit.bin"}}},
        {"gamate.bios_umc",
         "Gamate BIOS, UMC ICASC00002 (what the BIOS setting asks for)",
         false,
         {{"ea449dc607601f9a68d855ad6ab53800d2e99297", kBiosSize, "gamate_bios_umc.bin"}}},
        {"gamate.bios_bit",
         "Gamate BIOS, BIT ICASC00001 (what the BIOS setting asks for)",
         false,
         {{"4e9dfbfe916ca485530ef4221593ab68738e2217", kBiosSize, "gamate_bios_bit.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "Z, Pad1 A"},
            {"P1 B", "X, Pad1 B"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Gamate>(params);
  }
};

} // namespace

const emu::CoreFactory& gamate_factory() {
  static const GamateFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
