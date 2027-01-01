// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Tandy's TRS-80 Model II (1979) and Model 12 (1983), from the TRSDOS and operation manuals, their boot ROMs, and MAME
// (BSD-3-Clause, Curt Coder), which says how the boards are wired (docs/trs80m2.md). A Z80A at 4 MHz whose whole
// address space is RAM: the boot ROM lies over its first 2K until a program puts it away, and the picture's 2K over
// its last.
//
//   E0-E3  Z80 PIO: the disk controller's interrupt and the drives' signals, and the printer
//   E4-E7  the disk controller       EF  the drive, side and density
//   F0-F3  Z80 CTC: the serial clocks, and the keyboard's interrupt on channel 3
//   F4-F7  Z80 SIO                   F8  Z80 DMA, which the disk controller asks for each byte
//   F9     the boot ROM              FC-FF  the video and keyboard card

#include "cores/trs80m2/trs80m2.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/text_crtc.h"
#include "cores/shared/z80_debug.h"
#include "cores/trs80m2/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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
namespace trs80m2 {
namespace {

using namespace vitrine::emu;

// Time is counted at 12 MHz, three to a T-state, so that a frame is a whole number: 100 characters by 260 lines of a
// 12.48 MHz picture are 60 Hz exactly.
constexpr int kClockHz = 12'000'000;
constexpr int kTicksPerState = 3;
constexpr int kFrameTicks = 200'000;
constexpr int kFrameLines = 260;
constexpr int kSyncLine = 240; // the first line below the picture
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// How often the disk controller and the other devices are brought up to the time: a byte of an MFM disk is 192.
constexpr std::int64_t kSliceTicks = 8 * kTicksPerState;
// The keyboard sends its eight bits, then waits for them to be read: about 3 ms, for a character at a time.
constexpr std::int64_t kKeyTicks = 36'000;
constexpr std::int64_t kBeepHalfPeriod = kClockHz / (2 * 1558); // the Model 12's

constexpr int kViewWidth = 640;
constexpr int kViewHeight = 240;
constexpr int kVirtualHeight = 480;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kGreen = 0xFF40F040;
constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::size_t kRomBytes = 0x800;
constexpr std::size_t kVideoRamBytes = 0x800;
constexpr std::size_t kVideoRamStart = 0xF800;
constexpr std::size_t kBankBytes = 0x8000;
constexpr std::size_t kSmallBankBytes = 0x4000; // the third of the Model 12's 80K
constexpr std::uint8_t kColdRam = 0xFF;
constexpr std::uint8_t kNothingThere = 0x00;

// The latch at FF.
constexpr std::uint8_t kPageBits = 0x0F;
constexpr std::uint8_t kWideCharacters = 0x10;
constexpr std::uint8_t kClockInterrupt = 0x20;
constexpr std::uint8_t kBlank = 0x40;
constexpr std::uint8_t kVideoRam = 0x80;
constexpr std::uint8_t kKeyWaiting = 0x80; // as it reads

// The drive latch at EF.
constexpr std::uint8_t kNotSideOne = 0x40;
constexpr std::uint8_t kDoubleDensity = 0x80;

// The PIO's port A.
constexpr std::uint8_t kDiskInterrupt = 0x01;
constexpr std::uint8_t kTwoSided = 0x02;
constexpr std::uint8_t kDiskChanged = 0x04;
constexpr std::uint8_t kPrinterNoFault = 0x10;
constexpr std::uint8_t kPrinterSelected = 0x20;
constexpr std::uint8_t kPrinterMissing = 0xF0; // its lines float high

constexpr std::size_t kPrintedRoom = 32768;

constexpr std::string_view kModel2 = "model2";
constexpr std::string_view kModel12 = "model12";

struct RomVersion {
  const char* id;
  const char* firmware;
  const char* label;
  const char* sha1;
};
constexpr RomVersion kRomVersions[] = {
    {"5", "trs80m2.rom5", "Version 5 (July 1983)", "aee0625bcbd8620b28ab705e15ad9bea804c8476"},
    {"3b", "trs80m2.rom3b", "Version 3, another (May 1982)", "3d797acedd8a71a82c695129ca764f85aa9022b2"},
    {"3", "trs80m2.rom3", "Version 3 (May 1982)", "f308439ce266df717bfe79adcdad6024b4faa141"},
    {"2", "trs80m2.rom2", "Version 2 (July 1981)", "7107e2cbbe769851a4460680c2deff8e76a101b5"},
    {"1", "trs80m2.rom1", "Version 1, from floppy disks only", "1c7127fcc99fc351a40d3a3199ba478e783c452e"},
};
constexpr const char* kCharacters = "trs80m2.characters";
constexpr const char* kCharactersSha1 = "32a29dc202b7fcf21838289cc3bffc51ef943dab";

const RomVersion& rom_version(std::string_view id) {
  for (const RomVersion& version : kRomVersions) {
    if (id == version.id) {
      return version;
    }
  }
  return kRomVersions[0];
}

// A Shugart SA800 or SA850: its motor always turns.
devices::FloppyDriveProfile drive_for(const devices::FluxDisk* /*disk*/) { return {77, 2, 360, 1, 3, 0, 0}; }

FluxStationSetup station_setup(int drives) {
  return {
      kClockHz,
      {"imd", "dmk", "td0", "hfe", "dsk"},
      [](std::span<const std::uint8_t> image, std::string_view name) { return devices::load_trs80_disk(image, name); },
      "imd",
      drive_for,
      {},
      {},
      drives};
}

class Machine;

struct Link {
  Machine* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Machine final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("TRS-80 Model II Controller", kClockHz, kFrameTicks), cpu_(Link{this}), keyboard_(controller_),
        disks_(station_setup(params.sync_settings.get_string("disk_drives") == "4" ? 4 : 2)),
        model12_(params.sync_settings.get_string("model") == kModel12),
        memory_(memory_size(params.sync_settings.get_string("memory"), model12_)),
        printer_fitted_(params.sync_settings.get_bool("printer")),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { write(address, value); }) {
    // the Model 12 never had the older ROMs
    rom_ = firmware(params, model12_ ? kRomVersions[0].firmware
                                     : rom_version(params.sync_settings.get_string("rom")).firmware);
    characters_ = firmware(params, kCharacters);
    ram_.resize(static_cast<std::size_t>((memory_ + 31) / 32) * kBankBytes);
    printed_.reserve(kPrintedRoom);

    pio_.in_pa = [this] { return pio_pins(); };
    pio_.out_pa = [](std::uint8_t) {}; // PRIME, which resets the printer
    pio_.in_pb = [] { return std::uint8_t{0xFF}; };
    pio_.out_pb = [this](std::uint8_t value) { printer_data_ = value; };
    pio_.out_brdy = [this](bool ready) { printer_strobe_ = printer_strobe_ || ready; };
    ctc_.set_trigger_clock(0, 2, 0);
    if (!model12_) {
      ctc_.set_trigger_clock(1, 2, 0);
    }
    ctc_.set_trigger_clock(2, 2, 0);
    ctc_.set_zero_count_listener(&Machine::zero_count, this);

    disks_.controller().set_1791(true);
    // The FD1791's own bus is upside down, and the card turns it over again; the Model 12's FD2793 isn't.
    disks_.controller().set_inverted_bus(false);
    disks_.controller().set_high_density(true);

    add_power_buttons();
    disks_.attach(bay_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    video_domain_.rebind(std::span<std::uint8_t>(video_ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(disks_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    if (printer_fitted_) {
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    picture_.fill(kBlack);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    polled_ = true; // the keyboard scans its keys by itself
    printed_.clear();
    note_disk_changes();
    while (frame_cycle_ < kFrameTicks) {
      if (!reset_held_ && !dma_cycle()) {
        if (wait_states_ > 0) {
          --wait_states_;
        } else {
          cpu_.ExecuteOne();
        }
      }
      advance_clock(kTicksPerState);
      if (clock_ >= next_slice_) {
        run_devices();
      }
    }
    if (flags.render_video) {
      draw();
    }
    crtc_.end_frame();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), kViewWidth, kViewHeight, kViewWidth, kViewWidth, kVirtualHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("trs80m2", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_ram", std::span(video_ram_));
      archive.sync("video_latch", video_latch_);
      archive.sync("drive_latch", drive_latch_);
      archive.sync("rom_on", rom_on_);
      archive.sync("pages_swapped", pages_swapped_);
      archive.sync("low_bank", low_bank_);
      archive.sync("high_bank", high_bank_);
      archive.sync("clock_half", clock_half_);
      archive.sync("clock_interrupt", clock_interrupt_);
      archive.sync("key_data", key_data_);
      archive.sync("key_waiting", key_waiting_);
      archive.sync("key_at", key_at_);
      archive.sync("sync_at", sync_at_);
      archive.sync("next_slice", next_slice_);
      archive.sync("beep_edge", beep_edge_);
      archive.sync("wait_states", wait_states_);
      archive.sync("dma_wait", dma_wait_);
      archive.sync("disk_interrupt", disk_interrupt_);
      archive.sync_array("disk_changed",
                         archive.section_version() >= 2 ? std::span(disk_changed_) : std::span(disk_changed_).first(2));
      archive.sync("printer_data", printer_data_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      cpu_.sync_state(archive);
      crtc_.sync_state(archive);
      ctc_.sync_state(archive);
      serial_.sync_state(archive);
      dma_.sync_state(archive);
      pio_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      disks_.sync_state(archive);
    });
    remember_disks();
  }

private:
  static int memory_size(std::string_view setting, bool model12) {
    if (setting == "128") {
      return 128;
    }
    if (model12) {
      return setting == "64" || setting == "32" ? 64 : 80;
    }
    return setting == "32" ? 32 : 64;
  }

  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const char* id) {
    auto image = params.firmware ? params.firmware(id) : std::nullopt;
    if (!image || image->size() != kRomBytes) {
      throw std::runtime_error(std::string("The TRS-80 Model II needs firmware ") + id +
                               " (see the firmware manager): 2,048 bytes expected.");
    }
    return std::move(*image);
  }

  // ---- emu::OnScreenKeyboard and emu::Printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {model12_ ? "trs80m12" : "trs80m2"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit_keys(); }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), kColdRam);
    video_ram_.fill(0);
    crtc_.reset();
    cpu_.Reset();
    keyboard_.reset();
    disk_changed_.fill(0);
    clock_half_ = false;
    reset_line();
  }

  void reset_line() override {
    disks_.catch_up(clock_);
    cpu_.ResetLine();
    ctc_.reset();
    serial_.reset();
    dma_.reset();
    pio_.strobe_b(true); // the printer's acknowledgement rests high (the reset forgets the edge)
    pio_.reset();
    printer_strobe_ = false;
    disks_.controller().reset();
    rom_on_ = true;
    pages_swapped_ = false;
    set_video_latch(0);
    set_drive_latch(0xFF);
    clock_interrupt_ = false;
    update_clock_interrupt();
    key_waiting_ = false;
    key_at_ = clock_ + kKeyTicks;
    ctc_.set_trigger(3, true, states());
    beep(false);
    wait_states_ = 0;
    dma_wait_ = 0;
    disk_interrupt_ = false;
    last_fetch_ = 0;
    update_interrupt();
  }

  [[nodiscard]] std::int64_t states() const { return clock_ / kTicksPerState; }

  // ---- memory ----

  // The 32K a page number means, or -1. The Model 12's odd 16K answers to pages 14 and 15.
  [[nodiscard]] int bank_of(int page) const {
    if (memory_ == 80 && page >= 14) {
      return 2;
    }
    return page < memory_ / 32 ? page : -1; // (the 80K's odd 16K was dealt with above)
  }

  void map_memory() {
    const int page = video_latch_ & kPageBits;
    // page 0 is always the lower half, and nothing answers to it in the upper
    const int paged = page == 0 ? -1 : bank_of(page);
    low_bank_ = pages_swapped_ ? paged : 0;
    high_bank_ = pages_swapped_ ? 0 : paged;
  }

  [[nodiscard]] std::uint8_t* ram_byte(int bank, std::size_t offset) {
    if (bank < 0 || (memory_ == 80 && bank == 2 && offset >= kSmallBankBytes)) {
      return nullptr;
    }
    return &ram_[static_cast<std::size_t>(bank) * kBankBytes + offset];
  }

  std::uint8_t read(std::uint16_t address) {
    if (address < 0x8000) {
      if (rom_on_ && address < 2 * kRomBytes) {
        // the Model II's ROM leaves the second 2K floating; the Model 12's is there twice
        return address < kRomBytes || model12_ ? rom_[address % kRomBytes] : std::uint8_t{0xFF};
      }
      const std::uint8_t* const byte = ram_byte(low_bank_, address);
      return byte != nullptr ? *byte : kNothingThere;
    }
    if (address >= kVideoRamStart && (video_latch_ & kVideoRam) != 0) {
      return video_ram_[address - kVideoRamStart];
    }
    const std::uint8_t* const byte = ram_byte(high_bank_, address & 0x7FFFU);
    return byte != nullptr ? *byte : kNothingThere;
  }

  // (Writes go to the RAM under the ROM.)
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kVideoRamStart && (video_latch_ & kVideoRam) != 0) {
      video_ram_[address - kVideoRamStart] = value;
      return;
    }
    std::uint8_t* const byte = ram_byte(address < 0x8000 ? low_bank_ : high_bank_, address & 0x7FFFU);
    if (byte != nullptr) {
      *byte = value;
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) { return read(address); }

  // ---- ports ----
  std::uint8_t in(std::uint16_t port) {
    const int low = port & 0xFF;
    std::uint8_t value = kNothingThere;
    if (low >= 0xE0 && low < 0xE4) {
      catch_up_disks();
      value = pio_.read(low & 3);
      finish_printing();
    } else if (low >= 0xE4 && low < 0xE8) {
      catch_up_disks();
      value = disks_.controller().read(low & 3);
      catch_up_disks(); // (reading the status takes the interrupt away)
    } else if (low >= 0xF0 && low < 0xF4) {
      ctc_.run_to(states());
      value = ctc_.read(low & 3, states());
    } else if (low >= 0xF4 && low < 0xF8) {
      value = serial_.read(low & 1, (low & 2) != 0);
    } else if (low == 0xF8) {
      value = dma_.read();
    } else if (low >= 0xFC) {
      value = read_video_card(low);
    }
    update_interrupt();
    return value;
  }

  void out(std::uint16_t port, std::uint8_t value) {
    const int low = port & 0xFF;
    if (low >= 0xE0 && low < 0xE4) {
      catch_up_disks();
      pio_.write(low & 3, value);
      finish_printing();
    } else if (low >= 0xE4 && low < 0xE8) {
      catch_up_disks();
      disks_.controller().write(low & 3, value);
      catch_up_disks();
    } else if (low == 0xEF) {
      set_drive_latch(value);
    } else if (low >= 0xF0 && low < 0xF4) {
      ctc_.run_to(states());
      ctc_.write(low & 3, value, states());
    } else if (low >= 0xF4 && low < 0xF8) {
      serial_.write(low & 1, (low & 2) != 0, value);
    } else if (low == 0xF8) {
      dma_.write(value);
    } else if (low == 0xF9) {
      rom_on_ = (value & 1) != 0;
    } else if (low == 0xFC) {
      crtc_.select(value);
    } else if (low == 0xFD) {
      crtc_.write(value);
    } else if (low == 0xFF) {
      set_video_latch(value);
    } else if (model12_) {
      write_model12(low, value);
    }
    update_interrupt();
  }

  void write_model12(int port, std::uint8_t value) {
    switch (port) {
    case 0xA0:
      beep((value & 1) != 0);
      break;
    case 0xA8:
    case 0xA9:
      pages_swapped_ = (value & 1) != 0;
      map_memory();
      break;
    case 0xE8:
      disks_.catch_up(clock_);
      disks_.controller().reset();
      break;
    default:
      break;
    }
  }

  // ---- the video and keyboard card ----
  std::uint8_t read_video_card(int port) {
    switch (port & 3) {
    case 0:
      if (key_waiting_) {
        key_waiting_ = false;
        key_at_ = clock_ + kKeyTicks;
        ctc_.run_to(states());
        ctc_.set_trigger(3, true, states());
      }
      return key_data_;
    case 1:
      return crtc_.read();
    case 2:
      clock_interrupt_ = false;
      update_clock_interrupt();
      return 0;
    default:
      return static_cast<std::uint8_t>((video_latch_ & (kWideCharacters | kClockInterrupt | kBlank)) |
                                       (key_waiting_ ? kKeyWaiting : 0));
    }
  }

  void set_video_latch(std::uint8_t value) {
    video_latch_ = value;
    map_memory();
    update_clock_interrupt();
  }

  // The card's clock interrupts thirty times a second, on the line nothing can hold off.
  void update_clock_interrupt() {
    cpu_.SetNonMaskableInterrupt(clock_interrupt_ && (video_latch_ & kClockInterrupt) != 0);
  }

  void beep(bool on) {
    if (on && beep_edge_ == kNever) {
      beep_edge_ = clock_;
    } else if (!on) {
      beep_edge_ = kNever;
      beeper_.set_level(synth_, sound_time(), false);
    }
  }

  // ---- the disk controller, its drives and the printer: the PIO's port A ----
  [[nodiscard]] int selected_drive() const {
    for (int drive = 0; drive < disks_.disk_drives(); ++drive) {
      if ((drive_latch_ & (1 << drive)) == 0) {
        return drive;
      }
    }
    return -1;
  }

  void set_drive_latch(std::uint8_t value) {
    disks_.catch_up(clock_);
    const int before = selected_drive();
    drive_latch_ = value;
    const int drive = selected_drive();
    if (before >= 0 && before != drive) {
      disk_changed_[static_cast<std::size_t>(before)] = 0; // an SA850 forgets it when it is let go
    }
    for (int index = 0; index < disks_.disk_drives(); ++index) {
      disks_.drive(index).motor_on = true;
    }
    disks_.controller().select(drive, (value & kNotSideOne) == 0 ? 1 : 0, (value & kDoubleDensity) != 0);
  }

  [[nodiscard]] std::uint8_t pio_pins() {
    std::uint8_t pins = disks_.controller().intrq() ? kDiskInterrupt : std::uint8_t{0};
    const int drive = selected_drive();
    if (drive >= 0) {
      const devices::FluxDisk* const disk = disks_.disk(drive);
      if (disk != nullptr && disk->sides() > 1) {
        pins |= kTwoSided;
      }
      if (disk_changed_[static_cast<std::size_t>(drive)] != 0) {
        pins |= kDiskChanged;
      }
    }
    if (!printer_fitted_) {
      return static_cast<std::uint8_t>(pins | kPrinterMissing);
    }
    // (the Model II's card has no line for the printer's select)
    return static_cast<std::uint8_t>(pins | kPrinterNoFault | (model12_ ? kPrinterSelected : 0));
  }

  void catch_up_disks() {
    disks_.catch_up(clock_);
    if (disks_.controller().intrq() != disk_interrupt_) {
      disk_interrupt_ = !disk_interrupt_;
      pio_.port_a_write(pio_pins());
    }
  }

  void finish_printing() {
    if (!printer_strobe_) {
      return;
    }
    printer_strobe_ = false;
    if (printer_fitted_) {
      if (printed_.size() < kPrintedRoom) {
        printed_.push_back(printer_data_);
      }
      pio_.strobe_b(false); // the printer's acknowledgement
      pio_.strobe_b(true);
      printer_strobe_ = false;
    }
  }

  void note_disk_changes() {
    for (std::size_t drive = 0; drive < static_cast<std::size_t>(disks_.disk_drives()); ++drive) {
      const devices::FluxDisk* const disk = disks_.disk(static_cast<int>(drive));
      if (disk != seen_disks_[drive]) {
        disk_changed_[drive] = 1;
      }
    }
    remember_disks();
  }
  void remember_disks() {
    for (std::size_t drive = 0; drive < static_cast<std::size_t>(disks_.disk_drives()); ++drive) {
      seen_disks_[drive] = disks_.disk(static_cast<int>(drive));
    }
  }

  // ---- the DMA controller: true for a T-state in which it has the bus ----
  bool dma_cycle() {
    if (dma_wait_ > 0) {
      --dma_wait_;
      return true;
    }
    if (!dma_.enabled() || !dma_.ready(disks_.controller().drq())) {
      return false;
    }
    const std::uint8_t value = dma_.source_io() ? in(dma_.source()) : read(dma_.source());
    if (dma_.transfers()) {
      if (dma_.destination_io()) {
        out(dma_.destination(), value);
      } else {
        write(dma_.destination(), value);
      }
    }
    dma_wait_ = dma_.complete(value) - 1;
    update_interrupt();
    return true;
  }

  // ---- what happens by itself ----
  void run_devices() {
    next_slice_ = clock_ + kSliceTicks;
    catch_up_disks();
    ctc_.run_to(states());
    if (clock_ >= sync_at_) {
      sync_at_ += kFrameTicks;
      clock_half_ = !clock_half_;
      if (clock_half_) {
        clock_interrupt_ = true;
        update_clock_interrupt();
      }
    }
    if (!key_waiting_ && clock_ >= key_at_ && keyboard_.waiting()) {
      key_data_ = keyboard_.take();
      key_waiting_ = true;
      ctc_.set_trigger(3, false, states());
    }
    if (clock_ >= beep_edge_) {
      beeper_.set_level(synth_, sound_time(), !beeper_.level());
      beep_edge_ += kBeepHalfPeriod;
    }
    update_interrupt();
  }

  // The CTC's outputs are the serial chip's clocks. (Nothing arrives at the serial ports, so the Model II's own clock
  // for channel A's receiver goes nowhere.)
  static void zero_count(void* context, int channel, std::int64_t /*cycle*/) {
    auto& machine = *static_cast<Machine*>(context);
    if (channel == (machine.model12_ ? 0 : 1)) {
      machine.serial_.clock(0);
    } else if (channel == 2) {
      machine.serial_.clock(1);
    }
  }

  // ---- interrupts: a daisy chain of the CTC, the SIO, the DMA and the PIO ----
  void update_interrupt() {
    cpu_.FlagI = ctc_.interrupt_request() ||
                 (ctc_.ieo(true) &&
                  (serial_.interrupt_request() ||
                   (serial_.ieo(true) && (dma_.interrupt() || pio_.interrupt_request()))));
  }
  void acknowledge() {
    if (ctc_.interrupt_request()) {
      vector_ = ctc_.acknowledge();
    } else if (serial_.interrupt_request()) {
      vector_ = serial_.acknowledge();
    } else if (dma_.interrupt()) {
      vector_ = dma_.acknowledge();
    } else {
      vector_ = pio_.acknowledge();
    }
    update_interrupt();
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else if (!serial_.ieo(true)) {
      serial_.reti();
    } else {
      pio_.reti();
    }
    update_interrupt();
  }

  // ---- the picture ----
  void draw() {
    picture_.fill(kBlack);
    if ((video_latch_ & kBlank) != 0) {
      return;
    }
    const std::uint32_t lit = model12_ ? kGreen : kWhite;
    const int scale = (video_latch_ & kWideCharacters) != 0 ? 2 : 1;
    const int columns = std::min(crtc_.columns(), kViewWidth / (8 * scale));
    const int lines = crtc_.lines();
    const int left = (kViewWidth - columns * 8 * scale) / 2;
    const int top = std::max(0, (kViewHeight - crtc_.rows() * lines) / 2);
    const int cursor = crtc_.cursor();
    for (int y = 0; y < crtc_.rows() * lines && top + y < kViewHeight; ++y) {
      const int line = y % lines;
      const bool cursor_line = crtc_.cursor_on_line(line);
      std::uint32_t* pixel = &picture_[static_cast<std::size_t>((top + y) * kViewWidth + left)];
      for (int column = 0; column < columns; ++column) {
        const int address = crtc_.start() + y / lines * crtc_.columns() + column;
        const std::uint8_t code = video_ram_[static_cast<std::size_t>(address) % kVideoRamBytes];
        std::uint8_t dots = characters_[static_cast<std::size_t>((code & 0x7F) * 16 + (line & 0x0F))];
        if (((code & 0x80) != 0) != (cursor_line && address == cursor)) {
          dots ^= 0xFF;
        }
        for (int bit = 7; bit >= 0; --bit) {
          pixel = std::fill_n(pixel, scale, (dots & (1 << bit)) != 0 ? lit : kBlack);
        }
      }
    }
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> characters_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kVideoRamBytes> video_ram_{};
  Cpu cpu_;
  Keyboard keyboard_;
  TextCrtc crtc_;
  FluxStation disks_;
  devices::Z80Ctc ctc_;
  devices::Z80Dart serial_;
  devices::Z80Dma dma_;
  devices::Z80Pio pio_;
  devices::OneBitBeeper beeper_{"Model12"};
  const bool model12_;
  const int memory_; // in K
  const bool printer_fitted_;

  std::uint8_t video_latch_ = 0;
  std::uint8_t drive_latch_ = 0xFF;
  bool rom_on_ = true;
  bool pages_swapped_ = false; // the Model 12's: the paged 32K is the lower half
  int low_bank_ = 0;
  int high_bank_ = -1;
  bool clock_half_ = false;
  bool clock_interrupt_ = false;
  std::uint8_t key_data_ = 0;
  bool key_waiting_ = false;
  std::int64_t key_at_ = 0; // the keyboard may send again
  std::int64_t sync_at_ = std::int64_t{kFrameTicks} * kSyncLine / kFrameLines;
  std::int64_t next_slice_ = 0;
  std::int64_t beep_edge_ = kNever;
  int wait_states_ = 0;
  int dma_wait_ = 0;
  bool disk_interrupt_ = false;
  std::array<std::uint8_t, 4> disk_changed_{};
  std::array<const devices::FluxDisk*, 4> seen_disks_{};
  std::uint8_t printer_data_ = 0;
  bool printer_strobe_ = false; // within one access of the PIO
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = 0xFF;

  std::vector<std::uint8_t> printed_;
  std::array<std::uint32_t, static_cast<std::size_t>(kViewWidth) * kViewHeight> picture_{};
  SlotBay bay_;
  Z80Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  BusDomain bus_;
  ByteSpanDomain video_domain_{"Video RAM", {}};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->read(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) { // RETI
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
  if (machine_->model12_) {
    ++machine_->wait_states_; // the board stretches every opcode fetch
  }
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->out(port, value);
}
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge(); }

class Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"trs80m2",
                                "",
                                "TRS-80 Model II",
                                "TRS-80 Model II and 12",
                                "Vitrine contributors",
                                "Tandy's business machines, which run nothing of the Model I's: the TRS-80 Model II "
                                "and the Model 12, with 8-inch disks, TRSDOS-II, CP/M and LS-DOS.",
                                "Tandy",
                                1979};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Motorola 6845 CRTC, 80x24 text", "", "32K to 128K", "8-inch disk (FD1791)"},
        {"model12", "", "", "beeper", "64K to 128K", "8-inch disk (FD2793)"},
    };
    return kParts;
  }

  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The Model II of 1979, or the Model 12 of 1983: the same machine on one board, with a green "
                      "screen and a beeper.",
                      std::string(kModel2),
                      {{std::string(kModel2), "TRS-80 Model II"}, {std::string(kModel12), "TRS-80 Model 12"}});
      schema.add_enum("memory", "Memory", "The Model II was sold with 32K or 64K, the Model 12 with 80K.", "64",
                      {{"32", "32K"}, {"64", "64K"}, {"80", "80K"}, {"128", "128K"}});
      schema.option_models("memory", "32", {std::string(kModel2)});
      schema.option_models("memory", "80", {std::string(kModel12)});
      std::vector<SettingOption> options;
      for (const RomVersion& version : kRomVersions) {
        options.push_back({version.id, version.label});
      }
      schema.add_enum("rom", "Boot ROM", "The Model II's boot ROM. The Model 12 has version 5.", "5",
                      std::move(options));
      schema.for_models({std::string(kModel2)});
      schema.add_bool("printer", "Printer", "A printer on the parallel port.", true);
      schema.add_enum("disk_drives", "Disk drives", "The 8-inch floppy drives fitted to the machine.", "2",
                      {{"2", "Two"}, {"4", "Four"}});
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The Model 12's beeper. The Model II makes no sound.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kRomVersions) {
        const std::string label = std::string("TRS-80 Model II boot ROM: ") + version.label;
        const bool required = list.empty();
        list.push_back({version.firmware, label, required, {{version.sha1, kRomBytes, label}}});
      }
      const std::string characters = "TRS-80 Model II characters";
      list.push_back({kCharacters, characters, true, {{kCharactersSha1, kRomBytes, characters}}});
      return list;
    }();
    return kFirmware;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"memory"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"memory", std::string(model == kModel12 ? "80" : "64")}};
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace
} // namespace trs80m2

const emu::CoreFactory& trs80m2_factory() {
  static const trs80m2::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
