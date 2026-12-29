// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Watara's Supervision (1992), a rival of the Game Boy at half its price, sold under many names (Quickshot, Hartung,
// Travell Mate). A 65C02 at 4 MHz and one chip that does the rest: the screen (devices/video/svision_lcd), the sound
// (devices/sound/svision_sound), a timer, copies to the video RAM and the cartridge's banks.
//
//   0000-1FFF  8K of RAM
//   2000-3FFF  the chip's registers
//   4000-5FFF  8K of video RAM
//   8000-BFFF  a 16K bank of the cartridge
//   C000-FFFF  the cartridge's last 16K
//
// The NMI comes every 65,536 clocks, 61.04 times a second, from a prescaler that has nothing to do with the screen's
// scan. That is the frame here.
//
// Written from Kevin Horton's measurements ("Supervision Reverse Engineering Notes", V4.00, 2011). The banks of the
// one 512K cartridge, and which bits of 2026h let which interrupt through, are from Potator (memorymap.c, The
// Unlicense).

#include "cores/svision/svision.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/svision_sound/svision_sound.h"
#include "devices/video/svision_lcd/svision_lcd.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::SvisionLcd;
using devices::SvisionSound;

constexpr int kClockHz = 4'000'000;
constexpr int kFrameCycles = 65'536;

constexpr std::size_t kRamSize = 0x2000;
constexpr std::size_t kRegisterSize = 0x2000;
constexpr std::size_t kVideoRamSize = 0x2000;
constexpr std::size_t kBankSize = 0x4000;
constexpr std::size_t kSmallestCartridge = 0x4000;
constexpr std::size_t kLargestCartridge = 0x80000;
constexpr std::size_t kLargestStandard = 0x20000; // what the chip's own three bank bits reach
constexpr std::uint8_t kEmptyCartridge = 0xEA;    // NOP. (The real machine has no power without a cartridge.)

constexpr std::uint16_t kRamEnd = 0x2000;
constexpr std::uint16_t kRegistersEnd = 0x4000;
constexpr std::uint16_t kVideoRamEnd = 0x6000;
constexpr std::uint16_t kUnusedEnd = 0x8000;
constexpr std::uint16_t kBankEnd = 0xC000;

// The registers, from 2000h.
constexpr std::uint16_t kScreen = 0x0000; // the size and the scroll; again at 0004h
constexpr std::uint16_t kCopySourceLow = 0x0008;
constexpr std::uint16_t kCopySourceHigh = 0x0009;
constexpr std::uint16_t kCopyTargetLow = 0x000A;
constexpr std::uint16_t kCopyTargetHigh = 0x000B;
constexpr std::uint16_t kCopyLength = 0x000C; // in sixteens of bytes; 0 stands for 256
constexpr std::uint16_t kCopyStart = 0x000D;
constexpr std::uint16_t kChannels = 0x0010;
constexpr std::uint16_t kSample = 0x0018;
constexpr std::uint16_t kKeys = 0x0020;
constexpr std::uint16_t kLinkDirection = 0x0021; // a bit that is set is an input, which floats high
constexpr std::uint16_t kLinkData = 0x0022;
constexpr std::uint16_t kTimer = 0x0023;
constexpr std::uint16_t kTimerAcknowledge = 0x0024;
constexpr std::uint16_t kSampleAcknowledge = 0x0025;
constexpr std::uint16_t kControl = 0x0026;
constexpr std::uint16_t kInterruptStatus = 0x0027;
constexpr std::uint16_t kNoise = 0x0028; // again at 002Ch

// The system control register, 2026h. Its top three bits are the bank at 8000h.
constexpr std::uint8_t kEnableNmi = 0x01;
constexpr std::uint8_t kEnableTimerIrq = 0x02;
constexpr std::uint8_t kEnableSampleIrq = 0x04;
constexpr std::uint8_t kDisplayOn = 0x08;
constexpr std::uint8_t kTimerSlow = 0x10; // the timer counts every 16,384 clocks, not every 256

constexpr std::uint8_t kCopyGo = 0x80;
constexpr int kCopyClocks = 6; // the copy moves a byte in five clocks of six; the processor has the sixth

constexpr std::array<const char*, 8> kControls = {"P1 Up", "P1 Down", "P1 Left",   "P1 Right",
                                                  "P1 A",  "P1 B",    "P1 Select", "P1 Start"};
// The key register's bits for the same order (active low in the register).
constexpr std::array<std::uint8_t, 8> kControlBits = {0x08, 0x04, 0x02, 0x01, 0x20, 0x10, 0x40, 0x80};

class Svision;

struct Link {
  Svision& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

using Cpu = devices::M6502<Link>;

class Svision final : public MachineBase {
  friend struct Link;

public:
  explicit Svision(const CoreCreateParams& params)
      : MachineBase("Supervision", kClockHz, kFrameCycles), cpu_(link_, devices::M6502Variant::Wdc65C02),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, devices::M6502Variant::Wdc65C02),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"sv", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_cartridge(image, restored);
            }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    for (std::size_t index = 0; index < kControls.size(); ++index) {
      buttons_[index] = controller_.add_button(kControls[index], "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_ram_domain_);
    add_domain(register_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    pressed_ = 0;
    for (std::size_t index = 0; index < kControls.size(); ++index) {
      if (input.pressed(buttons_[index])) {
        pressed_ = static_cast<std::uint8_t>(pressed_ | kControlBits[index]);
      }
    }
    if (nmi_pending_) {
      cpu_.set_nmi(true);
      nmi_high_ = true;
      nmi_pending_ = false;
    }
    while (frame_cycle_ < kFrameCycles) {
      if (!chip_has_bus()) {
        debug_.tick();
        if (nmi_high_) { // the edge is latched by the clock above
          cpu_.set_nmi(false);
          nmi_high_ = false;
        }
      }
      tick_timer();
      lcd_.tick(vram_);
      const auto sound = sound_.tick(synth_, frame_cycle_,
                                     [this](std::uint16_t address, int bank) { return sample_byte(address, bank); });
      sample_fetch_ = sound.fetched;
      if (sound.finished) {
        sample_finished_ = true;
        check_irq();
      }
      advance_clock(1);
    }
    sound_.length_tick();
    if ((regs_[kControl] & kEnableNmi) != 0) {
      nmi_pending_ = true;
    }
    lcd_.render(framebuffer_);
    panel_.follow(framebuffer_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {panel_.data(),      SvisionLcd::kWidth, SvisionLcd::kHeight,
            SvisionLcd::kWidth, SvisionLcd::kWidth, SvisionLcd::kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    panel_.set_slow(settings.get_bool("slow_lcd"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    bool panel_kept = true;
    archive.section("svision", 2, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      lcd_.sync_state(archive);
      sound_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_ram", std::span(vram_));
      archive.sync_array("registers", std::span(regs_));
      archive.sync("timer", timer_);
      archive.sync("timer_prescaler", timer_prescaler_);
      archive.sync("timer_expired", timer_expired_);
      archive.sync("sample_finished", sample_finished_);
      archive.sync("sample_fetch", sample_fetch_);
      archive.sync("nmi_pending", nmi_pending_);
      archive.sync("nmi_high", nmi_high_);
      archive.sync("copy_source", copy_source_);
      archive.sync("copy_target", copy_target_);
      archive.sync("copy_left", copy_left_);
      archive.sync("copy_clock", copy_clock_);
      panel_kept = archive.section_version() >= 2;
      if (panel_kept) {
        panel_.sync_state(archive);
      }
    });
    if (archive.is_reading()) {
      lcd_.render(framebuffer_);
      if (!panel_kept) {
        panel_.show(framebuffer_);
      }
    }
  }

  // ---- the processor's bus (Link and the sound device's sample reader) ----
  std::uint8_t read_cpu(std::uint16_t address) {
    debug_.ram_access(address, false);
    return read_with_side_effects(address);
  }
  void write_cpu(std::uint16_t address, std::uint8_t value) {
    debug_.ram_access(address, true);
    write_with_side_effects(address, value);
  }
  // The chip fetches samples by itself, with a bank of its own at 8000h.
  [[nodiscard]] std::uint8_t sample_byte(std::uint16_t address, int bank) const {
    if (address >= kUnusedEnd && address < kBankEnd && !cartridge_.empty()) {
      return cartridge_[(static_cast<std::size_t>(bank) * kBankSize + (address & 0x3FFF)) % cartridge_.size()];
    }
    return peek(address);
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    vram_.fill(0);
    regs_.fill(0);
    lcd_.reset();
    sound_.reset();
    clear_hardware();
    cpu_.power_on();
    cpu_.set_irq(false);
    lcd_.render(framebuffer_);
    panel_.show(framebuffer_);
  }
  void reset_line() override {
    regs_.fill(0);
    lcd_.reset();
    sound_.reset();
    clear_hardware();
    cpu_.reset();
    cpu_.set_irq(false);
    lcd_.render(framebuffer_);
  }
  void clear_hardware() {
    timer_ = 0;
    timer_prescaler_ = 0;
    timer_expired_ = false;
    sample_finished_ = false;
    sample_fetch_ = false;
    nmi_pending_ = false;
    nmi_high_ = false;
    copy_source_ = 0;
    copy_target_ = 0;
    copy_left_ = 0;
    copy_clock_ = 0;
    pressed_ = 0;
  }

  // ---- the cartridge ----
  static void check_cartridge(std::span<const std::uint8_t> image) {
    if (image.empty() || image.size() < kSmallestCartridge || image.size() > kLargestCartridge ||
        (image.size() % kBankSize) != 0) {
      throw std::runtime_error("A Supervision cartridge is 16K to 512K, in banks of 16K.");
    }
  }
  void set_cartridge(std::span<const std::uint8_t> image, bool restored) {
    cartridge_.assign(image.begin(), image.end());
    cartridge_domain_.rebind(std::span(cartridge_));
    if (!restored) {
      power_on(); // a cartridge goes in with the power off, and starts by itself
    }
  }
  [[nodiscard]] std::size_t bank_offset() const {
    // The one cartridge over 128K (Journey to the West) takes four more bank bits from the link port's pins.
    const std::size_t bank = cartridge_.size() > kLargestStandard
                                 ? static_cast<std::size_t>(((regs_[kControl] >> 5) & 1) | (link_pins() << 1))
                                 : static_cast<std::size_t>(regs_[kControl] >> 5);
    return bank * kBankSize % cartridge_.size();
  }
  // The link port's four pins with nothing plugged in.
  [[nodiscard]] int link_pins() const { return (regs_[kLinkDirection] | regs_[kLinkData]) & 0x0F; }

  // ---- memory ----
  [[nodiscard]] std::uint8_t read_with_side_effects(std::uint16_t address) {
    return address >= kRamEnd && address < kRegistersEnd ? read_register(static_cast<std::uint16_t>(address - kRamEnd))
                                                         : peek(address);
  }
  void write_with_side_effects(std::uint16_t address, std::uint8_t value) {
    if (address < kRamEnd) {
      ram_[address] = value;
      return;
    }
    if (address < kRegistersEnd) {
      write_register(static_cast<std::uint16_t>(address - kRamEnd), value);
      return;
    }
    if (address < kVideoRamEnd) {
      vram_[static_cast<std::size_t>(address - kRegistersEnd)] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamEnd) {
      return ram_[address];
    }
    if (address < kRegistersEnd) {
      return regs_[address - kRamEnd];
    }
    if (address < kVideoRamEnd) {
      return vram_[static_cast<std::size_t>(address - kRegistersEnd)];
    }
    if (address < kUnusedEnd) {
      return static_cast<std::uint8_t>(address >> 8); // nothing there: the bus keeps the address's last byte
    }
    if (cartridge_.empty()) {
      return kEmptyCartridge;
    }
    if (address < kBankEnd) {
      return cartridge_[bank_offset() + (address & 0x3FFF)];
    }
    return cartridge_[cartridge_.size() - kBankSize + (address - kBankEnd)];
  }
  void poke(std::uint16_t address, std::uint8_t value) { write_with_side_effects(address, value); }

  // ---- the registers at 2000h ----
  [[nodiscard]] std::uint8_t read_register(std::uint16_t offset) {
    switch (offset) {
    case kKeys:
      polled_ = true;
      return static_cast<std::uint8_t>(~pressed_);
    case kLinkDirection:
    case kLinkData:
      return static_cast<std::uint8_t>(0x20 | link_pins());
    case kTimer:
      return static_cast<std::uint8_t>(timer_);
    case kTimerAcknowledge:
      timer_expired_ = false;
      check_irq();
      break;
    case kSampleAcknowledge:
      sample_finished_ = false;
      check_irq();
      break;
    case kInterruptStatus:
      return static_cast<std::uint8_t>((timer_expired_ ? 1 : 0) | (sample_finished_ ? 2 : 0));
    default:
      break;
    }
    return regs_[offset];
  }
  void write_register(std::uint16_t offset, std::uint8_t value) {
    regs_[offset] = value;
    if (offset < kScreen + 8) {
      lcd_.write_register(offset & 3, value);
    } else if (offset >= kChannels && offset < kChannels + 8) {
      sound_.write_channel((offset >> 2) & 1, offset & 3, value);
    } else if (offset >= kSample && offset < kSample + 5) {
      sound_.write_sample(offset - kSample, value);
    } else if (offset >= kNoise && offset < kNoise + 8) {
      if ((offset & 3) != 3) {
        sound_.write_noise(offset & 3, value);
      }
    } else {
      write_control(offset, value);
    }
  }
  void write_control(std::uint16_t offset, std::uint8_t value) {
    switch (offset) {
    case kCopySourceLow:
      copy_source_ = static_cast<std::uint16_t>((copy_source_ & 0xFF00) | value);
      break;
    case kCopySourceHigh:
      copy_source_ = static_cast<std::uint16_t>((copy_source_ & 0x00FF) | (value << 8));
      break;
    case kCopyTargetLow:
      copy_target_ = static_cast<std::uint16_t>((copy_target_ & 0xFF00) | value);
      break;
    case kCopyTargetHigh:
      copy_target_ = static_cast<std::uint16_t>((copy_target_ & 0x00FF) | (value << 8));
      break;
    case kCopyStart:
      if ((value & kCopyGo) != 0) {
        // The chip counts in the registers themselves, so a second start goes on from here with the longest length.
        copy_left_ = (regs_[kCopyLength] != 0 ? regs_[kCopyLength] : 0x100) * 16;
        copy_clock_ = 0;
        regs_[kCopyLength] = 0;
      }
      break;
    case kTimer:
      timer_ = value;
      timer_prescaler_ = 0;
      if (value == 0) {
        timer_expired_ = true;
        check_irq();
      }
      break;
    case kControl:
      lcd_.set_display_on((value & kDisplayOn) != 0);
      lcd_.restart();
      check_irq();
      break;
    default:
      break;
    }
  }

  // True when the chip takes this clock from the processor: to fetch a byte of a sample, or to copy one to the video
  // RAM.
  bool chip_has_bus() {
    if (sample_fetch_) {
      sample_fetch_ = false;
      return true;
    }
    if (copy_left_ == 0) {
      return false;
    }
    if (++copy_clock_ == kCopyClocks) {
      copy_clock_ = 0;
      return false;
    }
    // Only the video RAM can be written so. With another target the real chip fails, and spoils RAM as it does.
    if (copy_target_ >= kRegistersEnd && copy_target_ < kVideoRamEnd) {
      vram_[static_cast<std::size_t>(copy_target_ - kRegistersEnd)] = read_with_side_effects(copy_source_);
    }
    copy_source_ = static_cast<std::uint16_t>(copy_source_ + 1);
    copy_target_ = static_cast<std::uint16_t>(copy_target_ + 1);
    --copy_left_;
    return true;
  }

  // ---- the interrupts and the timer ----
  void check_irq() {
    const bool timer = timer_expired_ && (regs_[kControl] & kEnableTimerIrq) != 0;
    const bool sample = sample_finished_ && (regs_[kControl] & kEnableSampleIrq) != 0;
    cpu_.set_irq(timer || sample);
  }
  void tick_timer() {
    if (timer_ == 0 || ++timer_prescaler_ < ((regs_[kControl] & kTimerSlow) != 0 ? 0x4000 : 0x100)) {
      return;
    }
    timer_prescaler_ = 0;
    if (--timer_ == 0) {
      timer_expired_ = true;
      check_irq();
    }
  }

  Link link_{*this};
  Cpu cpu_;
  M6502Debug<Cpu> debug_;
  devices::SvisionLcd lcd_;
  devices::SvisionSound sound_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kVideoRamSize> vram_{};
  std::array<std::uint8_t, kRegisterSize> regs_{};
  std::vector<std::uint8_t> cartridge_;
  SlowPanel panel_{static_cast<std::size_t>(SvisionLcd::kWidth) * SvisionLcd::kHeight, SvisionLcd::kGreys[0]};
  std::vector<std::uint32_t> framebuffer_ = std::vector<std::uint32_t>(
      static_cast<std::size_t>(SvisionLcd::kWidth) * SvisionLcd::kHeight, SvisionLcd::kGreys[0]);
  std::array<std::size_t, kControls.size()> buttons_{};

  int timer_ = 0;
  int timer_prescaler_ = 0;
  bool timer_expired_ = false;
  bool sample_finished_ = false;
  bool sample_fetch_ = false; // the chip has the bus for the next clock
  bool nmi_pending_ = false;
  bool nmi_high_ = false;
  std::uint16_t copy_source_ = 0;
  std::uint16_t copy_target_ = 0;
  int copy_left_ = 0;
  int copy_clock_ = 0;
  std::uint8_t pressed_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain video_ram_domain_{"Video RAM", std::span(vram_)};
  ByteSpanDomain register_domain_{"Registers", std::span(regs_), false};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read_cpu(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write_cpu(address, value); }

class SvisionFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "svision",
        "",
        "Supervision",
        "Supervision",
        "Vitrine contributors",
        "Watara's cheap rival to the Game Boy, sold under several names, with a 160 by 160 screen in four greys "
        "and stereo sound.",
        "Watara",
        1992};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "WDC W65C02S (a CMOS 6502), 4 MHz", "liquid crystal display of 160 by 160 dots, four greys",
         "two tone channels, noise and sampled sound", "8K RAM, 8K video RAM", "cartridges of 16K to 512K"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      schema.add_int("volume", "Volume", "", 100, 0, 100);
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
            {"P1 A", "Z, Pad1 A"},
            {"P1 B", "X, Pad1 B"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Svision>(params);
  }
};

} // namespace

const emu::CoreFactory& svision_factory() {
  static const SvisionFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
