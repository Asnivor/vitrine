// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2026 sueyasu
// Derived from: fm11-emulator src/boards/MainBoard.h, Main6809Board.cpp and FloppyDevice.h @ 8e517dd
//   (github.com/sueyasu/fm11-emulator: the main board's registers and the 6809 card's memory management)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Both processors in step on one clock, the
//   timer, the DMA controller and the disks as chips of their own, savestates.

// Fujitsu's FM-11 of 1982, the business machine sold beside the FM-7: a 6809 card with up to a megabyte behind a page
// table, a second 6809 that draws (display.h), and disks of 320K or a megabyte. It has no BASIC in its ROM: it starts
// from a disk, with F-BASIC, OS-9 and others.
//
//   0000  RAM, in pages of 4K that a table of 16 contexts maps
//   5000  the boot ROM, until FD93 takes it away
//   7C00  a window on any other part of the RAM, if FD93 opens it
//   FC00  1K of RAM on the card, whatever the table says
//   FC80  the 128 bytes that the display processor sees too
//   FD00  the devices
//
// Or an 8088 card (card8088.h) runs it instead, with CP/M-86 and MS-DOS.
//
// Written with the facts of sueyasu's emulator and what the machine's own ROMs do. See docs/fm11.md.

#include "cores/fm11/fm11.h"

#include "cores/fm11/card8088.h"
#include "cores/fm11/display.h"
#include "cores/fm11/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/m6809_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/mc6840/mc6840.h"
#include "devices/io/mc6844/mc6844.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/fm11/fm11_raw.h"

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
using fm11::Display;

constexpr const char* kAd2 = "ad2";
constexpr const char* kEx = "ex";
constexpr const char* k6809 = "6809";
constexpr const char* k8088 = "8088";
constexpr const char* k2Hd = "2hd";

constexpr int kClockHz = 2'000'000; // E, of both 68B09Es
constexpr int kFrameCycles = kClockHz / 55;
constexpr int kLongestFrame = kFrameCycles * 5 / 4; // when the CRTC gives no sync
constexpr int kTickCycles = kClockHz / 50;          // the display processor's NMI
constexpr int kTimerHz = 19'200;                    // the clock on the timer's three inputs
constexpr int kSerialDivider = 13;                  // for the 8251's transmitter, about 9600 baud's sixteenfold
constexpr int kDiskCycles = 4;                      // how often busy disks are brought up to date

constexpr std::uint16_t kBootBase = 0x5000;
constexpr std::size_t kBootSize = 0x1000;
constexpr std::uint16_t kCardBase = 0xFC00;
constexpr std::size_t kCardSize = 0x400;
constexpr std::uint16_t kSharedBase = 0xFC80;
constexpr std::uint16_t kDeviceBase = 0xFD00;
constexpr std::uint16_t kDeviceEnd = 0xFE00;
constexpr std::uint16_t kResetVector = 0xFFFE;
constexpr std::uint16_t kWindowBase = 0x7C00;
constexpr std::uint16_t kWindowEnd = 0x8000;
constexpr int kPageBits = 12;
constexpr int kPages = 16;
constexpr int kContexts = 16;
constexpr int kNibble = 0x0F;

// The devices, from FD00.
enum Port {
  kKeyStatus = 0x00, // read; written, the cassette's and the printer's lines
  kKeyData = 0x01,   // read; written, the printer's data
  kIrqMask = 0x02,
  kIrqCauses = 0x03, // read; written, the buzzer
  kEvents = 0x04,
  kDisplayControl = 0x05,
  kSerialData = 0x06,
  kSerialControl = 0x07,
  kMiniDisk = 0x18,
  kMiniSide = 0x1C,
  kMiniDrive = 0x1D,
  kMiniUnused = 0x1E,
  kMiniRequests = 0x1F,
  kMessages = 0x20,
  kSwitches = 0x23,
  kMoreCauses = 0x2C,
  kLargeDisk = 0x30,
  kLargeSide = 0x34,
  kLargeDrive = 0x35,
  kLargeSense = 0x36,
  kLargeRequests = 0x37,
  kTimer = 0x38,
  kDma = 0x40,
  kDmaTaken = 0x57,
  kPageTable = 0x80,
  kContext = 0x90,
  kWindowBank = 0x91,
  kWindowOffset = 0x92,
  kMapControl = 0x93,
  kDmaBanks = 0x94,
  kPalette = 0x98,
  kLayers = 0xA0
};

// FD02's mask and FD03's causes.
constexpr std::uint8_t kKeysToMain = 0x80; // the keyboard is this processor's, not the display's
constexpr std::uint8_t kMiniDiskEnabled = 0x20;
constexpr std::uint8_t kTimerEnabled = 0x10;
constexpr std::uint8_t kSentEnabled = 0x02;
constexpr std::uint8_t kReceivedEnabled = 0x04;
constexpr std::uint8_t kSerialCause = 0x80;
constexpr std::uint8_t kKeyCause = 0x40;
constexpr std::uint8_t kLargeDiskCause = 0x20;
constexpr std::uint8_t kDmaCause = 0x10;
constexpr std::uint8_t kMiniDiskCause = 0x08;
constexpr std::uint8_t kTimerCause = 0x01;
constexpr std::uint8_t kPrinterReady = 0x06;
constexpr std::uint8_t kPrinterStrobe = 0x40;
constexpr std::uint8_t kBuzzerOn = 0x80;
// FD2C's mask, and its causes, which are low.
constexpr std::uint8_t kLargeDiskEnabled = 0x08;
constexpr std::uint8_t kLargeDiskLow = 0x40;
// The disks' own registers.
constexpr std::uint8_t kSide = 0x01;
constexpr std::uint8_t kDriveNumber = 0x03;
constexpr std::uint8_t kNoDrive = 0x40;
constexpr std::uint8_t kMotor = 0x80;         // of the mini disks
constexpr std::uint8_t kDoubleDensity = 0x40; // of the large ones
constexpr std::uint8_t kDiskReset = 0x80;
constexpr int kDiskData = 3;              // the controller's data register
constexpr std::uint8_t kFinished = 0x40;  // INTRQ
constexpr std::uint8_t kDataWaits = 0x80; // DRQ
constexpr std::uint8_t kLargeSenseIdle = 0xC0;
constexpr std::uint8_t kNotThere = 0x80; // the status of a controller with no drives: not ready
// The switches at the back (FD23) are low when on: where to start from, and the drive in the lowest two.
constexpr std::uint8_t kStartMini = 0xDF;
constexpr std::uint8_t kStartLarge = 0xBF;
// FD93.
constexpr std::uint8_t kPagesOn = 0x80;
constexpr std::uint8_t kWindowOn = 0x40;
constexpr std::uint8_t kBootAway = 0x01;

struct RomPart {
  const char* firmware;
  const char* label;
  std::size_t size;
  const char* sha1;
  bool required;
};
constexpr RomPart kBoot6809{"fm11.boot6809", "FM-11 boot ROM of the 6809 card", kBootSize,
                            "4aa30314994c256d37ee01d11ec2bf4df3bc8cde", true};
constexpr RomPart kUpperRom{"fm11.subsys", "FM-11 display ROM", Display::kUpperRomSize,
                            "cd508e3e8f79737afb4384ea4b278eddf0ce935d", true};
constexpr RomPart kLowerRom{"fm11.subsys_e", "FM-11AD2 display ROM extension", Display::kLowerRomSize,
                            "86a275c27bc99985bef7a51bdab2e47d68e31c6c", true};
constexpr RomPart kBoot8088{"fm11.boot8088", "FM-11 boot ROM of the 8088 card", kBootSize,
                            "f9bd95b3b8184d0e04fba9b50f273dbb8823be77", true};
constexpr RomPart kFont{"fm11.font", "FM-11 characters", Display::kFontSize, "63e161635b137568709d7201d5b8cb092e094246",
                        true};
constexpr RomPart kKanji{"fm11.kanji", "FM-11 level 1 kanji", Display::kKanjiSize,
                         "bf52d22b119d54410dad4949b0687bb0edf3e143", false};

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomPart& part) {
  auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
  if (data && data->size() == part.size) {
    return {data->begin(), data->end()};
  }
  if (part.required) {
    throw std::runtime_error(std::string("This machine needs its firmware (") + part.label +
                             "): see the firmware manager.");
  }
  return {};
}

void check_density(const devices::FluxDisk& disk, bool large) {
  if (devices::is_high_density(disk) != large) {
    throw devices::DiskFormatError(large
                                       ? "This is a 2D disk, and the machine has 2HD drives: change its drives in the "
                                         "machine's settings."
                                       : "This is a 2HD disk, and the machine has 2D drives: change its drives in the "
                                         "machine's settings.");
  }
}

devices::FluxDisk read_disk(std::span<const std::uint8_t> image, bool large) {
  devices::FluxDisk disk = devices::is_d88(image)                   ? devices::flux_from_d88(image)
                           : image.size() == devices::kSharp2DBytes ? devices::flux_from_2d(image)
                                                                    : devices::flux_from_fm11_raw(image);
  check_density(disk, large);
  return disk;
}

FluxStationSetup disk_setup(bool large, int drives) {
  FluxStationSetup setup;
  setup.drives = drives;
  setup.clock_hz = kClockHz;
  setup.extensions = {"d88", "d77", "img"};
  setup.written_as = "d88";
  setup.load = [large](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return read_disk(image, large);
  };
  setup.check = [large](const devices::FluxDisk& disk) { check_density(disk, large); };
  setup.profile = [large](const devices::FluxDisk* /*disk*/) {
    return large ? devices::FloppyDriveProfile::kFloppy2Hd : devices::FloppyDriveProfile::kFloppy525Pc360;
  };
  return setup;
}

class Fm11;

// The bus of one of the 6809s. Each instruction runs when its first cycle comes, and the cycles it took are then waited
// out, so both processors keep in step to within an instruction.
struct Bus6809 {
  Fm11& machine;
  bool of_display;
  int cycles = 0; // of the instruction under way

  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};

class Fm11 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6809<Bus6809>;
  friend struct Bus6809;

public:
  explicit Fm11(const CoreCreateParams& params)
      : MachineBase("Fujitsu FM-11", kClockHz, kFrameCycles),
        large_disks_(params.sync_settings.get_string("disks") == k2Hd),
        starts_8088_(params.sync_settings.get_string("cpu") == k8088),
        display_(kClockHz, params.sync_settings.get_string("monitor") == "400"), keyboard_(controller_),
        disks_(disk_setup(large_disks_, std::stoi(params.sync_settings.get_string("drives")))),
        ram_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("memory"))) * 1024),
        debug_(main_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { write(address, value); }) {
    // Of the two cards' ROMs, only the one that runs is needed.
    if (starts_8088_) {
      card_.load_rom(load_rom(params, kBoot8088));
    } else {
      const auto boot = load_rom(params, kBoot6809);
      std::copy(boot.begin(), boot.end(), boot_.begin());
    }
    const bool extended = params.sync_settings.get_string("model") == kAd2;
    display_.load_roms(load_rom(params, kUpperRom),
                       extended ? load_rom(params, kLowerRom) : std::vector<std::uint8_t>{}, load_rom(params, kFont),
                       load_rom(params, kKanji));
    disks_.controller().set_1791(true); // the MB8877A: a WD1793 with the drive's READY
    disks_.controller().set_high_density(large_disks_);

    add_power_buttons();
    disks_.attach(bay_);
    add_domain(ram_domain_);
    add_domain(starts_8088_ ? card_.unit().bus_domain() : bus_);
    add_domain(planes_domain_);
    add_domain(work_domain_);
    if (!starts_8088_) {
      add_domain(boot_domain_);
    }
    offer<MediaBay>(bay_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(disks_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    if (starts_8088_) {
      offer_debugger(card_.unit());
    } else {
      offer_debugger(debug_);
    }
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    return {display_.dots_per_second(), display_.dots_per_field()};
  }
  [[nodiscard]] VideoView video() const override { return display_.view(); }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    display_.set_drawing(flags.render_video);
    if (keyboard_.sample(input)) {
      display_.break_pressed();
    }
    bool field_over = false;
    while (!field_over && frame_cycle_ < kLongestFrame) {
      field_over = run_cycle();
    }
    disks_.catch_up(clock_);
    return end_frame(flags, frame_cycle_);
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("fm11", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("card_ram", std::span(card_ram_));
      archive.sync_array("pages", std::span(pages_));
      archive.sync("context", context_);
      archive.sync("window_bank", window_bank_);
      archive.sync("window_offset", window_offset_);
      archive.sync("map_control", map_control_);
      archive.sync("irq_mask", irq_mask_);
      archive.sync("more_mask", more_mask_);
      archive.sync("buzzer", buzzer_);
      archive.sync("layers", layers_);
      archive.sync("key", key_);
      archive.sync("key_waiting", key_waiting_);
      archive.sync("dma_ended", dma_ended_);
      archive.sync("dma_asks", dma_asks_);
      archive.sync_array("dma_banks", std::span(dma_banks_));
      archive.sync("disk_side", disk_side_);
      archive.sync("disk_drive", disk_drive_);
      archive.sync("tick_wait", tick_wait_);
      archive.sync("timer_owed", timer_owed_);
      archive.sync("timer_cycles", timer_cycles_);
      archive.sync("interrupted", interrupted_);
      archive.sync("main_cycles", main_bus_.cycles);
      archive.sync("display_cycles", display_bus_.cycles);
      main_.sync_state(archive);
      archive.section("display_cpu", 1, [&] { display_cpu_.sync_state(archive); });
      card_.sync_state(archive);
      display_.sync_state(archive);
      keyboard_.sync_state(archive);
      timer_.sync_state(archive);
      dma_.sync_state(archive);
      serial_.sync_state(archive);
      speaker_.sync_state(archive);
      printer_.sync_state(archive);
      disks_.sync_state(archive);
    });
  }

private:
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    card_ram_.fill(0);
    display_.power_on();
    main_.power_on();
    display_cpu_.power_on();
    card_.power_on();
    reset_line();
  }

  void reset_line() override {
    disks_.catch_up(clock_);
    pages_.fill(0);
    context_ = 0;
    window_bank_ = 0;
    window_offset_ = 0;
    map_control_ = 0;
    irq_mask_ = 0;
    more_mask_ = 0;
    buzzer_ = 0;
    layers_ = 0;
    key_ = 0;
    key_waiting_ = false;
    dma_ended_ = false;
    dma_asks_ = false;
    dma_banks_.fill(0);
    disk_side_ = 0;
    disk_drive_ = 0;
    tick_wait_ = kTickCycles;
    timer_owed_ = 0;
    timer_cycles_ = 0;
    display_.reset();
    keyboard_.reset();
    timer_.reset();
    dma_.reset();
    serial_.reset();
    disks_.controller().reset();
    select_disk();
    // The processor's vectors are in the card's RAM, where the boot ROM's last two bytes are put for the start.
    card_ram_[kResetVector - kCardBase] = boot_[kBootSize - 2];
    card_ram_[kResetVector - kCardBase + 1] = boot_[kBootSize - 1];
    main_bus_.cycles = 0;
    display_bus_.cycles = 0;
    main_.reset();
    display_cpu_.reset();
    card_.reset();
  }

  // ---- time ----
  // One cycle of E. True: a field of the picture is over.
  bool run_cycle() {
    advance_clock(1);
    const bool field = display_.clock();
    --tick_wait_;
    if (tick_wait_ == 0) {
      tick_wait_ = kTickCycles;
      tick();
    }
    ++timer_cycles_;
    timer_owed_ += kTimerHz;
    if (timer_owed_ >= kClockHz) {
      timer_owed_ -= kClockHz;
      catch_up_timer();
      for (int number = 0; number < devices::Mc6840::kTimers; ++number) {
        timer_.clock_input(number);
      }
      sound();
    }
    if (clock_ % kDiskCycles == 0 && disks_.controller().busy()) {
      run_disks();
    }
    if (reset_held_) {
      return field;
    }
    if (starts_8088_) {
      card_.run_cycle();
    } else {
      run_6809();
    }
    while (display_bus_.cycles == 0) {
      display_cpu_.halt = display_.halted();
      display_cpu_.irq = display_.irq();
      display_cpu_.firq = display_.firq();
      display_cpu_.step();
    }
    --display_bus_.cycles;
    return field;
  }

  void run_6809() {
    while (main_bus_.cycles == 0) {
      main_.irq = irq_causes() != 0;
      main_.firq = display_.events() != 0;
      main_.step();
    }
    --main_bus_.cycles;
  }

  // Fifty times a second: the display's NMI, and the keyboard's next code.
  void tick() {
    if (!display_.started()) {
      return;
    }
    display_cpu_.nmi = true;
    deliver_key();
  }

  void deliver_key() {
    const bool to_main = (irq_mask_ & kKeysToMain) != 0;
    if (to_main ? key_waiting_ : display_.key_waiting()) {
      return;
    }
    polled_ = true; // a key would be taken now
    if (!keyboard_.ready()) {
      return;
    }
    if (to_main) {
      key_ = keyboard_.take();
      key_waiting_ = true;
    } else {
      display_.give_key(keyboard_.take());
    }
  }

  void catch_up_timer() {
    timer_.advance(timer_cycles_);
    timer_cycles_ = 0;
  }

  // The timer's first output, let through by either processor.
  void sound() {
    const bool on = timer_.output(0) && ((buzzer_ & kBuzzerOn) != 0 || display_.buzzer());
    speaker_.set_level(synth_, sound_time(), on);
  }

  // ---- interrupts ----
  [[nodiscard]] std::uint8_t irq_causes() const {
    int causes = 0;
    const bool disk = disks_.controller().intrq();
    if (((irq_mask_ & kSentEnabled) != 0 && serial_.transmit_ready()) ||
        ((irq_mask_ & kReceivedEnabled) != 0 && serial_.receive_ready())) {
      causes |= kSerialCause;
    }
    if ((irq_mask_ & kKeysToMain) != 0 && key_waiting_) {
      causes |= kKeyCause;
    }
    if (disk && large_disks_ && (more_mask_ & kLargeDiskEnabled) != 0) {
      causes |= kLargeDiskCause;
    }
    if (disk && !large_disks_ && (irq_mask_ & kMiniDiskEnabled) != 0) {
      causes |= kMiniDiskCause;
    }
    if (dma_ended_ && (starts_8088_ || dma_.interrupt())) {
      causes |= kDmaCause;
    }
    if ((irq_mask_ & kTimerEnabled) != 0 && timer_.interrupt()) {
      causes |= kTimerCause;
    }
    return static_cast<std::uint8_t>(causes);
  }

  // ---- the 8088's card ----
  friend class fm11::Card8088<Fm11>;

  [[nodiscard]] std::span<std::uint8_t> memory() { return ram_; }
  // The DMA controller and the page table are the 6809 card's own.
  [[nodiscard]] static bool is_card_port(int port) {
    return (port >= kDma && port <= kDmaTaken) || (port >= kPageTable && port < kPalette);
  }
  std::uint8_t card_read(int port) {
    const bool key = port == kKeyData && key_waiting_;
    const std::uint8_t value = is_card_port(port) ? std::uint8_t{0xFF} : read_port(port);
    if (key) {
      card_.drop_key_request();
    }
    return value;
  }
  void card_write(int port, std::uint8_t value) {
    if (!is_card_port(port)) {
      write_port(port, value);
    }
  }
  [[nodiscard]] std::uint8_t card_shared(std::size_t place) const { return display_.shared(place); }
  void card_write_shared(std::size_t place, std::uint8_t value) { display_.write_shared(place, value); }
  std::uint8_t disk_byte() { return disks_.controller().read(kDiskData); }
  void end_disk_transfer() { disks_.controller().end_with_this_sector(); }
  void write_disk_byte(std::uint8_t value) { disks_.controller().write(kDiskData, value); }

  [[nodiscard]] int card_requests() const {
    enum Line { kTimerLine, kKeyLine, kHardDiskLine, kCallLine, kSerialLine, kLargeDiskLine, kMiniDiskLine };
    const int causes = irq_causes();
    const auto line = [causes](int cause, int number) { return (causes & cause) != 0 ? 1 << number : 0; };
    int lines = line(kTimerCause, kTimerLine) | line(kKeyCause, kKeyLine) | line(kSerialCause, kSerialLine) |
                line(kLargeDiskCause, kLargeDiskLine) | line(kMiniDiskCause, kMiniDiskLine);
    if ((display_.events() & Display::kBreak) != 0) {
      lines |= 1 << kKeyLine;
    }
    if (display_.calling()) {
      lines |= 1 << kCallLine;
    }
    return lines;
  }

  // ---- memory ----
  // Where an address is in the RAM. Less than a megabyte repeats.
  [[nodiscard]] std::size_t locate(std::uint16_t address) const {
    std::size_t place = address;
    if ((map_control_ & kWindowOn) != 0 && address >= kWindowBase && address < kWindowEnd) {
      place = static_cast<std::size_t>(window_bank_ & kNibble) << 16 |
              static_cast<std::uint16_t>((window_offset_ << 8) + address);
    } else if ((map_control_ & kPagesOn) != 0) {
      const std::size_t page = pages_[static_cast<std::size_t>(context_ * kPages + (address >> kPageBits))];
      place = page << kPageBits | (address & ((1U << kPageBits) - 1));
    }
    return place % ram_.size();
  }

  [[nodiscard]] bool is_boot(std::uint16_t address) const {
    return (map_control_ & kBootAway) == 0 && address >= kBootBase && address < kBootBase + kBootSize;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kDeviceBase && address < kDeviceEnd) {
      return peek_port(address - kDeviceBase);
    }
    return read_memory(address);
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    if (address >= kSharedBase && address < kDeviceBase) {
      return display_.shared(address - kSharedBase);
    }
    if (address >= kCardBase) {
      return card_ram_[address - kCardBase];
    }
    return is_boot(address) ? boot_[address - kBootBase] : ram_[locate(address)];
  }
  std::uint8_t read(std::uint16_t address) {
    if (address >= kDeviceBase && address < kDeviceEnd) {
      return read_port(address - kDeviceBase);
    }
    return read_memory(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kDeviceBase && address < kDeviceEnd) {
      write_port(address - kDeviceBase, value);
    } else if (address >= kSharedBase && address < kDeviceBase) {
      display_.write_shared(address - kSharedBase, value);
    } else if (address >= kCardBase) {
      card_ram_[address - kCardBase] = value;
    } else if (!is_boot(address)) {
      ram_[locate(address)] = value;
    }
  }

  // ---- the display processor's bus ----
  std::uint8_t read_display(std::uint16_t address) {
    const bool buzzer = display_.buzzer();
    const std::uint8_t value = display_.read(address);
    if (display_.buzzer() != buzzer) {
      sound();
    }
    return value;
  }
  void write_display(std::uint16_t address, std::uint8_t value) {
    const bool started = display_.started();
    const bool buzzer = display_.buzzer();
    display_.write(address, value);
    if (display_.started() && !started) {
      keyboard_.introduce();
    }
    if (display_.buzzer() != buzzer) {
      sound();
    }
  }

  // ---- the devices ----
  [[nodiscard]] std::uint8_t peek_port(int port) const {
    if (port >= kTimer && port < kDma) {
      return timer_.peek(port - kTimer);
    }
    if (port >= kDma && port < kDmaTaken) {
      return dma_.peek(port - kDma);
    }
    if (port >= kPageTable && port < kContext) {
      return pages_[static_cast<std::size_t>(context_ * kPages + port - kPageTable)];
    }
    if (port >= kPalette && port < kLayers) {
      return display_.palette(static_cast<std::size_t>(port - kPalette));
    }
    switch (port) {
    case kKeyStatus:
      return static_cast<std::uint8_t>(key_ >> 8);
    case kKeyData:
      return static_cast<std::uint8_t>(key_ & 0xFF);
    case kIrqMask:
      return kPrinterReady;
    case kIrqCauses:
      return irq_causes();
    case kEvents:
      return display_.events();
    case kDisplayControl:
      return display_.busy() ? 0x80 : 0;
    case kSerialControl:
      return serial_.status();
    case kMessages:
    case kMessages + 1:
    case kMessages + 2:
      return display_.message(static_cast<std::size_t>(port - kMessages));
    case kSwitches:
      return large_disks_ ? kStartLarge : kStartMini;
    case kMoreCauses:
      return static_cast<std::uint8_t>((irq_causes() & kLargeDiskCause) != 0 ? ~kLargeDiskLow : 0xFF);
    case kContext:
      return static_cast<std::uint8_t>(context_);
    case kWindowBank:
      return window_bank_;
    case kWindowOffset:
      return window_offset_;
    case kMapControl:
      return map_control_;
    case kDmaBanks:
    case kDmaBanks + 1:
    case kDmaBanks + 2:
    case kDmaBanks + 3:
      return dma_banks_[static_cast<std::size_t>(port - kDmaBanks)];
    case kLayers:
      return layers_;
    default:
      return is_disk_port(port) ? peek_disk(port) : std::uint8_t{0xFF};
    }
  }

  std::uint8_t read_port(int port) {
    if (is_disk_port(port)) {
      return read_disk_port(port);
    }
    if (port >= kTimer && port < kDma) {
      catch_up_timer();
      return timer_.read(port - kTimer);
    }
    if (port >= kDma && port < kDmaTaken) {
      return dma_.read(port - kDma);
    }
    switch (port) {
    case kKeyData: {
      polled_ = true;
      const std::uint8_t value = peek_port(port);
      key_waiting_ = false;
      deliver_key();
      return value;
    }
    case kEvents:
      polled_ = true; // BREAK
      return display_.take_events();
    case kSerialData:
      return serial_.read_data();
    case kSerialControl:
      serial_.run_to(clock_ / kSerialDivider);
      return serial_.status();
    default:
      return peek_port(port);
    }
  }

  void write_port(int port, std::uint8_t value) {
    debug_.port_write(static_cast<std::uint32_t>(kDeviceBase + port), value);
    if (is_disk_port(port)) {
      write_disk_port(port, value);
      return;
    }
    if (port >= kTimer && port < kDma) {
      catch_up_timer();
      timer_.write(port - kTimer, value);
      sound();
      return;
    }
    if (port >= kDma && port < kDmaTaken) {
      dma_.write(port - kDma, value);
      run_disks();
      return;
    }
    if (port >= kPageTable && port < kContext) {
      pages_[static_cast<std::size_t>(context_ * kPages + port - kPageTable)] = value;
      return;
    }
    if (port >= kPalette && port < kLayers) {
      display_.set_palette(static_cast<std::size_t>(port - kPalette), value);
      return;
    }
    switch (port) {
    case kKeyStatus:
      printer_.strobe((value & kPrinterStrobe) != 0);
      break;
    case kKeyData:
      printer_.data(value);
      break;
    case kIrqMask:
      irq_mask_ = value;
      break;
    case kIrqCauses:
      buzzer_ = value;
      sound();
      break;
    case kEvents:
      display_.acknowledge();
      break;
    case kDisplayControl:
      display_.control(value);
      break;
    case kSerialData:
      serial_.run_to(clock_ / kSerialDivider);
      serial_.write_data(value);
      break;
    case kSerialControl:
      serial_.run_to(clock_ / kSerialDivider);
      serial_.write_control(value);
      break;
    case kMoreCauses:
      more_mask_ = value;
      break;
    case kDmaTaken:
      dma_ended_ = false;
      break;
    case kContext:
      context_ = value & kNibble;
      break;
    case kWindowBank:
      window_bank_ = value & kNibble;
      break;
    case kWindowOffset:
      window_offset_ = value;
      break;
    case kMapControl:
      map_control_ = value;
      break;
    case kDmaBanks:
    case kDmaBanks + 1:
    case kDmaBanks + 2:
    case kDmaBanks + 3:
      dma_banks_[static_cast<std::size_t>(port - kDmaBanks)] = value & kNibble;
      break;
    case kLayers:
      layers_ = value;
      break;
    default:
      break;
    }
  }

  // ---- the disks ----
  // The mini disks' registers and the large ones' are alike, and the machine has drives on one of the two.
  [[nodiscard]] static bool is_disk_port(int port) {
    return (port >= kMiniDisk && port <= kMiniRequests) || (port >= kLargeDisk && port <= kLargeRequests);
  }
  [[nodiscard]] int disk_base() const { return large_disks_ ? kLargeDisk : kMiniDisk; }

  [[nodiscard]] std::uint8_t disk_requests() const {
    return static_cast<std::uint8_t>((disks_.controller().intrq() ? kFinished : 0) |
                                     (disks_.controller().drq() ? kDataWaits : 0));
  }

  [[nodiscard]] std::uint8_t peek_disk(int port) const {
    const int reg = port - disk_base();
    if (reg < 0 || reg > kMiniRequests - kMiniDisk) {
      return port == kMiniDisk || port == kLargeDisk ? kNotThere : std::uint8_t{0};
    }
    if (reg < kMiniSide - kMiniDisk) {
      return disks_.controller().peek(reg);
    }
    switch (port) {
    case kMiniSide:
      return static_cast<std::uint8_t>(disk_requests() | (disk_side_ & kSide));
    case kLargeSide:
      return disk_side_;
    case kMiniDrive:
    case kLargeDrive:
      return disk_drive_;
    case kLargeSense: {
      int ready = kLargeSenseIdle;
      for (int drive = 0; drive < disks_.disk_drives(); ++drive) {
        if (disks_.disk(drive) != nullptr) {
          ready |= 1 << drive;
        }
      }
      return static_cast<std::uint8_t>(ready);
    }
    case kMiniRequests:
    case kLargeRequests:
      return disk_requests();
    default:
      return 0;
    }
  }

  std::uint8_t read_disk_port(int port) {
    run_disks();
    const int reg = port - disk_base();
    if (reg >= 0 && reg < kMiniSide - kMiniDisk) {
      return disks_.controller().read(reg);
    }
    return peek_disk(port);
  }

  void write_disk_port(int port, std::uint8_t value) {
    const int reg = port - disk_base();
    if (reg < 0 || reg > kMiniRequests - kMiniDisk) {
      return;
    }
    run_disks();
    if (reg < kMiniSide - kMiniDisk) {
      disks_.controller().write(reg, value);
      run_disks();
      return;
    }
    if (port == kLargeSide && (value & kDiskReset) != 0 && (disk_side_ & kDiskReset) == 0) {
      disks_.controller().reset();
    }
    if (port == kMiniSide || port == kLargeSide) {
      disk_side_ = value;
      select_disk();
    } else if (port == kMiniDrive || port == kLargeDrive) {
      disk_drive_ = value;
      select_disk();
    }
  }

  void select_disk() {
    const int drive = disk_drive_ & kDriveNumber;
    const bool chosen = (disk_drive_ & kNoDrive) == 0 && drive < disks_.disk_drives();
    disks_.controller().select(chosen ? drive : -1, disk_side_ & kSide,
                               !large_disks_ || (disk_side_ & kDoubleDensity) != 0);
    for (int number = 0; number < disks_.disk_drives(); ++number) {
      disks_.drive(number).motor_on = large_disks_ || (disk_drive_ & kMotor) != 0; // the large ones always turn
    }
  }

  // The disks up to now, and the bytes they have for the DMA controller or want from it.
  void run_disks() {
    disks_.catch_up(clock_);
    const int channel = large_disks_ ? 1 : 0;
    if (starts_8088_) {
      while (disks_.controller().drq() && card_.move_byte(channel)) {
      }
      return;
    }
    while (disks_.controller().drq() && dma_.wants(channel)) {
      const std::size_t bank = dma_banks_[static_cast<std::size_t>(channel)];
      const std::size_t place = (bank << 16 | dma_.address(channel)) % ram_.size();
      if (dma_.to_memory(channel)) {
        ram_[place] = disk_byte();
      } else {
        write_disk_byte(ram_[place]);
      }
      dma_.moved(channel);
      if (!dma_.wants(channel)) {
        disks_.controller().end_with_this_sector();
      }
    }
    const bool asks = dma_.interrupt();
    if (asks && !dma_asks_) {
      dma_ended_ = true;
    }
    dma_asks_ = asks;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"fm11"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit_keys(); }

  const bool large_disks_;
  const bool starts_8088_;
  Bus6809 main_bus_{*this, false};
  Bus6809 display_bus_{*this, true};
  Cpu main_{main_bus_};
  Cpu display_cpu_{display_bus_};
  fm11::Card8088<Fm11> card_{*this};
  Display display_;
  fm11::Keyboard keyboard_;
  SlotBay bay_;
  FluxStation disks_;
  devices::Mc6840 timer_;
  devices::Mc6844 dma_;
  devices::I8251 serial_; // nothing is plugged into it
  devices::OneBitBeeper speaker_{"speaker"};
  ParallelPrinter printer_;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kCardSize> card_ram_{};
  std::array<std::uint8_t, kBootSize> boot_{};

  std::array<std::uint8_t, static_cast<std::size_t>(kPages) * kContexts> pages_{};
  int context_ = 0;
  std::uint8_t window_bank_ = 0;
  std::uint8_t window_offset_ = 0;
  std::uint8_t map_control_ = 0;
  std::uint8_t irq_mask_ = 0;
  std::uint8_t more_mask_ = 0;
  std::uint8_t buzzer_ = 0;
  std::uint8_t layers_ = 0; // FDA0: the ROM writes F3, and no program seen yet anything that shows
  int key_ = 0;
  bool key_waiting_ = false;
  bool dma_ended_ = false; // its interrupt, until FD57 is written or the program has read the chip's end mark
  bool dma_asks_ = false;
  std::array<std::uint8_t, devices::Mc6844::kChannels> dma_banks_{};
  std::uint8_t disk_side_ = 0;
  std::uint8_t disk_drive_ = 0;
  int tick_wait_ = kTickCycles;
  int timer_owed_ = 0;       // of a period of its outside clock, in parts of a second
  int timer_cycles_ = 0;     // it hasn't been told of yet
  bool interrupted_ = false; // the next instruction is an interrupt's first: only the debugger asks

  M6809Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain planes_domain_{"VRAM", display_.planes};
  ByteSpanDomain work_domain_{"Display RAM", display_.work()};
  ByteSpanDomain boot_domain_{"Boot ROM", boot_, false};
};

std::uint8_t Bus6809::read(std::uint16_t address) {
  ++cycles;
  if (of_display) {
    return machine.read_display(address);
  }
  if (machine.main_.data_cycle()) {
    machine.debug_.ram_access(address, false);
  }
  return machine.read(address);
}

void Bus6809::write(std::uint16_t address, std::uint8_t value) {
  ++cycles;
  if (of_display) {
    machine.write_display(address, value);
    return;
  }
  machine.debug_.ram_access(address, true);
  machine.write(address, value);
}

void Bus6809::instruction_start(std::uint16_t pc) {
  if (!of_display) {
    machine.debug_.instruction(pc, machine.interrupted_);
    machine.interrupted_ = false;
  }
}

void Bus6809::interrupt_taken(std::uint16_t /*vector*/) {
  if (!of_display) {
    machine.interrupted_ = true;
  }
}

class Fm11Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const std::string small = "2d";
    return {
        {"ex",
         "Fujitsu FM-11EX",
         "Started by its 8088, for CP/M-86 and MS-DOS.",
         {{"model", std::string(kEx)}, {"cpu", std::string(k8088)}}},
        {"ad2",
         "Fujitsu FM-11AD2",
         "Started by its 6809, for OS-9.",
         {{"model", std::string(kAd2)}, {"cpu", std::string(k6809)}}},
        {"ex-2d",
         "Fujitsu FM-11EX with 2D drives",
         "The same with drives of 320K.",
         {{"model", std::string(kEx)}, {"cpu", std::string(k8088)}, {"disks", small}}},
        {"ad2-2d",
         "Fujitsu FM-11AD2 with 2D drives",
         "The same with drives of 320K.",
         {{"model", std::string(kAd2)}, {"cpu", std::string(k6809)}, {"disks", small}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "fm11",
        "",
        "Fujitsu FM-11",
        "Fujitsu FM-11",
        "Vitrine contributors",
        "Fujitsu's business computer from the FM-7 family. It runs OS-9 on a 6809 with up to 1 MB of memory, or "
        "CP/M-86 and MS-DOS on an 8088. A second 6809 handles the 640 x 400 display.",
        "Fujitsu",
        1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr std::string_view kVideo = "HD46505 (Motorola 6845) and discrete logic, 640x400, 8 of 16 colours";
    static constexpr std::string_view kSound = "1-bit speaker (Motorola MC6840)";
    static constexpr std::string_view kMemory = "128K to 1M";
    static constexpr std::string_view kMedia = "5.25-inch disk (Fujitsu MB8877A, a WD1793)";
    static constexpr ModelParts kParts[] = {
        {kEx, "Intel 8088, 8 MHz, and Motorola 68B09E, 2 MHz; a 68B09E for the display", kVideo, kSound, kMemory,
         kMedia},
        {kAd2, "Motorola 68B09E, 2 MHz, or an Intel 8088 card, 8 MHz; a 68B09E for the display", kVideo, kSound,
         kMemory, kMedia},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The FM-11 to be.", kEx, {{kEx, "FM-11EX"}, {kAd2, "FM-11AD2"}});
      schema.add_enum("cpu", "Processor",
                      "The card that starts the machine: OS-9 is for the 6809, CP/M-86 and MS-DOS for the 8088.", k8088,
                      {{k8088, "8088"}, {k6809, "6809"}});
      schema.add_enum(
          "disks", "Disk drives",
          "Drives of a megabyte (2HD) or of 320K (2D). The machine starts from the first, and each kind "
          "takes only its own disks.",
          k2Hd, {{k2Hd, "2HD, 1 MB"}, {"2d", "2D, 320K"}});
      schema.add_enum("drives", "Number of drives", "Drives 2 and 3 are in a box of their own.", "2",
                      {{"2", "Two"}, {"4", "Four"}});
      schema.add_enum("memory", "Memory", "Of the main processor. OS-9 Level II wants 256K or more.", "512",
                      {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}, {"1024", "1 MB"}});
      schema.add_enum("monitor", "Monitor",
                      "The high-resolution monitor shows 400 lines and characters of 8 by 16 dots; the other 200 lines "
                      "and characters of 8 by 8.",
                      "400", {{"400", "400 lines, 24 kHz"}, {"200", "200 lines, 15 kHz"}});
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"cpu"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"cpu", std::string(model == kAd2 ? k6809 : k8088)}};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomPart& part : {kBoot6809, kBoot8088, kUpperRom, kLowerRom, kFont, kKanji}) {
        list.push_back({part.firmware, part.label, part.required, {{part.sha1, part.size, part.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(fm11::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Fm11>(params); }
};

} // namespace

const emu::CoreFactory& fm11_factory() {
  static const Fm11Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
