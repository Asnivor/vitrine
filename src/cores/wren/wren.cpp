// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/misc/wren.cpp, commit 774a180df2b6ef9c53e48337792256817c50f768 (BSD-3-Clause,
// copyright-holders: Nigel Barnes): the memory's banks, the ports, the interrupts, the picture's attributes and the
// colours.

// The Wren Executive, a portable of 1984: a Z80 at 6 MHz with CP/M Plus, an amber screen and two disk drives. Its ROM
// draws windows and text on a 6845 with two video memories and characters that a program can change.
//
// The banks are of 64K, by port &00; &F000 to &FFFF is bank 0's in all of them:
//   0 to 3   RAM
//   4        the second ROM at &0000
//   8 to 15  the first ROM at &0000, the colours at &4000, the screen at &8000, the characters at &C000
//
// See docs/wren.md.

#include "cores/wren/wren.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/calendar.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/wren/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8279/i8279.h"
#include "devices/io/mc68681/mc68681.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/video/crtc6845/crtc6845.h"

#include <algorithm>
#include <array>
#include <bit>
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

using namespace vitrine::emu;

constexpr int kClockHz = 6'000'000;
constexpr int kLineCycles = 384; // 96 characters
constexpr int kFrameCycles = 312 * kLineCycles;
constexpr int kKeyboardDivider = 8; // the 8279 and the ADC: 750 kHz
constexpr int kDeviceCycles = 24;
constexpr int kConversionCycles = 70 * kKeyboardDivider;
constexpr int kDmaCycles = 4;

// The picture in dots of 12 MHz, eight for every four cycles.
constexpr int kDotsPerStep = 8;
constexpr int kStepCycles = 4;
constexpr int kFirstStep = 11; // from the horizontal pulse's start
constexpr int kSteps = 88;
constexpr int kWidth = kSteps * kDotsPerStep;
constexpr int kFirstLine = 24; // from the vertical pulse's
constexpr int kHeight = 288;
constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::size_t kBankSize = 0x10000;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::uint16_t kRomSpace = 0x4000;
constexpr std::uint16_t kScreenBase = 0x8000;
constexpr std::uint16_t kCharacterBase = 0xC000;
constexpr std::uint16_t kCharacterEnd = 0xD000;
constexpr std::uint16_t kCommonBase = 0xF000;
constexpr int kSecondRomBank = 4;
constexpr int kVideoBanks = 8;
constexpr int kRamBanks = 4;

// Port &01, the picture's.
constexpr int kFlashOff = 0x01;
constexpr int kHide = 0x02;
constexpr int kFortyColumns = 0x04;
constexpr int kBitmap = 0x08;
constexpr int kNoDoubleHeight = 0x10;
constexpr int kDisplayOn = 0x20;

// Port &05, the drives' and where their DMA goes.
constexpr int kDmaBank = 0x0F;
constexpr int kFirstSide = 0x10;
constexpr int kDrivesOff = 0x20;
constexpr int kDriveB = 0x40;
constexpr int kToDisk = 0x80;

// The lines that interrupt, the first of them first. The vectors are two bytes apart, from &F0.
constexpr int kKeyboardLine = 1;
constexpr int kDiskLine = 3;
constexpr int kClockLine = 4;
constexpr int kSerialLine = 6;
constexpr int kFirstVector = 0xF0;

constexpr int kPaddleCentre = 0x80;

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
};
constexpr std::array<Rom, 2> kRoms = {
    {{"wren.u105", "Wren ROM, U105", "3412cd8b3a03f68d564a2da04ec3fc7d68cb6b99"},
     {"wren.u120", "Wren ROM, U120", "d979c33c1607fbf7048f46ef22e2030935f9eb59"}}};

// The controller's bus is upside down, and so are the bytes on a disk. Some images have them as the disk does and others as
// the processor sees them. CP/M's directory, on the third track, tells which: a free entry is E5h to the processor.
std::vector<std::uint8_t> as_on_disk(std::span<const std::uint8_t> image) {
  constexpr std::size_t kTrack = 10 * 512;
  constexpr std::size_t kDirectory = 2 * kTrack;
  constexpr std::uint8_t kFree = 0xE5;
  std::vector<std::uint8_t> bytes(image.begin(), image.end());
  if (image.size() < kDirectory + kTrack) {
    return bytes;
  }
  const auto directory = image.subspan(kDirectory, kTrack);
  if (std::ranges::count(directory, kFree) > std::ranges::count(directory, static_cast<std::uint8_t>(~kFree))) {
    std::ranges::transform(bytes, bytes.begin(), [](std::uint8_t byte) { return static_cast<std::uint8_t>(~byte); });
  }
  return bytes;
}

FluxStationSetup disk_setup() {
  static constexpr devices::DiskGeometry kGeometry{40, 1, 10, 512, 1, 24};
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"img", "dsk", "td0", "imd", "hfe"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view name) {
    const bool sectors = name.ends_with("img") || name.ends_with("dsk");
    return sectors ? devices::load_disk_image(as_on_disk(image), &kGeometry) : devices::load_disk_image(image, &kGeometry);
  };
  setup.written_as = "img";
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy525Pc360; };
  return setup;
}

class Wren;

struct Link {
  Wren* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Wren final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class devices::Crtc6845<Wren>;
  using Crtc = devices::Crtc6845<Wren>;

public:
  explicit Wren(const CoreCreateParams& params)
      : MachineBase("Wren", kClockHz, kFrameCycles), cpu_(Link{this}), crtc_(Crtc::Type::Type2, *this),
        serial_(kClockHz), keyboard_(controller_, wren::keyboard_rows()), disks_(disk_setup()),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(bank_, address, value); }) {
    const auto& sync = params.sync_settings;
    for (std::size_t index = 0; index < kRoms.size(); ++index) {
      const auto rom = params.firmware ? params.firmware(kRoms[index].id) : std::nullopt;
      if (!rom || rom->size() != kRomSize) {
        throw std::runtime_error(std::string("The Wren needs its firmware (") + kRoms[index].id +
                                 "): see the firmware manager.");
      }
      std::ranges::copy(*rom, rom_.begin() + static_cast<std::ptrdiff_t>(index * kRomSize));
    }
    ram_.resize(sync.get_string("ram") == "256" ? kBankSize * kRamBanks : kBankSize);
    picture_.assign(static_cast<std::size_t>(kWidth) * kHeight, kBlack);
    shown_ = picture_;
    const auto start = Calendar::from_text(sync.get_string("clock"));
    start_ = start ? *start : Calendar{};

    for (const char* paddle : {"Left Paddle X", "Left Paddle Y", "Right Paddle X", "Right Paddle Y", "Left Paddle Z",
                               "Right Paddle Z"}) {
      paddle_axes_[paddle_count_] = controller_.add_axis(paddle, {0, 255, kPaddleCentre}, "Paddles");
      ++paddle_count_;
    }
    paddles_.fill(kPaddleCentre);
    add_power_buttons();
    disks_.controller().set_1793(true); // a WD2791: with READY tied high and its bus upside down
    disks_.controller().set_inverted_bus(true);
    disks_.attach(bay_);
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.init_variable(kClockHz / 4, kClockHz);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(screen_domain_);
    add_domain(colour_domain_);
    add_domain(character_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(disks_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    sample(input);
    while (frame_cycle_ < kFrameCycles) {
      if (clock_ % kDeviceCycles == 0) {
        run_devices();
      }
      if (clock_ % kStepCycles == 0) {
        run_picture();
      }
      if (held_cycles_ > 0) {
        --held_cycles_;
      } else {
        cpu_.FlagI = interrupts_ != 0;
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    disks_.catch_up(clock_);
    sound_.end_frame(synth_, kFrameCycles);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {shown_.data(), kWidth, kHeight, kWidth, kWidth, kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    const std::string& monitor = settings.get_string("monitor");
    for (std::size_t colour = 0; colour < colours_.size(); ++colour) {
      const bool red = (colour & 1) != 0;
      const bool green = (colour & 2) != 0;
      const bool blue = (colour & 4) != 0;
      const double light = (red ? 0.299 : 0.0) + (green ? 0.587 : 0.0) + (blue ? 0.114 : 0.0);
      const auto mix = [&](double r, double g, double b) {
        const auto level = [](double part) { return static_cast<std::uint32_t>(part * 255.0 + 0.5); };
        return kBlack | (level(r) << 16) | (level(g) << 8) | level(b);
      };
      colours_[colour] = monitor == "colour" ? mix(red ? 1.0 : 0.0, green ? 1.0 : 0.0, blue ? 1.0 : 0.0)
                                             : mix(light, 0.7 * light, 0.05 * light);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("wren", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("colour_ram", std::span(colour_ram_));
      archive.sync_array("screen", std::span(screen_));
      archive.sync_array("characters", std::span(characters_));
      archive.sync("bank", bank_);
      archive.sync("picture_mode", picture_mode_);
      archive.sync("relays", relays_);
      archive.sync("drive_mode", drive_mode_);
      archive.sync("dma_address", dma_address_);
      archive.sync("held_cycles", held_cycles_);
      archive.sync("interrupts", interrupts_);
      archive.sync_array("paddles", std::span(paddles_));
      archive.sync("converted", converted_);
      archive.sync("converting", converting_);
      archive.sync("conversion_end", conversion_end_);
      archive.sync("beam_step", beam_step_);
      archive.sync("beam_line", beam_line_);
      archive.sync("half_character", half_character_);
      archive.sync("double_height", double_height_);
      archive.sync("last_colour", last_colour_);
      archive.sync("last_pattern", last_pattern_);
      archive.sync_array("picture", std::span(picture_));
      archive.sync_array("shown", std::span(shown_));
      cpu_.sync_state(archive);
      crtc_.sync_state(archive);
      sound_.sync_state(archive);
      keys_.sync_state(archive);
      serial_.sync_state(archive);
      time_.sync_state(archive);
      disks_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    colour_ram_.fill(0);
    screen_.fill(0);
    characters_.fill(0);
    crtc_.hard_reset();
    time_.set_time(start_.year % 100, start_.month, start_.day, start_.weekday + 1, start_.hour,
                   start_.minute, start_.second);
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    sound_.update(synth_, frame_cycle_);
    sound_.reset();
    serial_.reset();
    keys_.reset();
    disks_.catch_up(clock_);
    disks_.controller().reset();
    bank_ = kVideoBanks;
    picture_mode_ = 0;
    relays_ = 0;
    dma_address_ = 0;
    held_cycles_ = 0;
    converting_ = false;
    printer_.strobe(false);
    write_drives(0);
    update_interrupts();
  }

  // ---- time ----
  void sample(const InputFrame& input) {
    keyboard_.sample(input);
    std::array<std::uint8_t, devices::I8279::kRows> rows{};
    for (std::size_t row = 0; row < rows.size(); ++row) {
      rows[row] = static_cast<std::uint8_t>(keyboard_.line(row));
    }
    // Both keys pull their pin low.
    keys_.set_keys(rows, keyboard_.line(wren::kShiftLine) == 0, keyboard_.line(wren::kControlLine) == 0);
    for (std::size_t paddle = 0; paddle < paddles_.size(); ++paddle) {
      paddles_[paddle] = static_cast<std::uint8_t>(std::clamp(input.axis(paddle_axes_[paddle]), 0, 255));
    }
  }

  void run_devices() {
    constexpr int kMicroseconds = kDeviceCycles / (kClockHz / 1'000'000);
    keys_.run_to(clock_ / kKeyboardDivider);
    serial_.run_to(clock_);
    if (const int character = serial_.take_sent(devices::Mc68681::kChannelA); character >= 0) {
      printer_.print(static_cast<std::uint8_t>(character)); // a printer on the serial socket
    }
    static_cast<void>(serial_.take_sent(devices::Mc68681::kChannelB)); // the modem's
    time_.advance(kMicroseconds);
    if (disks_.controller().busy()) {
      run_disks();
    }
    update_interrupts();
  }
  // The controller has no register for its data: a byte that is ready takes the bus from the processor.
  void run_disks() {
    disks_.catch_up(clock_);
    if (!disks_.controller().drq()) {
      return;
    }
    constexpr int kData = 3;
    const int bank = drive_mode_ & kDmaBank;
    if ((drive_mode_ & kToDisk) != 0) {
      disks_.controller().write(kData, read_bank(bank, dma_address_));
    } else {
      poke(bank, dma_address_, disks_.controller().read(kData));
    }
    ++dma_address_;
    held_cycles_ += kDmaCycles;
  }

  void update_interrupts() {
    interrupts_ = (keys_.irq() ? 1 << kKeyboardLine : 0) | (disks_.controller().intrq() ? 1 << kDiskLine : 0) |
                  (time_.irq() ? 1 << kClockLine : 0) | (serial_.irq() ? 1 << kSerialLine : 0);
  }
  [[nodiscard]] std::uint8_t vector() const {
    constexpr int kLowest = 7;
    const int line = interrupts_ != 0 ? std::countr_zero(static_cast<unsigned>(interrupts_)) : kLowest;
    return static_cast<std::uint8_t>(kFirstVector + 2 * line);
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return read_bank(bank_, address); }
  [[nodiscard]] std::uint8_t read_bank(int bank, std::uint16_t address) const {
    if (address >= kCommonBase) {
      return ram_[address];
    }
    if (bank < kRamBanks) {
      const std::size_t at = static_cast<std::size_t>(bank) * kBankSize + address;
      return at < ram_.size() ? ram_[at] : 0xFF;
    }
    if (address < kRomSpace) {
      const std::size_t first = bank == kSecondRomBank ? kRomSize : 0;
      return (bank >= kVideoBanks || bank == kSecondRomBank) && address < kRomSize ? rom_[first + address] : 0;
    }
    if (bank < kVideoBanks || address >= kCharacterEnd) {
      return 0xFF;
    }
    if (address >= kCharacterBase) {
      return characters_[static_cast<std::size_t>(address) - kCharacterBase];
    }
    return address >= kScreenBase ? screen_[static_cast<std::size_t>(address) - kScreenBase]
                                  : colour_ram_[static_cast<std::size_t>(address) - kRomSpace];
  }
  void poke(int bank, std::uint16_t address, std::uint8_t value) {
    if (address >= kCommonBase) {
      ram_[address] = value;
    } else if (bank < kRamBanks) {
      const std::size_t at = static_cast<std::size_t>(bank) * kBankSize + address;
      if (at < ram_.size()) {
        ram_[at] = value;
      }
    } else if (bank >= kVideoBanks && address >= kRomSpace && address < kCharacterEnd) {
      if (address >= kCharacterBase) {
        characters_[static_cast<std::size_t>(address) - kCharacterBase] = value;
      } else if (address >= kScreenBase) {
        screen_[static_cast<std::size_t>(address) - kScreenBase] = value;
      } else {
        colour_ram_[static_cast<std::size_t>(address) - kRomSpace] = value;
      }
    }
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint8_t port) {
    if (port >= 0x30 && port < 0x40) {
      serial_.run_to(clock_);
      const std::uint8_t value = serial_.read(port & 0x0F);
      update_interrupts();
      return value;
    }
    switch (port) {
    case 0x08:
    case 0x09: {
      constexpr std::uint8_t kPrinterReady = 0x0C; // selected, no acknowledgement; neither busy nor out of paper
      printer_.strobe(false);
      return kPrinterReady;
    }
    case 0x18:
    case 0x19:
      if (converting_ && clock_ >= conversion_end_) {
        converting_ = false;
        converted_ = paddle();
      }
      return converted_;
    case 0x1A: {
      polled_ = true;
      const std::uint8_t value = keys_.read_data();
      update_interrupts();
      return value;
    }
    case 0x1B:
      polled_ = true;
      return keys_.read_status();
    case 0x1C: {
      const std::uint8_t value = time_.read();
      update_interrupts();
      return value;
    }
    case 0x1E:
      return crtc_.status_read();
    case 0x1F:
      return static_cast<std::uint8_t>(crtc_.read_data());
    case 0x20:
    case 0x22:
    case 0x24:
    case 0x26:
      return static_cast<std::uint8_t>(sound_.read());
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B: {
      disks_.catch_up(clock_);
      const std::uint8_t value = disks_.controller().read(port & 3);
      update_interrupts();
      return value;
    }
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port >= 0x30 && port < 0x40) {
      serial_.run_to(clock_);
      serial_.write(port & 0x0F, value);
      update_interrupts();
      return;
    }
    switch (port) {
    case 0x00:
      bank_ = value & 0x0F;
      break;
    case 0x01:
      picture_mode_ = value;
      break;
    case 0x04:
      relays_ = value;
      break;
    case 0x05:
      write_drives(value);
      break;
    case 0x06:
      dma_address_ = static_cast<std::uint16_t>((dma_address_ & 0x00FF) | (value << 8));
      break;
    case 0x07:
      dma_address_ = static_cast<std::uint16_t>((dma_address_ & 0xFF00) | value);
      break;
    case 0x08:
    case 0x09:
      printer_.data(value);
      printer_.strobe(true);
      break;
    case 0x18:
    case 0x19:
      converting_ = true;
      conversion_end_ = clock_ + kConversionCycles;
      break;
    case 0x1A:
      keys_.write_data(value);
      break;
    case 0x1B:
      keys_.write_command(value);
      update_interrupts();
      break;
    case 0x1C:
      time_.write(value);
      break;
    case 0x1D:
      time_.set_address(value);
      break;
    case 0x1E:
      crtc_.write_index(value);
      break;
    case 0x1F:
      crtc_.write_data(value);
      break;
    case 0x20:
    case 0x22:
    case 0x24:
    case 0x26:
      sound_.update(synth_, frame_cycle_);
      sound_.write(value);
      break;
    case 0x21:
    case 0x23:
    case 0x25:
    case 0x27:
      sound_.select_register(value);
      break;
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B:
      disks_.catch_up(clock_);
      disks_.controller().write(port & 3, value);
      update_interrupts();
      break;
    default:
      break;
    }
  }

  // The serial chip's output pins 5 to 7 choose the paddle.
  [[nodiscard]] std::uint8_t paddle() const {
    const std::size_t channel = serial_.outputs() >> 5;
    return channel < paddles_.size() ? paddles_[channel] : std::uint8_t{0xFF};
  }

  void write_drives(std::uint8_t value) {
    disks_.catch_up(clock_);
    drive_mode_ = value;
    const bool on = (value & kDrivesOff) == 0;
    const int drive = (value & kDriveB) != 0 ? 1 : 0;
    disks_.controller().select(drive, (value & kFirstSide) != 0 ? 0 : 1, true);
    disks_.drive(0).motor_on = on && drive == 0;
    disks_.drive(1).motor_on = on && drive == 1;
  }

  // ---- the picture ----
  void crtc_hsync_on() {
    beam_step_ = -1;
    ++beam_line_;
    double_height_ = 0;
    last_colour_ = 0;
    last_pattern_ = 0;
  }
  void crtc_hsync_off() {}
  void crtc_vsync_on() {
    constexpr int kLeastLines = 100; // before the ROM has set the chip it makes a field out of a few characters
    if (beam_line_ > kLeastLines) {
      shown_ = picture_;
      std::ranges::fill(picture_, kBlack);
    }
    beam_line_ = 0;
  }
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  // A character of 80 columns, half of one of 40.
  void run_picture() {
    const bool wide = (picture_mode_ & kFortyColumns) != 0;
    half_character_ = wide && !half_character_;
    const bool next = !wide || half_character_;
    if (next) {
      crtc_.clock();
    }
    ++beam_step_;
    if (!crtc_.disptmg() || (picture_mode_ & kDisplayOn) == 0) {
      return;
    }
    if (next) {
      read_cell();
    }
    const int x = beam_step_ - kFirstStep;
    const int y = beam_line_ - kFirstLine;
    if (x < 0 || x >= kSteps || y < 0 || y >= kHeight) {
      return;
    }
    const std::uint32_t ink = colours_[(last_colour_ >> 4) & 7u];
    const std::uint32_t paper = colours_[last_colour_ & 7u];
    auto* at = picture_.data() + static_cast<std::ptrdiff_t>(y) * kWidth + static_cast<std::ptrdiff_t>(x) * kDotsPerStep;
    const int first = wide && !half_character_ ? kDotsPerStep / 2 : 0;
    for (int dot = 0; dot < kDotsPerStep; ++dot) {
      const int place = wide ? first + dot / 2 : dot;
      at[dot] = ((last_pattern_ >> (7 - place)) & 1) != 0 ? ink : paper;
    }
  }
  void read_cell() {
    constexpr std::size_t kVideoMask = 0x3FFF;
    constexpr int kBitmapRow = 10; // the raster lines are 1K apart
    const auto raster = static_cast<std::size_t>(crtc_.ra());
    const auto cell = static_cast<std::size_t>(crtc_.vma());
    if ((picture_mode_ & kBitmap) != 0) {
      const std::size_t at = (cell + (raster << kBitmapRow)) & kVideoMask;
      last_colour_ = colour_ram_[at];
      last_pattern_ = screen_[at];
      return;
    }
    const std::size_t at = cell & kVideoMask;
    constexpr std::uint8_t kControlCode = 0xFF;
    if ((picture_mode_ & kNoDoubleHeight) == 0 && colour_ram_[at] == kControlCode) {
      // The rest of the line is of double height, or no longer; the cell itself shows the one before, or nothing.
      constexpr int kClearCell = 0x20;
      double_height_ = screen_[at];
      if ((double_height_ & kClearCell) != 0) {
        last_pattern_ = 0;
      }
    } else {
      constexpr int kDoubled = 0x10;
      last_colour_ = colour_ram_[at];
      const std::size_t line =
          (double_height_ & kDoubled) != 0 ? (double_height_ & 0x0Fu) + raster / 2 : (raster & 0x0F);
      last_pattern_ = characters_[((static_cast<std::size_t>(screen_[at]) << 4) | line) & (kCharacterSize - 1)];
    }
    constexpr int kFlashes = 0x08;
    constexpr int kHidden = 0x80;
    if (crtc_.cudisp()) {
      last_pattern_ = 0xFF;
    } else if (((picture_mode_ & kFlashOff) != 0 && (last_colour_ & kFlashes) != 0) ||
               ((picture_mode_ & kHide) != 0 && (last_colour_ & kHidden) != 0)) {
      last_pattern_ = 0;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"wren"}; }

  static constexpr std::size_t kVideoSize = 0x4000;
  static constexpr std::size_t kCharacterSize = 0x1000;
  static constexpr std::size_t kPaddles = 6;

  Cpu cpu_;
  Crtc crtc_;
  devices::Ay3891x sound_;
  devices::I8279 keys_;
  devices::Mc68681 serial_;
  devices::Mc146818 time_;
  MatrixKeyboard keyboard_;
  FluxStation disks_;
  ParallelPrinter printer_;
  SlotBay bay_;
  Calendar start_;

  std::array<std::uint8_t, kRoms.size() * kRomSize> rom_{};
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kVideoSize> colour_ram_{};
  std::array<std::uint8_t, kVideoSize> screen_{};
  std::array<std::uint8_t, kCharacterSize> characters_{};
  std::array<std::uint32_t, 8> colours_{};
  std::vector<std::uint32_t> picture_;
  std::vector<std::uint32_t> shown_; // the last whole one

  int bank_ = kVideoBanks;
  std::uint8_t picture_mode_ = 0;
  std::uint8_t relays_ = 0; // of the telephone's line; nothing is on it
  std::uint8_t drive_mode_ = 0;
  std::uint16_t dma_address_ = 0;
  int held_cycles_ = 0;
  int interrupts_ = 0;

  std::size_t paddle_count_ = 0;
  std::array<std::size_t, kPaddles> paddle_axes_{};
  std::array<std::uint8_t, kPaddles> paddles_{};
  std::uint8_t converted_ = 0;
  bool converting_ = false;
  std::int64_t conversion_end_ = 0;

  int beam_step_ = 0;
  int beam_line_ = 0;
  bool half_character_ = false;
  std::uint8_t double_height_ = 0; // the line's last control code
  std::uint8_t last_colour_ = 0;
  std::uint8_t last_pattern_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Video RAM", std::span<std::uint8_t>(screen_)};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span<std::uint8_t>(colour_ram_)};
  ByteSpanDomain character_domain_{"Characters", std::span<std::uint8_t>(characters_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(machine_->bank_, address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
std::uint8_t Link::FetchDB() { return machine_->vector(); }

class WrenFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"wren",
                                "",
                                "Wren",
                                "Wren Executive",
                                "Vitrine contributors",
                                "A British portable of 1984 with an amber screen, two disk drives and CP/M Plus. It came "
                                "with a desktop, a word processor, a spreadsheet and BBC BASIC.",
                                "Thorn EMI",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80B, 6 MHz", "Motorola MC6845, 80x24 or 64x16 characters, 640x256, amber or eight colours",
         "General Instrument AY-3-8912", "64K or 256K, 36K video, 16K ROM", "5.25-inch disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "There was one.", "wren", {{"wren", "Wren Executive"}});
      schema.add_enum("ram", "Memory", "The machine as sold had 64K beside its 36K for the picture.", "64",
                      {{"64", "64K"}, {"256", "256K"}});
      schema.add_string("clock", "Clock set to",
                        "The date and time that the clock chip starts with, as \"YYYY-MM-DD HH:MM:SS\". It is never "
                        "taken from your PC, so that a session repeats itself.",
                        "1984-06-01 09:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8912's volume.", 75, 0, 100);
      schema.add_enum("monitor", "Monitor", "The machine's own screen, or a colour monitor on its socket.", "amber",
                      {{"amber", "Its own, amber"}, {"colour", "A colour monitor"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : kRoms) {
        list.push_back({rom.id, rom.label, true, {{rom.sha1, kRomSize, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(wren::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Wren>(params);
  }
};

} // namespace

const emu::CoreFactory& wren_factory() {
  static const WrenFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
