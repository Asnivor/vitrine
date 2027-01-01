// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/ (cpu/cpu.cpp, cpu/io.cpp, cpu/rtc.cpp, apu/, psg/, system/)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// SNK's Neo Geo Pocket of 1998 and the Neo Geo Pocket Color of 1999: a TLCS-900/H and a Z80 in one chip, with the
// video chip of an arcade maker.
//
//   000000h  the chip's registers; what SNK added is from 80h on
//   004000h  12K of RAM, which a battery keeps
//   007000h  4K more, which is the Z80's memory as well
//   008000h  the video chip's 16K
//   200000h  the cartridge's flash, and a second chip's at 800000h
//   FF0000h  the console's program, 64K
//
// Time is in clocks of 6.144 MHz. See docs/ngp.md.

#include "cores/ngp/ngp.h"

#include "common/sha1.h"
#include "cores/ngp/cartridge.h"
#include "cores/shared/calendar.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "cores/shared/tlcs900_debug.h"
#include "devices/cpu/tlcs900h/tlcs900h.h"
#include "devices/cpu/z80/z80.h"
#include "devices/soc/tmp95c061/tmp95c061.h"
#include "devices/sound/t6w28/t6w28.h"
#include "devices/video/k1ge/k1ge.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::K1ge;
using devices::K1geKind;
using devices::T6w28;
using devices::Tlcs900Access;
using devices::Tmp95c061;
using ngp::Cartridge;

struct Model {
  const char* value;
  const char* name;
  K1geKind kind;
  const char* firmware;
  std::uint32_t boot_picture; // where its program shows its name
  int panel_speed;            // sixteenths of its way that a dot goes in a picture
};
constexpr std::array<Model, 2> kModels = {
    {{"mono", "Neo Geo Pocket", K1geKind::K1ge, "ngp.bios", 0x4618, 9},
     {"color", "Neo Geo Pocket Color", K1geKind::K2ge, "ngp.color_bios", 0x530C, 13}}};

const Model& model_of(const std::string& value) {
  const auto found =
      std::find_if(kModels.begin(), kModels.end(), [&](const Model& model) { return model.value == value; });
  return found != kModels.end() ? *found : kModels[1];
}

struct Contact {
  const char* control;
  const char* binding;
};
// In the order of the bits at B0h.
constexpr std::array<Contact, 7> kContacts = {{{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
                                               {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                               {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                               {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                               {"P1 A", "Z, Pad1 A"},
                                               {"P1 B", "X, Pad1 B"},
                                               {"P1 Option", "Return, Pad1 Start"}}};
constexpr Contact kPowerContact = {"Console Power", "Backspace, Pad1 Back"};

constexpr int kClockHz = 6'144'000;
constexpr int kFrameClocks = K1ge::kLineClocks * K1ge::kLines;
constexpr std::uint32_t kOpaque = 0xFF000000;
constexpr std::size_t kBiosSize = 0x10000;
constexpr std::uint32_t kBios = 0xFF0000;
constexpr std::uint32_t kBeenOn = 0x6C7A; // two bytes; the console's program never leaves nought there
constexpr std::uint32_t kRam = 0x4000, kSoundRam = 0x7000, kVideo = 0x8000, kVideoEnd = 0xC000;
constexpr int kFirstYear = 1991; // of a clock with two digits
constexpr int kLastYear = kFirstYear + 99;

constexpr std::uint8_t to_bcd(unsigned value) { return static_cast<std::uint8_t>(value / 10 % 10 << 4 | value % 10); }
constexpr std::uint8_t from_bcd(unsigned value) { return static_cast<std::uint8_t>((value >> 4) * 10 + (value & 15)); }

// The processor's 16 MB as it sees them.
class AddressSpace final : public MemoryDomain {
public:
  static constexpr std::uint32_t kSize = 0x1000000;
  using Peek = std::function<std::uint8_t(std::uint32_t)>;
  using Poke = std::function<void(std::uint32_t, std::uint8_t)>;

  AddressSpace(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return kSize; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint32_t>(address % kSize));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    poke_(static_cast<std::uint32_t>(address % kSize), value);
  }

private:
  Peek peek_;
  Poke poke_;
};

class Console;

// The Z80's side of the machine.
struct SoundLink {
  Console* console_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t /*port*/) { return 0; }
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using SoundCpu = devices::Z80<SoundLink>;

class Console final : public MachineBase {
  using Cpu = devices::Tlcs900h<Console>;

public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, kClockHz, kFrameClocks), model_(model), cpu_(*this), z80_(SoundLink{this}),
        video_(model.kind),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"ngp", "ngc", "ngpc", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, clock_, [this](std::uint32_t address) { return look(address); }),
        bus_([this](std::uint32_t address) { return look(address); },
             [this](std::uint32_t address, std::uint8_t value) { tlcs900_write(address, value); }) {
    const auto bios = params.firmware ? params.firmware(model.firmware) : std::nullopt;
    if (!bios || bios->size() != kBiosSize) {
      throw std::runtime_error(std::string("The ") + model.name + " needs its console's ROM, of 64K.");
    }
    bios_ = *bios;
    if (constexpr std::uint8_t kLoad = 0xF1, kReturn = 0x0E;
        !params.sync_settings.get_bool("boot_picture") && bios_[model.boot_picture] == kLoad) {
      bios_[model.boot_picture] = kReturn;
    }
    prepare_memory(params.sync_settings.get_string("language"));
    clock_start_ = Calendar::from_text(params.sync_settings.get_string("clock_start")).value_or(Calendar{});
    if (clock_start_.year < kFirstYear || clock_start_.year > kLastYear) {
      throw std::runtime_error("The Neo Geo Pocket's clock setting must be a date and time from 1991: "
                               "YYYY-MM-DD HH:MM:SS.");
    }
    battery_low_ = params.sync_settings.get_string("battery") == "low";
    for (unsigned channel = 0; channel < kChannels; ++channel) {
      chip_.set_analog(channel, battery_low_ ? kLowBattery : kFullBattery);
    }
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, "Controls");
    }
    power_contact_ = controller_.add_button(kPowerContact.control, "Console");
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({});
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    if (std::exchange(starts_, false)) {
      find_start();
    }
    keys_ = 0;
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      keys_ = static_cast<std::uint8_t>(keys_ | (input.pressed(contacts_[index]) ? 1U << index : 0U));
    }
    power_pressed_ = input.pressed(power_contact_);
    update_power_pin();
    while (!picture_done_) {
      if (chip_.serve(cpu_)) {
        entered_ = true;
      } else if (cpu_.halted()) {
        constexpr int kHaltClocks = 16;
        wake_up();
        tlcs900_step(kHaltClocks);
      } else {
        if (cpu_.at_instruction()) {
          debug_.instruction(cpu_.pc() & 0xFFFFFF, std::exchange(entered_, false));
        }
        cpu_.step();
      }
    }
    picture_done_ = false;
    take_picture();
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), K1ge::kWidth, K1ge::kHeight, K1ge::kWidth, K1ge::kWidth, K1ge::kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    slow_ = settings.get_bool("slow_lcd");
    make_colours(settings.get_bool("lcd_colours"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ngp", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      z80_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      calendar_.sync_state(archive);
      archive.sync("second", second_);
      archive.sync("divider", divider_);
      archive.sync("clock_runs", clock_runs_);
      archive.sync("mailbox", mailbox_);
      archive.sync_array("latches", std::span(latches_));
      archive.sync("no_partner", no_partner_);
      archive.sync("nmi_wanted", nmi_wanted_);
      archive.sync("keys", keys_);
      archive.sync("power_pressed", power_pressed_);
      archive.sync("starts", starts_);
      archive.sync("waking", waking_);
      archive.sync("woken", woken_);
      archive.sync("z80_runs", z80_runs_);
      archive.sync("z80_time", z80_time_);
      archive.sync("sound_bus_taken", sound_bus_taken_);
      archive.sync("tones", tones_);
      archive.sync("dac_left", dac_.left);
      archive.sync("dac_right", dac_.right);
      archive.sync("sound_ticks", sound_ticks_);
      archive.sync("left", level_.left);
      archive.sync("right", level_.right);
      archive.sync_array("pixels", std::span(pixels_));
    });
  }

  // ---- the processor's side (devices::Tlcs900h) ----
  Tlcs900Access tlcs900_access(std::uint32_t address) {
    constexpr std::uint32_t kRegistersEnd = 0x100;
    sound_bus_taken_ = address >= kSoundRam && address < kVideo;
    if (address < kRegistersEnd) {
      return {false, 2};
    }
    if (address >= kBios || (address >= kRam && address < kVideoEnd)) {
      return {true, 2};
    }
    return chip_.access(chip_.select(address));
  }
  std::uint8_t tlcs900_read(std::uint32_t address) {
    if (address < 0x100) {
      return read_register(address);
    }
    if (const int chip = flash_at(address); chip >= 0) {
      return cartridge_.read(chip, address);
    }
    return look(address);
  }
  void tlcs900_write(std::uint32_t address, std::uint8_t value) {
    if (address < 0x100) {
      write_register(address, value);
    } else if (address >= kRam && address < kVideo) {
      ram_[address - kRam] = value;
    } else if (address >= kVideo && address < kVideoEnd) {
      video_.write(address, value, cpu_.pc() >= kBios);
    } else if (const int chip = flash_at(address); chip >= 0) {
      cartridge_.write(chip, address, value);
    }
  }
  void tlcs900_step(int clocks) {
    clocks <<= divider_;
    advance_clock(clocks);
    chip_.step(clocks);
    count_time(clocks);
    video_.step(clocks, *this);
    if (chip_.take_to3()) {
      z80_.FlagI = true;
    }
    run_sound(clocks);
  }

  // ---- the video chip's side (devices::K1ge) ----
  void k1ge_line_blank(bool level) { chip_.set_pin(Tmp95c061::Pin::Ti0, level); }
  void k1ge_picture_blank(bool level) { chip_.set_pin(Tmp95c061::Pin::Int4, level); }
  void k1ge_line() {
    if (waking_ > 0 && --waking_ == 0) {
      update_power_pin();
    }
  }
  void k1ge_picture() { picture_done_ = true; }

  // ---- the Z80's side ----
  [[nodiscard]] std::uint8_t z80_read(std::uint16_t address) const {
    if (address < kSoundRamSize) {
      return ram_[kSoundRam - kRam + address];
    }
    return address == kMailbox ? mailbox_ : 0;
  }
  void z80_write(std::uint16_t address, std::uint8_t value) {
    constexpr std::uint16_t kRight = 0x4000, kLeft = 0x4001, kCall = 0xC000;
    if (address < kSoundRamSize) {
      ram_[kSoundRam - kRam + address] = value;
      return;
    }
    switch (address) {
    case kRight:
      return sound_.write_right(value);
    case kLeft:
      return sound_.write_left(value);
    case kMailbox:
      mailbox_ = value;
      return;
    case kCall:
      return chip_.set_pin(Tmp95c061::Pin::Int5, true);
    default:
      return;
    }
  }
  void z80_out(std::uint16_t port) {
    if ((port & 0xFF) == 0xFF) {
      z80_.FlagI = false;
      chip_.set_pin(Tmp95c061::Pin::Int5, false);
    }
  }

private:
  static constexpr unsigned kChannels = 4;
  static constexpr unsigned kFullBattery = 1023; // under 528 the console doesn't start
  static constexpr unsigned kLowBattery = 527;
  static constexpr std::uint16_t kSoundRamSize = 0x1000, kMailbox = 0x8000;
  static constexpr int kZ80Clocks = 2;

  // ---- power ----
  // What the console's program keeps of its owner's answers, so that it doesn't ask at the first start: the language,
  // black and white for games without colours, no alarm, their sum, and that there are any.
  void prepare_memory(const std::string& language) {
    if (language == "ask") {
      return;
    }
    const auto keep = [this](std::uint32_t address, std::uint8_t value) { first_ram_[address - kRam] = value; };
    constexpr std::uint8_t kNoAlarm = 0xDC;
    const std::uint8_t tongue = language == "english" ? 1 : 0;
    keep(kBeenOn, 0xA5);
    keep(kBeenOn + 1, 0xA5);
    keep(0x6C24, 0x0A);
    keep(0x6C25, kNoAlarm);
    keep(0x6F87, tongue);
    keep(0x6C14, static_cast<std::uint8_t>(kNoAlarm + tongue));
    keep(0x6E95, 0x50);
    keep(0x6E96, 0x4E);
    if (model_.kind != K1geKind::K1ge) {
      keep(0x6F91, 0x10); // there are colours, for games to look at: only a first start writes it
    }
  }

  // Not before the first frame: until then, the memory that the batteries have kept can come in.
  void find_start() {
    constexpr std::size_t kStart = 0xFF00, kShutDown = 0xFE00;
    constexpr std::uint32_t kStack = 0x6C00;
    constexpr unsigned kXsp = 0xFC;
    const bool been_on = ram_[kBeenOn - kRam] != 0;
    const std::size_t vector = been_on ? kShutDown : kStart;
    cpu_.power_on(bios_[vector] | static_cast<std::uint32_t>(bios_[vector + 1]) << 8 |
                  static_cast<std::uint32_t>(bios_[vector + 2]) << 16);
    if (been_on) { // it tidies up after a cartridge that was pulled out
      cpu_.set_reg(kXsp, kStack);
    }
  }
  void power_on() override {
    starts_ = true;
    find_start();
    chip_.power_on();
    video_.power_on();
    sound_.power_on();
    cartridge_.power_on();
    chip_.set_pin(Tmp95c061::Pin::Ti0, true);
    chip_.set_pin(Tmp95c061::Pin::Int4, true);
    calendar_ = clock_start_;
    second_ = 0;
    constexpr std::uint8_t kSlowest = 4;
    divider_ = kSlowest;
    clock_runs_ = false;
    mailbox_ = 0;
    latches_ = {};
    no_partner_ = false;
    nmi_wanted_ = false;
    waking_ = 0;
    woken_ = false;
    entered_ = false;
    stop_z80();
    tones_ = false;
    dac_ = {};
    sound_ticks_ = 0;
  }
  // There is no reset button: the batteries come out and go in again.
  void reset_line() override { power_on(); }

  // With its batteries in, the console prepares itself and waits for its power button, which we press for the user
  // that one time.
  void wake_up() {
    constexpr int kHeldLines = 6000; // half a second
    if (!woken_ && cpu_.pc() >= kBios) {
      woken_ = true;
      waking_ = kHeldLines;
      update_power_pin();
    }
  }
  [[nodiscard]] bool power_down() const { return power_pressed_ || waking_ > 0; }
  void update_power_pin() { chip_.set_pin(Tmp95c061::Pin::Nmi, !power_down()); }

  void insert(std::span<const std::uint8_t> image) {
    batteries_.remove();
    cartridge_.remove();
    if (!image.empty()) {
      cartridge_.insert(image);
      batteries_.add(sha1_hex(std::as_bytes(image)), cartridge_.data(), cartridge_.original());
    }
    batteries_.add(std::string("console ") + model_.value, ram_, first_ram_);
    cartridge_domain_.rebind(cartridge_.data());
  }

  // ---- the bus ----
  [[nodiscard]] int flash_at(std::uint32_t address) const {
    if (address >= kBios || address < kVideoEnd) {
      return Tmp95c061::kNoSelect;
    }
    const int select = chip_.select(address);
    return select < 2 ? select : Tmp95c061::kNoSelect; // the other two go nowhere
  }
  [[nodiscard]] std::uint8_t look(std::uint32_t address) const {
    if (address >= kBios) {
      return bios_[address - kBios];
    }
    if (address >= kRam && address < kVideo) {
      return ram_[address - kRam];
    }
    if (address >= kVideo && address < kVideoEnd) {
      return video_.read(address);
    }
    if (address < 0x80) {
      return chip_.look(address);
    }
    if (address < 0x100) {
      return look_register(address);
    }
    const int chip = flash_at(address);
    return chip >= 0 ? cartridge_.look(chip, address) : std::uint8_t{0};
  }

  std::uint8_t read_register(std::uint32_t address) {
    if (address < 0x80) {
      return chip_.read(address);
    }
    if (address == 0xB0) {
      polled_ = true;
    }
    return look_register(address);
  }
  [[nodiscard]] std::uint8_t look_register(std::uint32_t address) const {
    switch (address) {
    case 0x80:
      return divider_;
    case 0x90:
      return clock_runs_ ? 1 : 0;
    case 0x91:
      return to_bcd(calendar_.year % 100U);
    case 0x92:
      return to_bcd(calendar_.month);
    case 0x93:
      return to_bcd(calendar_.day);
    case 0x94:
      return to_bcd(calendar_.hour);
    case 0x95:
      return to_bcd(calendar_.minute);
    case 0x96:
      return to_bcd(calendar_.second);
    case 0x97:
      return static_cast<std::uint8_t>((calendar_.weekday & 15) | (to_bcd(calendar_.year % 100U) & 3) << 4);
    case 0xB0:
      return pad();
    case 0xB1: // the power button's opposite; the small battery is good, and SNK Gals' Fighters wants bit 2
      return static_cast<std::uint8_t>((battery_low_ ? 0x04 : 0x06) | (power_down() ? 0 : 1));
    case 0xB2:
      return no_partner_ ? 1 : 0;
    case 0xB3:
      return nmi_wanted_ ? 4 : 0;
    case 0xB4:
    case 0xB5:
    case 0xB6:
    case 0xB7:
      return latches_[address - 0xB4];
    case 0xBC:
      return mailbox_;
    default:
      return 0;
    }
  }
  // The stick can't be pushed both ways at once.
  [[nodiscard]] std::uint8_t pad() const {
    constexpr unsigned kUpDown = 0x03, kLeftRight = 0x0C;
    unsigned keys = keys_;
    if ((keys & kUpDown) == kUpDown) {
      keys &= ~kUpDown;
    }
    if ((keys & kLeftRight) == kLeftRight) {
      keys &= ~kLeftRight;
    }
    return static_cast<std::uint8_t>(keys);
  }

  void write_register(std::uint32_t address, std::uint8_t value) {
    constexpr std::uint8_t kOn = 0x55, kOff = 0xAA;
    debug_.port_write(static_cast<std::uint16_t>(address), value);
    if (address < 0x80) {
      return chip_.write(address, value);
    }
    switch (address) {
    case 0x80:
      divider_ = value & 7;
      break;
    case 0x90:
      clock_runs_ = (value & 1) != 0;
      break;
    case 0x91:
      calendar_.year = static_cast<std::uint16_t>(from_bcd(value) + (from_bcd(value) < kFirstYear % 100 ? 2000 : 1900));
      break;
    case 0x92:
      calendar_.month = from_bcd(value);
      break;
    case 0x93:
      calendar_.day = from_bcd(value);
      break;
    case 0x94:
      calendar_.hour = from_bcd(value);
      break;
    case 0x95:
      calendar_.minute = from_bcd(value);
      break;
    case 0x96:
      calendar_.second = from_bcd(value);
      break;
    case 0x97:
      calendar_.weekday = value & 15;
      break;
    case 0xA0:
      sound_.write_right(value);
      break;
    case 0xA1:
      sound_.write_left(value);
      break;
    case 0xA2:
      dac_.right = value;
      break;
    case 0xA3:
      dac_.left = value;
      break;
    case 0xB2:
      no_partner_ = (value & 1) != 0;
      break;
    case 0xB3:
      nmi_wanted_ = (value & 4) != 0;
      chip_.set_nmi_enabled(nmi_wanted_);
      break;
    case 0xB4:
    case 0xB5:
    case 0xB6:
    case 0xB7:
      latches_[address - 0xB4] = value;
      break;
    case 0xB8:
      if (value == kOn || value == kOff) {
        tones_ = value == kOn;
      }
      break;
    case 0xB9:
      if (value == kOn || value == kOff) {
        stop_z80();
        z80_runs_ = value == kOn;
      }
      break;
    case 0xBA:
      z80_.SetNonMaskableInterrupt(true);
      z80_.SetNonMaskableInterrupt(false);
      break;
    case 0xBC:
      mailbox_ = value;
      break;
    default:
      break;
    }
  }

  void count_time(int clocks) {
    second_ += clocks;
    if (second_ >= kClockHz) {
      second_ -= kClockHz;
      if (clock_runs_) {
        calendar_.count_second();
      }
    }
  }

  // ---- sound ----
  void stop_z80() {
    z80_runs_ = false;
    z80_time_ = 0;
    z80_.ResetLine();
    z80_.FlagI = false;
    z80_.SetNonMaskableInterrupt(false);
  }
  void run_sound(int clocks) {
    if (z80_runs_ && !sound_bus_taken_) { // it waits while the other processor is at its memory
      z80_time_ += clocks;
      while (z80_time_ >= kZ80Clocks) {
        z80_time_ -= kZ80Clocks;
        z80_.ExecuteOne();
      }
    }
    sound_ticks_ += clocks;
    while (sound_ticks_ >= T6w28::kTickClocks) {
      sound_ticks_ -= T6w28::kTickClocks;
      sound_.tick();
      put_level(frame_cycle_ - sound_ticks_);
    }
  }
  // Either the chip or the two converters.
  void put_level(int when) {
    constexpr int kStep = T6w28::kLoudest * 4 / 255;
    constexpr int kWhole = 100;
    const T6w28::Level wanted = tones_ ? sound_.level() : T6w28::Level{dac_.left * kStep, dac_.right * kStep};
    const T6w28::Level level{wanted.left * volume_ / kWhole, wanted.right * volume_ / kWhole};
    if (level != level_) {
      synth_.add_delta(static_cast<std::uint32_t>(std::max(when, 0)), level.left - level_.left,
                       level.right - level_.right);
      level_ = level;
    }
  }

  // ---- the panel ----
  void make_colours(bool as_panel) {
    constexpr std::array<std::uint32_t, 8> kShades = {0xD8D6C4, 0xBFBDAC, 0xA5A494, 0x8B8A7D,
                                                      0x717066, 0x575750, 0x3F3F3A, 0x2A2A27};
    for (std::size_t value = 0; value < colours_.size(); ++value) {
      const auto red = static_cast<std::uint32_t>(value & 15);
      const auto green = static_cast<std::uint32_t>(value >> 4 & 15);
      const auto blue = static_cast<std::uint32_t>(value >> 8);
      if (model_.kind == K1geKind::K1ge) {
        const std::size_t grey = value & 7;
        const auto light = static_cast<std::uint32_t>((7 - grey) * 255 / 7);
        colours_[value] = kOpaque | (as_panel ? kShades[grey] : light * 0x010101);
      } else if (!as_panel) {
        colours_[value] = kOpaque | (red << 16 | green << 8 | blue) * 0x11;
      } else { // each lets some of the others' light through
        colours_[value] = kOpaque | (red * 13 + green * 2 + blue) << 16 | (red + green * 13 + blue * 2) << 8 |
                          (red + green * 2 + blue * 13);
      }
    }
  }
  void take_picture() {
    const auto picture = video_.picture();
    for (std::size_t dot = 0; dot < K1ge::kDots; ++dot) {
      const std::uint32_t wanted = colours_[picture[dot]];
      pixels_[dot] = slow_ ? slow_dot(pixels_[dot], wanted, model_.panel_speed) : wanted;
    }
  }

  const Model& model_;
  std::vector<std::uint8_t> bios_;
  std::array<std::uint8_t, kVideo - kRam> ram_{};
  std::array<std::uint8_t, kVideo - kRam> first_ram_{}; // before anyone has used the console
  Cartridge cartridge_;
  Cpu cpu_;
  Tmp95c061 chip_;
  SoundCpu z80_;
  K1ge video_;
  T6w28 sound_;

  Calendar clock_start_;
  Calendar calendar_;
  std::int32_t second_ = 0;
  std::uint8_t divider_ = 0;
  bool clock_runs_ = false;
  std::uint8_t mailbox_ = 0;
  std::array<std::uint8_t, 4> latches_{}; // nobody knows what B4h to B7h do
  bool no_partner_ = false;               // for the link
  bool nmi_wanted_ = false;

  std::uint8_t keys_ = 0;
  bool power_pressed_ = false;
  bool starts_ = false;     // with the next frame
  std::int32_t waking_ = 0; // lines for which we hold the power button
  bool woken_ = false;
  bool picture_done_ = false;
  bool entered_ = false; // an interrupt, for the debugger

  bool z80_runs_ = false;
  std::int32_t z80_time_ = 0;
  bool sound_bus_taken_ = false;
  bool tones_ = false;
  T6w28::Level dac_{};
  std::int32_t sound_ticks_ = 0;
  T6w28::Level level_{};

  std::array<std::size_t, kContacts.size()> contacts_{};
  std::size_t power_contact_ = 0;
  bool battery_low_ = false;
  int volume_ = 75;
  bool slow_ = true;
  std::array<std::uint32_t, 4096> colours_{};
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(K1ge::kDots, kOpaque);

  CartridgeBatteries batteries_{"NeoGeoPocket"};
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  Tlcs900Debug<Cpu> debug_;
  AddressSpace bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"Video chip", video_.memory()};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}};
};

std::uint8_t SoundLink::FetchMemory(std::uint16_t address) { return console_->z80_read(address); }
std::uint8_t SoundLink::ReadMemory(std::uint16_t address) { return console_->z80_read(address); }
void SoundLink::WriteMemory(std::uint16_t address, std::uint8_t value) { console_->z80_write(address, value); }
void SoundLink::WriteHardware(std::uint16_t port, std::uint8_t /*value*/) { console_->z80_out(port); }

class NgpFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ngp",
                                "",
                                "Neo Geo Pocket",
                                "SNK Neo Geo Pocket and Neo Geo Pocket Color",
                                "Near and the ares team; Vitrine contributors",
                                "SNK's handheld of 1998, with a clicking joystick and pocket versions of its fighting "
                                "games, and its successor in colour.",
                                "SNK",
                                1998};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return model == "mono" ? emu::LcdDots::Light : emu::LcdDots::Dark;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "Toshiba TLCS-900/H, 6.144 MHz; Zilog Z80, 3.072 MHz, for the sound";
    static constexpr const char* kSound = "Toshiba T6W28: 3 square waves and noise in stereo; two 8-bit converters";
    static constexpr const char* kMemory = "12K, 4K shared with the Z80, 16K for the picture";
    static constexpr ModelParts kParts[] = {
        {"mono", kCpu, "SNK K1GE; liquid crystal display of 160 by 152 dots in 8 greys", kSound, kMemory, "cartridge"},
        {"color", kCpu, "SNK K2GE; thin-film display of 160 by 152 dots, 146 of 4096 colours", kSound, kMemory,
         "cartridge"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model",
                      "The Color plays everything. The first one shows greys, and most games for the Color play on it.",
                      "color", std::move(models));
      schema.add_enum("language", "Owner's language",
                      "What the console was told when it was new. Games for both languages go by it. With the last "
                      "choice the console asks at its first start, for the date as well.",
                      "english", {{"english", "English"}, {"japanese", "Japanese"}, {"ask", "Let the console ask"}});
      schema.add_enum("battery", "Battery", "The small battery's charge.", "full", {{"full", "Full"}, {"low", "Low"}});
      schema.add_bool("boot_picture", "Start-up picture", "The console shows its name before a game starts.", true);
      schema.add_string("clock_start", "Clock start",
                        "The date and time that the console's clock starts at, as YYYY-MM-DD HH:MM:SS, from the year "
                        "1991.",
                        "2000-01-01 12:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("lcd_colours", "Panel's colours", "Colours as the console's screen shows them, which are paler.",
                      true);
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
        {"ngp.bios",
         "Neo Geo Pocket ROM",
         true,
         {{"2f6429b68446536d8b03f35d02f1e98beb6460a0", kBiosSize, "ngp_bios.ngp", KnownDump::Status::Ideal}}},
        {"ngp.color_bios",
         "Neo Geo Pocket Color ROM",
         true,
         {{"edc13192054a59be49c6d55f83b70e2510968e86", kBiosSize, "ngpcbios.rom", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Contact& contact : kContacts) {
      keys[contact.control] = contact.binding;
    }
    keys[kPowerContact.control] = kPowerContact.binding;
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(model_of(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& ngp_factory() {
  static const NgpFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
