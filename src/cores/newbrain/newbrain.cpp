// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Grundy NewBrain of 1982: a Z80A with 32K of RAM and a BASIC compiler in ROM, a COP420 that looks after the
// keyboard, the cassettes and the clock of the whole, and a picture of up to 640 dots made by TTL chips that take the
// bus from the processor. The model AD has a line of sixteen characters in its own case beside; the model A is without.
//
//   &0000  RAM, 32K
//   &8000  nothing; with the expansion interface its ROM, which can put any of its pages anywhere
//   &A000  ROM, 24K; until the power has settled &E000 is seen everywhere
//
// The hardware is described by MAME's NewBrain driver (src/mame/newbury/newbrain.cpp, BSD-3-Clause, Curt Coder) and by
// github.com/shaeon/newbrain (GPL-3.0-or-later, Shaeon). See docs/newbrain.md.

#include "cores/newbrain/newbrain.h"

#include "cores/newbrain/disk_controller.h"
#include "cores/newbrain/expansion.h"
#include "cores/newbrain/keyboard.h"
#include "cores/newbrain/line_display.h"
#include "cores/newbrain/picture.h"
#include "cores/newbrain/serial_printer.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/cop400/cop420.h"
#include "devices/cpu/z80/z80.h"
#include "devices/storage/tape/formats/newbrain_tape/newbrain_tape.h"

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
namespace {

using namespace vitrine::emu;
using newbrain::DiskController;
using newbrain::Expansion;
using newbrain::LineDisplay;
using newbrain::Picture;

struct ControllerLink;
using Controller = devices::Cop420<ControllerLink>;

// Everything comes from a crystal of 16 MHz: the dots, a quarter of it for the Z80, and a sixty-fourth for the COP420's
// instructions.
constexpr int kClockHz = 4'000'000;
constexpr int kLineClocks = 256;
constexpr int kLines = 312;
constexpr int kFrameClocks = kLineClocks * kLines;
constexpr int kControllerClocks = 16;

// What a television shows: 52 us of the line and 288 lines.
constexpr int kVisibleDots = 832;
constexpr int kVisibleLines = 288;
constexpr int kVirtualWidth = 384;
constexpr int kLeftBorder = (kVisibleDots - Picture::kDots) / 2;
constexpr int kTopBorder = (kVisibleLines - Picture::kLines) / 2;
constexpr int kFirstPictureLine = kLines - kVisibleLines + kTopBorder;

// The model AD's own display is drawn below, in the dark window it has in the machine's case.
constexpr int kDisplayMargin = 9;
constexpr int kDisplayLines = LineDisplay::kLines + 2 * kDisplayMargin;
constexpr int kAllLines = kVisibleLines + kDisplayLines;
constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWindow = 0xFF0C0908;

// The bus is asked for ahead of the line and given back after it. With this many clocks for both, the machine's own
// benchmark runs as long as on the real one: see docs/newbrain.md.
constexpr int kBusHandover = 9;

// Two capacitors: the reset lasts 220K x 10 uF, the power's settling 560K x 10 uF.
constexpr int kResetClocks = kClockHz / 10 * 22;
constexpr int kPowerClocks = kClockHz / 10 * 56;

constexpr std::size_t kRamSize = 0x8000;
constexpr std::size_t kBlockSize = 0x2000;
constexpr std::size_t kRomSize = 3 * kBlockSize;
constexpr int kFirstRomBlock = 5;
constexpr int kStartBlock = 7; // the one seen everywhere at first

// The enable register, port &07.
constexpr std::uint8_t kClockOff = 0x01;
constexpr std::uint8_t kPictureOn = 0x04;
constexpr std::uint8_t kPrinterOut = 0x80;
constexpr int kSelectLow = 6;  // what bit 0 of the first status port shows
constexpr int kSelectHigh = 4; // and bit 1

// The status ports, &14 and &16; the bits that nothing drives read so.
constexpr std::uint8_t kStatusIdle = 0x5C;
constexpr std::uint8_t kClockQuiet = 0x20;
constexpr std::uint8_t kControllerQuiet = 0x80;
constexpr std::uint8_t kReceiveIdle = 0x01;
constexpr std::uint8_t kTapeLevel = 0x20;
constexpr std::uint8_t kPrinterBusy = 0x80;

// The COP420's port D: its lines are inverted on the way to the keyboard's counter and latch.
constexpr std::uint8_t kRowReset = 0x01;
constexpr std::uint8_t kTapeOut = 0x02;
constexpr std::uint8_t kLatchKeys = 0x04;
// Port G: the interrupt, and with the keyboard's latch closed the two motors.
constexpr std::uint8_t kTaken = 0x01;
constexpr std::array<std::uint8_t, 2> kMotorLines = {0x02, 0x08};
constexpr std::uint8_t kNoKeys = 0x0F;

// A motor's relay is held by a capacitor between the COP420's pulses: 500 ohms, 47 uF, down to a fifth of the voltage.
constexpr std::int64_t kRelayHolds = 151'000;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// With loader acceleration the whole machine runs this many frames in the time of one while a tape plays.
constexpr int kTapeSpeed = 8;

constexpr const char* kModelA = "a";
constexpr const char* kModelAd = "ad";

struct RomPart {
  const char* firmware;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr RomPart kCharacters{"newbrain.characters", "NewBrain character ROM", Picture::kCharacterRomSize,
                              "29f3e672fc41792ac2f2b405e571d79235193561"};
constexpr RomPart kController{"newbrain.cop420", "NewBrain COP420 controller", Controller::kRomSize,
                              "5822e16aa794545600bf7a9dbee2ef467ca2a3e0"};
constexpr RomPart kCd{"newbrain.cd1", "NewBrain ROM CD, issue 1", kBlockSize,
                      "ef688be4e75aced61f487c928258c8932a0ae00a"};
constexpr RomPart kEf{"newbrain.ef1", "NewBrain ROM EF, issue 1", kBlockSize,
                      "74b517ca223cefb588e9f49e72ff2d4f1627efc6"};

constexpr std::array<RomPart, 3> kExpansionRoms = {{
    {"newbrain.e415", "NewBrain expansion ROM E415, issue 3", kBlockSize, "04e03f230f4b368027442a7c2084dae877f53713"},
    {"newbrain.e416", "NewBrain expansion ROM E416, issue 3", kBlockSize, "19b0cfce4c8b220eb1648b467f94113bafcb14e0"},
    {"newbrain.e417", "NewBrain expansion ROM E417, issue 2", kBlockSize, "f90db4f8318777313a862b3d5bab83c2fd260010"},
}};

constexpr RomPart kDiskBios{"newbrain.d413", "NewBrain CP/M ROM D413, issue 2", DiskController::kRomSize,
                            "9b994db05e79b70e283bb379972778ce39b3c2e1"};
constexpr RomPart kDiskProgram{"newbrain.d417", "NewBrain disk controller ROM D417, issue 2", DiskController::kRomSize,
                               "c85a76a5ff7054f4ef4a472ce99ebaed1abd269c"};

struct RomSet {
  const char* id;
  const char* label;
  std::vector<RomPart> parts; // from &A000 up
};
const std::vector<RomSet>& rom_sets() {
  static const std::vector<RomSet> kSets = {
      {"1.91",
       "1.91",
       {{"newbrain.ab191", "NewBrain ROM AB 1.91", kBlockSize, "cce8d0ae7aa40245907ea38b7956c62d039d45b7"}, kCd, kEf}},
      {"1.9",
       "1.9",
       {{"newbrain.ab19", "NewBrain ROM AB 1.9", kBlockSize, "351d248e69a77fa552c2584049006911fb381ff0"}, kCd, kEf}},
      {"1",
       "Issue 1",
       {{"newbrain.ab1", "NewBrain ROM AB, issue 1", kBlockSize, "a6fd9945a3dca47636887da2125fde3f9b1d4e25"},
        kCd,
        kEf}},
      {"series2",
       "Series 2",
       {{"newbrain.abs2", "NewBrain ROM AB, series 2", kBlockSize, "80d83a2ea3089504aa68b6cf978d80d296cd9bda"},
        kCd,
        {"newbrain.efs2", "NewBrain ROM EF, series 2", kBlockSize, "c0c816b4d4135b762f2c5f1b24209d0096f22e56"}}},
      {"2.0",
       "2.0",
       {{"newbrain.ab20", "NewBrain ROM AB 2.0", kBlockSize, "753b4530a518ad832e4b81c4e5430355ba3f62e0"},
        {"newbrain.cdef20", "NewBrain ROM CDEF 2.0", 2 * kBlockSize, "1ada7fbf207809537ec1ffb69808524300622ada"}}},
  };
  return kSets;
}

const RomSet& rom_set(std::string_view id) {
  const auto found = std::ranges::find_if(rom_sets(), [&](const RomSet& set) { return id == set.id; });
  if (found == rom_sets().end()) {
    throw std::runtime_error("NewBrain: no such ROMs: " + std::string(id));
  }
  return *found;
}

std::vector<std::uint8_t> read_rom(const CoreCreateParams& params, const RomPart& part) {
  auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
  if (!data || data->size() != part.size) {
    throw std::runtime_error(std::string("The NewBrain needs its firmware (") + part.label +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

// The one dump of the COP420 there is has lost bit 2 of two bytes, as the program around them shows: MAME marks it bad
// and mends it with these values.
std::vector<std::uint8_t> read_controller_rom(const CoreCreateParams& params) {
  struct Mend {
    std::size_t at;
    std::uint8_t value;
  };
  constexpr std::array<Mend, 2> kMends = {{{0x20A, 0xC6}, {0x231, 0xA6}}};
  constexpr std::uint8_t kLostBit = 0x04;
  auto rom = read_rom(params, kController);
  for (const Mend& mend : kMends) {
    if ((rom[mend.at] | kLostBit) == mend.value) {
      rom[mend.at] = mend.value;
    }
  }
  return rom;
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  if (devices::is_newbrain_program(image)) {
    return devices::read_newbrain_program(image, name);
  }
  return devices::read_newbrain_tape(image);
}

class NewBrain;

struct ProcessorLink {
  NewBrain* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

// The disk controller's own Z80.
struct DiskProcessorLink {
  NewBrain* machine_;
  std::uint8_t FetchMemory(std::uint16_t address) { return ReadMemory(address); }
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

struct ControllerLink {
  NewBrain* machine_;
  std::uint8_t read_g();
  std::uint8_t read_in();
  std::uint8_t read_l() { return 0xFF; }
  bool read_si();
  void write_g(std::uint8_t value);
  void write_d(std::uint8_t value);
  void clock_out(bool so);
  void instruction(std::uint16_t /*pc*/) {}
};

class NewBrain final : public MachineBase, private OnScreenKeyboard, private Printer {
  using Cpu = devices::Z80<ProcessorLink>;
  using DiskCpu = devices::Z80<DiskProcessorLink>;
  friend ProcessorLink;
  friend DiskProcessorLink;
  friend ControllerLink;

public:
  explicit NewBrain(const CoreCreateParams& params)
      : MachineBase("Grundy NewBrain", kClockHz, kFrameClocks),
        has_display_(params.sync_settings.get_string("model") == kModelAd),
        character_rom_(read_rom(params, kCharacters)), controller_rom_(read_controller_rom(params)),
        cpu_(ProcessorLink{this}), controller_link_{this},
        cop_(controller_link_, std::span<const std::uint8_t, Controller::kRomSize>(controller_rom_)),
        picture_(character_rom_), keyboard_(controller_, newbrain::keyboard_rows()),
        cassettes_{{Cassette({"bas", "dat", "nbb"}, read_tape, clock_, kClockHz, 1),
                    Cassette({"bas", "dat", "nbb"}, read_tape, clock_, kClockHz, 2)}},
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const std::string rom = sync.get_string("rom");
    later_board_ = rom == "series2" || rom == "2.0";
    for (const RomPart& part : rom_set(rom).parts) {
      const auto data = read_rom(params, part);
      rom_.insert(rom_.end(), data.begin(), data.end());
    }
    const int disk_tracks = std::stoi(sync.get_string("disks"));
    if (sync.get_bool("expansion") || disk_tracks > 0) { // CP/M needs its memory
      expansion_ = std::make_unique<Expansion>();
      for (const RomPart& part : kExpansionRoms) {
        const auto data = read_rom(params, part);
        expansion_rom_.insert(expansion_rom_.end(), data.begin(), data.end());
      }
    }
    if (disk_tracks > 0) {
      disk_bios_ = read_rom(params, kDiskBios);
      disk_program_ = read_rom(params, kDiskProgram);
      disks_ = std::make_unique<DiskController>(disk_tracks, kClockHz);
    }
    accelerate_ = sync.get_bool("accelerate");
    printer_fitted_ = sync.get_bool("printer");

    for (Cassette& cassette : cassettes_) {
      cassette.add_buttons(controller_);
    }
    add_power_buttons();
    for (Cassette& cassette : cassettes_) {
      cassette.set_slot_number(bay_.attach(cassette));
    }
    if (disks_) {
      disks_->attach(bay_);
      light_.watch(disks_->station());
    }

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(cop_domain_);
    if (expansion_) {
      expansion_ram_domain_.rebind(expansion_->ram());
      expansion_rom_domain_.rebind(std::span<std::uint8_t>(expansion_rom_));
      add_domain(expansion_ram_domain_);
      add_domain(expansion_rom_domain_);
    }
    if (disks_) {
      disk_bios_domain_.rebind(std::span<std::uint8_t>(disk_bios_));
      disk_program_domain_.rebind(std::span<std::uint8_t>(disk_program_));
      add_domain(disk_bios_domain_);
      add_domain(disk_program_domain_);
      offer<DriveActivity>(disks_->station());
      offer<DiskInfo>(disks_->station());
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassettes_[0]);
    offer<DriveLight>(light_);
    if (printer_fitted_) {
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    keyboard_.sample(input);
    for (Cassette& cassette : cassettes_) {
      cassette.sample(input);
    }
    run_whole_frame();
    for (int extra = 1; extra < kTapeSpeed && accelerate_ && tape_playing(); ++extra) {
      frame_cycle_ -= kFrameClocks;
      run_whole_frame();
    }
    printer_.catch_up(clock_);
    if (disks_) {
      disks_->station().catch_up(clock_);
    }
    if (display_shown_) {
      draw_display();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int lines = display_shown_ ? kAllLines : kVisibleLines;
    return {framebuffer_.data(), kVisibleDots, lines, kVisibleDots, kVirtualWidth, lines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    display_shown_ = has_display_ && settings.get_bool("line_display");
    printer_.set_bit_length(kClockHz / std::stoi(settings.get_string("printer_speed")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("newbrain", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("reset_left", reset_left_);
      archive.sync("power_left", power_left_);
      archive.sync("bus_taken", bus_taken_);
      archive.sync("controller_wait", controller_wait_);
      archive.sync("enable", enable_);
      archive.sync("mode", mode_);
      archive.sync("picture_address", picture_address_);
      archive.sync("clock_interrupt", clock_interrupt_);
      archive.sync("controller_interrupt", controller_interrupt_);
      archive.sync("row", row_);
      archive.sync("latched_keys", latched_keys_);
      archive.sync("keys", keys_);
      archive.sync("latch_open", latch_open_);
      archive.sync("tape_out", tape_out_);
      archive.sync("motor_lines", motor_lines_);
      archive.sync("segments", segments_);
      archive.sync_array("relay_drops", std::span(relay_drops_));
      cpu_.sync_state(archive);
      cop_.sync_state(archive);
      picture_.sync_state(archive);
      display_.sync_state(archive);
      if (expansion_) {
        expansion_->sync_state(archive);
      }
      if (disks_) {
        archive.section("disk_processor", 1, [&] {
          archive.sync("wait", disk_wait_);
          disk_cpu_.sync_state(archive);
        });
        disks_->sync_state(archive);
      }
      for (Cassette& cassette : cassettes_) {
        cassette.sync_state(archive);
      }
    });
    if (archive.is_reading()) {
      printer_.restart();
    }
  }

private:
  class Light final : public DriveLight {
  public:
    explicit Light(const std::array<Cassette, 2>& cassettes) : cassettes_(cassettes) {}
    void watch(const Upd765Station& disks) { disks_ = &disks; }
    [[nodiscard]] bool light_on() const override {
      return disk_busy() || cassettes_[0].light_on() || cassettes_[1].light_on();
    }
    [[nodiscard]] std::string light_label() const override {
      if (disk_busy()) {
        return "Disk";
      }
      return cassettes_[0].light_on() || !cassettes_[1].light_on() ? "Tape" : "Tape 2";
    }

  private:
    [[nodiscard]] bool disk_busy() const { return disks_ != nullptr && disks_->busy(); }

    const std::array<Cassette, 2>& cassettes_;
    const Upd765Station* disks_ = nullptr;
  };

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    reset_left_ = kResetClocks;
    power_left_ = kPowerClocks;
    display_.power_on();
    if (expansion_) {
      expansion_->power_on();
    }
    cpu_.Reset();
    restart();
    cop_.power_on();
  }
  // The machine has no button for it; the expansion's socket has the line.
  void reset_line() override {
    reset_left_ = kLineClocks;
    cpu_.ResetLine();
    if (expansion_) {
      expansion_->reset();
    }
    restart();
    cop_.reset();
  }
  void restart() {
    if (disks_) {
      disks_->reset(clock_);
      disk_wait_ = 0;
    }
    write_enable(0);
    mode_ = 0;
    clock_interrupt_ = false;
    bus_taken_ = 0;
    controller_wait_ = kControllerClocks;
    row_ = 0;
    keys_ = kNoKeys;
    latched_keys_ = 0;
    latch_open_ = false;
    tape_out_ = false;
    motor_lines_ = kMotorLines[0] | kMotorLines[1];
    for (std::size_t index = 0; index < cassettes_.size(); ++index) {
      relay_drops_[index] = 0;
      cassettes_[index].motor(false);
    }
  }

  // ---- time ----
  void run_whole_frame() {
    int next_line = 0;
    for (int line = 0; line < kLines; ++line) {
      next_line += kLineClocks;
      start_line(line);
      while (frame_cycle_ < next_line) {
        run_clock();
      }
    }
  }
  void run_clock() {
    if (reset_left_ > 0 || reset_held_) {
      reset_left_ = std::max(0, reset_left_ - 1);
      advance_clock(1);
      return;
    }
    if (bus_taken_ > 0) {
      --bus_taken_;
    } else {
      cpu_.ExecuteOne();
    }
    if (disks_ && disks_->running()) {
      if (disk_wait_ > 0) {
        --disk_wait_;
      } else {
        disk_cpu_.ExecuteOne();
      }
    }
    advance_clock(1);
    --controller_wait_;
    if (controller_wait_ == 0) {
      controller_wait_ = kControllerClocks;
      cop_.step();
    }
  }

  void start_line(int line) {
    power_left_ = std::max(0, power_left_ - kLineClocks);
    for (std::size_t index = 0; index < cassettes_.size(); ++index) {
      if (clock_ >= relay_drops_[index]) {
        cassettes_[index].motor(false);
      }
    }
    if (line == 0) {
      clock_interrupt_ = true;
      update_interrupt();
    }
    const int picture_line = line - kFirstPictureLine;
    if (picture_line < 0 || picture_line >= Picture::kLines) {
      return;
    }
    if (picture_line == 0) {
      picture_.begin(picture_address_);
    }
    const auto dots = std::span(framebuffer_)
                          .subspan(static_cast<std::size_t>(picture_line + kTopBorder) * kVisibleDots + kLeftBorder)
                          .first<Picture::kDots>();
    if ((enable_ & kPictureOn) == 0) {
      std::ranges::fill(dots, kBlack);
      return;
    }
    const int bytes = picture_.draw_line(ram_, mode_, dots);
    if (bytes > 0) {
      bus_taken_ = kBusHandover + bytes * ((mode_ & Picture::kWide) != 0 ? 2 : 4);
    }
  }

  void update_interrupt() { cpu_.FlagI = (clock_interrupt_ && (enable_ & kClockOff) == 0) || controller_interrupt_; }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (expansion_ && power_left_ == 0) {
      return peek_paged(address);
    }
    const int block = power_left_ > 0 ? kStartBlock : address / static_cast<int>(kBlockSize);
    if (block >= kFirstRomBlock) {
      return rom_[static_cast<std::size_t>(block - kFirstRomBlock) * kBlockSize + address % kBlockSize];
    }
    return address < kRamSize && power_left_ == 0 ? ram_[address] : std::uint8_t{0xFF};
  }
  [[nodiscard]] std::uint8_t peek_paged(std::uint16_t address) const { return peek_place(expansion_->find(address)); }
  [[nodiscard]] std::uint8_t peek_place(const Expansion::Place& place) const {
    switch (place.memory) {
    case Expansion::Memory::MachineRam:
      return ram_[place.at];
    case Expansion::Memory::MachineRom:
      return rom_[place.at];
    case Expansion::Memory::Ram:
      return expansion_->ram()[place.at];
    case Expansion::Memory::Rom:
      return expansion_rom_[place.at];
    case Expansion::Memory::Card:
      return disks_ ? disk_bios_[place.at] : std::uint8_t{0xFF};
    case Expansion::Memory::Nothing:
      break;
    }
    return 0xFF;
  }
  void poke_place(const Expansion::Place& place, std::uint8_t value) {
    if (place.memory == Expansion::Memory::MachineRam) {
      ram_[place.at] = value;
    } else if (place.memory == Expansion::Memory::Ram) {
      expansion_->ram()[place.at] = value;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (expansion_) {
      poke_place(expansion_->find(address), value);
      return;
    }
    if (address < kRamSize) {
      ram_[address] = value;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (power_left_ == 0) {
      poke(address, value);
    }
  }

  // ---- the disk controller's Z80 ----
  // It is held until the computer gives its bus up, at the end of a memory cycle or of the picture's line, and the
  // computer until it has it back.
  Expansion::Place disk_window(std::uint16_t address) {
    constexpr int kDiskWaits = 4;
    constexpr int kComputerWaits = 6;
    disk_wait_ = bus_taken_ + kDiskWaits;
    bus_taken_ += kComputerWaits;
    const DiskController::Window window = disks_->window(address);
    return window.paged ? expansion_->find_in_set(window.address, window.set) : expansion_->find(window.address);
  }
  std::uint8_t read_from_disk_processor(std::uint16_t address) {
    return address < DiskController::kRomSize ? disk_program_[address] : peek_place(disk_window(address));
  }
  void write_from_disk_processor(std::uint16_t address, std::uint8_t value) {
    if (address >= DiskController::kRomSize) {
      poke_place(disk_window(address), value);
    }
  }

  // ---- ports: A4 to A2 choose one, A1 and A0 or A6 what it does ----
  std::uint8_t read_port(std::uint16_t port) {
    if (expansion_) {
      if (const auto value = read_expansion_port(port & 0xFF)) {
        return *value;
      }
    }
    switch ((port >> 2) & 7) {
    case 1:
      if ((port & 3) == 0) {
        clear_clock_interrupt();
      } else if ((port & 3) == 2) {
        return cop_.host_read();
      }
      return 0xFF;
    case 5:
      return (port & 2) == 0 ? read_first_status() : read_second_status();
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (expansion_ && write_expansion_port(port, value)) {
      return;
    }
    switch ((port >> 2) & 7) {
    case 1:
      if ((port & 3) == 0) {
        clear_clock_interrupt();
      } else if ((port & 3) == 2) {
        cop_.host_write(value);
      } else if ((port & 3) == 3) {
        write_enable(value);
      }
      break;
    case 2: {
      // the lowest bits are wired: the counter begins at the row's first character
      const int start = (mode_ & Picture::kWide) != 0 ? 4 : 2;
      picture_address_ = static_cast<std::uint16_t>((value << 7) | (port & 0x40) | start);
      break;
    }
    case 3:
      mode_ = value;
      break;
    default:
      break;
    }
  }
  // The expansion interface decodes the whole of the port's low byte and answers for its own ports: nothing if this is
  // one of the machine's. Its serial chip has nobody at the other end, and its analogue inputs are open.
  [[nodiscard]] static std::optional<std::uint8_t> read_expansion_port(int port) {
    constexpr std::uint8_t kSwitches = 0xFF; // a normal picture of 40 columns, power from the mains
    constexpr std::uint8_t kTransmitterReady = 0x02;
    if (port == 0x15) {
      return kSwitches;
    }
    if (port == kSerialStatus) {
      return kTransmitterReady;
    }
    if (port < 0x04 || port == 0x17 || port >= kEndOfPorts) {
      return std::uint8_t{0xFF};
    }
    if ((port >= 0x10 && port < 0x14) || port > kSerialStatus) {
      return std::uint8_t{0};
    }
    return std::nullopt;
  }
  bool write_expansion_port(std::uint16_t port, std::uint8_t value) {
    constexpr std::uint16_t kControlSelect = 0x0100; // A8
    constexpr std::uint16_t kDiskSelect = 0x0200;    // A9
    const int number = port & 0xFF;
    if (number == 0xFF && (port & kDiskSelect) != 0 && disks_ && disks_->write_call(value, clock_)) {
      disk_cpu_.Reset();
    }
    if (number == 0xFF && (port & kControlSelect) != 0) {
      expansion_->write_control(value);
    } else if (number == 0x02) {
      expansion_->write_page(port, value);
    }
    return number < 0x04 || number == 0x05 || number >= 0x10;
  }
  void clear_clock_interrupt() {
    clock_interrupt_ = false;
    update_interrupt();
  }
  void write_enable(std::uint8_t value) {
    if (((value ^ enable_) & kPrinterOut) != 0) {
      printer_.line((value & kPrinterOut) != 0, clock_);
    }
    enable_ = value;
    update_interrupt();
  }

  std::uint8_t read_first_status() {
    std::uint8_t status = kStatusIdle;
    // no expansion, 40 columns to start with, the cassette, and no call
    if (((enable_ >> kSelectLow) & 3) != 2 || tape_level()) {
      status |= 0x01;
    }
    // Whether the power has settled is the first of the four inputs here. The later ROMs (series 2 and 2.0) look for it
    // at the third and wait for ever if it isn't there, so their machines must have had it there.
    constexpr int kPowerInput = 0;
    constexpr int kConsoleInput = 1; // low: the picture is the console
    constexpr int kLaterPowerInput = 2;
    const int input = (enable_ >> kSelectHigh) & 3;
    const bool is_power = input == kPowerInput || (later_board_ && input == kLaterPowerInput);
    if (is_power ? power_left_ > 0 : input != kConsoleInput) {
      status |= 0x02;
    }
    if (!clock_interrupt_) {
      status |= kClockQuiet;
    }
    if (!controller_interrupt_) {
      status |= kControllerQuiet;
    }
    return status;
  }
  std::uint8_t read_second_status() {
    // nothing is plugged into the V24 socket: its line is quiet and it may be sent to
    std::uint8_t status = kStatusIdle | kReceiveIdle;
    if (tape_level()) {
      status |= kTapeLevel;
    }
    if (!printer_fitted_) {
      status |= kPrinterBusy;
    }
    return status;
  }

  // ---- the cassettes ----
  [[nodiscard]] bool tape_playing() const { return cassettes_[0].playing() || cassettes_[1].playing(); }
  bool tape_level() {
    bool level = false;
    for (Cassette& cassette : cassettes_) {
      if (cassette.playing() && cassette.ear()) {
        level = true;
      }
    }
    return level;
  }
  void update_motors() {
    for (std::size_t index = 0; index < cassettes_.size(); ++index) {
      const bool driven = latch_open_ && (motor_lines_ & kMotorLines[index]) == 0;
      if (driven) {
        relay_drops_[index] = kNever;
        cassettes_[index].motor(true);
      } else if (relay_drops_[index] == kNever) {
        relay_drops_[index] = clock_ + kRelayHolds;
      }
    }
  }

  // ---- the COP420's side ----
  std::uint8_t read_g() const {
    // the contacts come to three pins of port G and one of IN
    return static_cast<std::uint8_t>((controller_interrupt_ ? kTaken : 0) | (keys_ & 0x0A) | ((keys_ & 0x01) << 2));
  }
  std::uint8_t read_in() const { return static_cast<std::uint8_t>(0x0E | ((keys_ >> 2) & 1)); }
  void write_g(std::uint8_t value) {
    controller_interrupt_ = (value & kTaken) != 0;
    update_interrupt();
    motor_lines_ = value;
    update_motors();
  }
  void write_d(std::uint8_t value) {
    const bool tape_out = (value & kTapeOut) != 0;
    if (tape_out != tape_out_) {
      tape_out_ = tape_out;
      for (Cassette& cassette : cassettes_) {
        cassette.output(tape_out);
      }
    }
    // While the latch is open a counter's row of the keyboard is on its way in and the character of the same number is
    // lit; as it closes the row's contacts are held for the COP420.
    const bool latch_open = (value & kLatchKeys) != 0;
    if ((value & kRowReset) == 0) {
      row_ = 0;
    } else if (latch_open && !latch_open_) {
      row_ = (row_ + 1) & (kRows - 1);
    }
    if (!latch_open && latch_open_) {
      latched_keys_ = static_cast<std::uint8_t>(keyboard_.line(static_cast<std::size_t>(row_)) & kNoKeys);
      polled_ = true;
    }
    if (latch_open) {
      keys_ = kNoKeys;
      display_.light(row_, segments_, clock_);
    } else {
      keys_ = latched_keys_;
    }
    latch_open_ = latch_open;
    update_motors();
  }

  // ---- the model AD's display ----
  void draw_display() {
    const auto window = std::span(framebuffer_).subspan(static_cast<std::size_t>(kVisibleLines) * kVisibleDots);
    std::ranges::fill(window, kWindow);
    display_.draw(clock_, window.data() + kDisplayMargin * kVisibleDots + kLeftBorder, kVisibleDots);
  }

  // ---- emu::OnScreenKeyboard, emu::Printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"newbrain"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printer_.printed(); }

  static constexpr int kRows = 16;
  static constexpr int kSerialStatus = 0x18;
  static constexpr int kEndOfPorts = 0x20;

  const bool has_display_;
  std::vector<std::uint8_t> character_rom_;
  std::vector<std::uint8_t> controller_rom_;
  std::vector<std::uint8_t> rom_;
  std::unique_ptr<Expansion> expansion_; // if it is there
  std::vector<std::uint8_t> expansion_rom_;
  std::unique_ptr<DiskController> disks_; // if it is there; then the expansion is too
  std::vector<std::uint8_t> disk_bios_;
  std::vector<std::uint8_t> disk_program_;
  DiskCpu disk_cpu_{DiskProcessorLink{this}};
  int disk_wait_ = 0; // clocks its processor is held for
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(kRamSize);
  Cpu cpu_;
  ControllerLink controller_link_;
  Controller cop_;
  Picture picture_;
  LineDisplay display_;
  MatrixKeyboard keyboard_;
  std::array<Cassette, 2> cassettes_;
  Light light_{cassettes_};
  SlotBay bay_;
  newbrain::SerialPrinter printer_;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kAllLines, kBlack);
  bool display_shown_ = false;
  bool accelerate_ = true;
  bool printer_fitted_ = true;

  int reset_left_ = 0; // clocks
  int power_left_ = 0;
  bool later_board_ = false; // what the ROMs from series 2 on expect
  int bus_taken_ = 0;
  int controller_wait_ = kControllerClocks;
  std::uint8_t enable_ = 0;
  std::uint8_t mode_ = 0;
  std::uint16_t picture_address_ = 0;
  bool clock_interrupt_ = false;
  bool controller_interrupt_ = false;

  int row_ = 0;                   // of the keyboard, and the display's character
  std::uint8_t latched_keys_ = 0; // the contacts as the latch took them
  std::uint8_t keys_ = kNoKeys;   // and as its outputs show them
  bool latch_open_ = false;
  bool tape_out_ = false;
  std::uint8_t motor_lines_ = 0;
  std::uint16_t segments_ = 0; // the shift register
  std::array<std::int64_t, 2> relay_drops_{};

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cop_domain_{"COP420 RAM", cop_.ram()};
  ByteSpanDomain expansion_ram_domain_{"Expansion RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain expansion_rom_domain_{"Expansion ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain disk_bios_domain_{"CP/M ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain disk_program_domain_{"Disk controller ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t ProcessorLink::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t ProcessorLink::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void ProcessorLink::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}
std::uint8_t ProcessorLink::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void ProcessorLink::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }

std::uint8_t DiskProcessorLink::ReadMemory(std::uint16_t address) { return machine_->read_from_disk_processor(address); }
void DiskProcessorLink::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->write_from_disk_processor(address, value);
}
std::uint8_t DiskProcessorLink::ReadHardware(std::uint16_t port) {
  return machine_->disks_->read_port(port, machine_->clock_);
}
void DiskProcessorLink::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->disks_->write_port(port, value, machine_->clock_);
}

std::uint8_t ControllerLink::read_g() { return machine_->read_g(); }
std::uint8_t ControllerLink::read_in() { return machine_->read_in(); }
// What is being written comes back with what is read.
bool ControllerLink::read_si() { return machine_->tape_level() != machine_->tape_out_; }
void ControllerLink::write_g(std::uint8_t value) { machine_->write_g(value); }
void ControllerLink::write_d(std::uint8_t value) { machine_->write_d(value); }
void ControllerLink::clock_out(bool so) {
  machine_->segments_ = static_cast<std::uint16_t>((machine_->segments_ << 1) | (so ? 1 : 0));
}

class NewBrainFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"newbrain",
                                "",
                                "Grundy NewBrain",
                                "Grundy NewBrain",
                                "Vitrine contributors",
                                "The British computer that was to be the BBC's: a BASIC compiler, 80 columns, graphics "
                                "of 640 dots, and on the model AD a line of text in its own case.",
                                "Grundy",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz, and National Semiconductor COP420", "TTL, 80x25 text and 640x250 bitmap", "", "32K",
         "two cassettes, floppy disks"},
        {"ad", "", "TTL, 80x25 text and 640x250 bitmap; 16-character vacuum fluorescent display", "", "", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The model AD has a display of sixteen characters in its own case.", kModelAd,
                      {{kModelA, "NewBrain A"}, {kModelAd, "NewBrain AD"}});
      std::vector<SettingOption> sets;
      for (const RomSet& set : rom_sets()) {
        sets.push_back({set.id, set.label});
      }
      schema.add_enum("rom", "ROM", "The version of the operating system and of BASIC.", "1.91", std::move(sets));
      schema.add_bool("expansion", "Expansion interface",
                      "64K more memory and the paged system in ROM. The machine starts with a menu: New Line there "
                      "starts BASIC.",
                      false);
      schema.add_enum("disks", "Disk controller",
                      "Two disk drives and CP/M 2.2, with the expansion interface that they need. Drives of 80 tracks "
                      "are for disks of 800K, those of 40 for disks of 400K and 200K.",
                      "0",
                      {{"0", "None"}, {"40", "Two drives, 40 tracks"}, {"80", "Two drives, 80 tracks"}});
      schema.add_bool("printer", "Printer",
                      "A printer on the serial socket. Without one, programs wait for it for ever.", true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "While a tape plays the whole machine runs eight times as fast; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("line_display", "Show the model AD's display", "Its sixteen characters, below the picture.",
                      true);
      schema.add_enum(
          "printer_speed", "Printer's speed",
          "In bits a second: what a program has opened the printer with, 9600 if it says nothing.", "9600",
          {{"9600", "9600"}, {"4800", "4800"}, {"2400", "2400"}, {"1200", "1200"}, {"600", "600"}, {"300", "300"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomPart& part, bool required) {
        const auto known = [&part](const FirmwareRequirement& other) { return other.id == part.firmware; };
        if (std::ranges::none_of(list, known)) {
          list.push_back({part.firmware, part.label, required, {{part.sha1, part.size, part.label}}});
        }
      };
      add(kCharacters, true);
      add(kController, true);
      for (const RomSet& set : rom_sets()) {
        for (const RomPart& part : set.parts) {
          add(part, &set == &rom_sets().front());
        }
      }
      for (const RomPart& part : kExpansionRoms) {
        add(part, false);
      }
      add(kDiskBios, false);
      add(kDiskProgram, false);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(newbrain::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<NewBrain>(params);
  }
};

} // namespace

const emu::CoreFactory& newbrain_factory() {
  static const NewBrainFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
