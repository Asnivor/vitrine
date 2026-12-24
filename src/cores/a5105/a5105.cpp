// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The A 5105, the "Bildungscomputer" (BIC) that Robotron made for East Germany's schools from 1989: a Z80 at 3.75 MHz, a
// BASIC that follows the MSX's, a U82720 for the picture and two chips of Robotron's own, the VIS for its dots and the
// SVG for memory, keyboard, cassette and sound.
//
//   slot 0   the machine's ROM: 32K, and 8K at &8000        &40 &41   the disk unit's uPD765; &48 its motors and TC
//   slot 1   the disk unit's 16K of ROM at &4000            &80-&83   CTC: channel 2 is the 20 ms interrupt
//   slot 2   64K of RAM                                     &90-&93   PIO: port B has the tape and the joysticks' switch
//   slot 3   the module slot                                &98-&9E   the picture
//                                                           &A0 &A1   sound; &A8-&AB slots, keys, cassette
//
// Written from the ROM's own commented listing, the U82720's manual and Robotron's description of the two chips. What
// they leave out follows MAME's driver (src/mame/robotron/a5105.cpp, BSD-3-Clause). See docs/a5105.md.

#include "cores/a5105/a5105.h"

#include "cores/a5105/keyboard.h"
#include "cores/a5105/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/tape/formats/a5105_tape/a5105_tape.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 3'750'000; // the picture's 15 MHz by four
constexpr int kFrameCycles = 312 * 240;
constexpr int kSoundClockHz = kClockHz / 2;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kPageSize = 0x4000;
constexpr std::size_t kLowRomSize = 0x8000;
constexpr std::size_t kHighRomSize = 0x2000;
constexpr std::size_t kDiskRomSize = 0x4000;
constexpr int kSystemSlot = 0;
constexpr int kDiskSlot = 1;
constexpr int kRamSlot = 2;

// Port C of the SVG.
constexpr std::uint8_t kKeyColumn = 0x0F;
constexpr std::uint8_t kTapeMotorOff = 0x10;
constexpr std::uint8_t kTapeOutput = 0x20;
constexpr std::uint8_t kKeyClick = 0x80;
constexpr std::uint8_t kModeWord = 0x80; // of what is written to &AB: the ROM treats the SVG as an 8255
// Port B of the PIO.
constexpr std::uint8_t kSecondJoystick = 0x20;
constexpr std::uint8_t kKeyboardOn = 0x40;
constexpr std::uint8_t kTapeInput = 0x80;
// The disk unit's latch.
constexpr std::uint8_t kMotors = 0x07; // the ROM has drives 0 to 2; bit 3 is the precompensation
constexpr std::uint8_t kTerminalCount = 0x10;
constexpr std::uint8_t kDiskReset = 0x20;
// The sound's register that lets tones and noise through: a set bit does here, a clear one in the AY it follows.
constexpr int kSoundEnable = 7;
constexpr std::uint8_t kSoundEnableBits = 0x3F;

// The K 5601 drives: 80 tracks of five sectors of 1024 bytes on each of two sides.
constexpr devices::DiskGeometry kDiskGeometry{80, 2, 5, 1024, 1};

struct RomFile {
  const char* id;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<RomFile, 2> kSystemRoms = {{
    {"a5105.k1505_00", "A 5105 system ROM, &0000", kLowRomSize, "5c33139db9f59e50da5c76729752f8e653ae34ae"},
    {"a5105.k1505_80", "A 5105 system ROM, &8000", kHighRomSize, "7e5b587c59676e8549561117ea0b70234f439a94"},
}};
constexpr std::array<RomFile, 2> kDiskRoms = {{
    {"a5105.k5651_40", "K 5651 disk unit ROM, &4000", kDiskRomSize / 2, "9a7bbe6f0d180dd513c7854f441cee986c8d9765"},
    {"a5105.k5651_60", "K 5651 disk unit ROM, &6000", kDiskRomSize / 2, "7c16226be6c4c71013e8008fba9d2e9c5640b6a7"},
}};

class A5105;

struct Link {
  A5105* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class A5105 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit A5105(const CoreCreateParams& params)
      : MachineBase("Robotron A 5105", kClockHz, kFrameCycles), cpu_(Link{this}), keyboard_(controller_),
        cassette_({"cas", "bas"}, devices::read_a5105_tape, clock_, kClockHz),
        disks_(kDiskGeometry, {"img", "dmp", "dump", "td0", "imd", "hfe", "scp"}, kClockHz), light_(cassette_, disks_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    disk_unit_ = sync.get_bool("disk_unit");
    accelerate_ = sync.get_bool("accelerate");
    load_roms(params);
    connect_devices();

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (disk_unit_) {
      disks_.attach(bay_);
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(characters_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(light_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    while (frame_cycle_ < kFrameCycles) {
      if (clock_ >= next_event_) {
        run_devices();
      }
      if (wait_ > 0) {
        --wait_;
      } else if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    disks_.catch_up(clock_);
    video_.render();
    sound_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kClickShare = 4; // the click is a faint one
    const int volume = static_cast<int>(settings.get_int("volume"));
    sound_.set_volume(volume);
    click_.set_volume(volume / kClickShare);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("a5105", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("slots", slots_);
      archive.sync("port_c", port_c_);
      archive.sync("disk_latch", disk_latch_);
      archive.sync("sound_register", sound_register_);
      archive.sync("wait", wait_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("next_event", next_event_);
      cpu_.sync_state(archive);
      ctc_.sync_state(archive);
      pio_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      click_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      disks_.sync_state(archive);
    });
  }

private:
  // ---- construction ----
  static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomFile& rom) {
    auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
    if (!data || data->size() != rom.size) {
      throw std::runtime_error("The A 5105 needs its firmware (" + std::string(rom.id) + ", " + rom.label +
                               "): see the firmware manager.");
    }
    return std::move(*data);
  }
  void load_roms(const CoreCreateParams& params) {
    rom_.clear();
    for (const RomFile& file : kSystemRoms) {
      const auto data = load_rom(params, file);
      rom_.insert(rom_.end(), data.begin(), data.end());
    }
    if (disk_unit_) {
      for (const RomFile& file : kDiskRoms) {
        const auto data = load_rom(params, file);
        disk_rom_.insert(disk_rom_.end(), data.begin(), data.end());
      }
    }
    rom_domain_.rebind(rom_);
  }
  void connect_devices() {
    ctc_.set_zero_count_listener(
        [](void* machine, int channel, std::int64_t cycle) {
          static_cast<A5105*>(machine)->zero_count(channel, cycle);
        },
        this);
    pio_.in_pb = [this] {
      const bool tape = cassette_.playing() && cassette_.ear();
      tape_sound_.set_level(synth_, sound_time(), tape);
      return static_cast<std::uint8_t>(tape ? 0xFF : 0xFF & ~kTapeInput);
    };
    disks_.controller().clock_8mhz = true;
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kSoundClockHz, kClockHz, kFrameCycles);
  }

  // ---- power and reset ----
  void power_on() override {
    constexpr std::size_t kStripe = 128; // half the RAM chips' cells are read inverted
    for (std::size_t address = 0; address < ram_.size(); ++address) {
      ram_[address] = (address / kStripe) % 2 == 0 ? std::uint8_t{0x00} : std::uint8_t{0xFF};
    }
    video_.power_on();
    reset_line();
  }
  void reset_line() override {
    slots_ = 0;
    set_port_c(kTapeMotorOff);
    disk_latch_ = 0;
    sound_register_ = 0;
    wait_ = 0;
    last_fetch_ = 0;
    ctc_.reset();
    pio_.reset();
    video_.reset(clock_);
    sound_.update(synth_, frame_cycle_);
    sound_.reset();
    write_sound(0); // nothing is let through
    disks_.reset(clock_);
    cpu_.ResetLine();
    next_event_ = clock_;
  }

  // ---- time ----
  void run_devices() {
    ctc_.run_to(clock_);
    video_.run_to(clock_);
    schedule();
  }
  void schedule() {
    next_event_ = std::min(ctc_.next_event(), video_.next_line());
    update_interrupt();
  }
  // Channel 0 divides the clock for channel 2, whose 20 ms run on into channel 3.
  void zero_count(int channel, std::int64_t cycle) {
    if (channel == 0 || channel == 2) {
      ctc_.pulse_trigger(channel == 0 ? 2 : 3, cycle);
    }
  }

  // ---- interrupts: the CTC, then the PIO ----
  void update_interrupt() {
    cpu_.FlagI = ctc_.interrupt_request() || (ctc_.ieo(true) && pio_.interrupt_request());
  }
  void acknowledge_interrupt() {
    if (ctc_.interrupt_request()) {
      interrupt_vector_ = ctc_.acknowledge();
    } else if (ctc_.ieo(true) && pio_.interrupt_request()) {
      interrupt_vector_ = pio_.acknowledge();
    } else {
      interrupt_vector_ = 0xFF;
    }
    update_interrupt();
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else {
      pio_.reti();
    }
    update_interrupt();
  }

  // ---- memory: each 16K comes from one of four slots ----
  [[nodiscard]] int slot_of(std::uint16_t address) const { return (slots_ >> (address / kPageSize * 2)) & 3; }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    constexpr std::uint8_t kNothing = 0xFF;
    switch (slot_of(address)) {
    case kSystemSlot:
      return address < rom_.size() ? rom_[address] : kNothing;
    case kDiskSlot: {
      const std::size_t offset = static_cast<std::size_t>(address) - kPageSize;
      return address >= kPageSize && offset < disk_rom_.size() ? disk_rom_[offset] : kNothing;
    }
    case kRamSlot:
      return ram_[address];
    default:
      return kNothing;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (slot_of(address) == kRamSlot) {
      ram_[address] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    constexpr std::uint8_t kNothing = 0xFF;
    switch (port & 0xF8) {
    case 0x40:
      return port < 0x42 && disk_unit_ ? read_disk(port) : kNothing;
    case 0x80:
      if (port < 0x84) {
        const std::uint8_t value = ctc_.read(port & 3, clock_);
        schedule();
        return value;
      }
      return kNothing;
    case 0x90:
      return port < 0x94 ? pio_.read(port & 3) : kNothing;
    case 0x98:
      return video_.read(port, clock_);
    case 0xA8:
      return read_system(port & 3);
    default:
      return kNothing;
    }
  }
  void write_port(int port, std::uint8_t value) {
    switch (port & 0xF8) {
    case 0x40:
    case 0x48:
      if (disk_unit_) {
        write_disk(port, value);
      }
      break;
    case 0x80:
      if (port < 0x84) {
        ctc_.write(port & 3, value, clock_);
      }
      break;
    case 0x90:
      if (port < 0x94) {
        pio_.write(port & 3, value);
      }
      break;
    case 0x98:
      video_.write(port, value, clock_);
      break;
    case 0xA0:
      if (port == 0xA0) {
        sound_register_ = value & 0x0F;
      } else if (port == 0xA1) {
        write_sound(value);
      }
      break;
    case 0xA8:
      write_system(port & 3, value);
      break;
    default:
      break;
    }
    schedule();
  }

  // The SVG: slots, keys, port C, and setting one bit of it.
  [[nodiscard]] std::uint8_t read_system(int index) {
    switch (index) {
    case 0:
      return slots_;
    case 1:
      return read_keys();
    case 2:
      return port_c_;
    default:
      return 0xFF;
    }
  }
  void write_system(int index, std::uint8_t value) {
    switch (index) {
    case 0:
      slots_ = value;
      break;
    case 2:
      set_port_c(value);
      break;
    case 3:
      if ((value & kModeWord) == 0) {
        const int bit = 1 << ((value >> 1) & 7);
        set_port_c(static_cast<std::uint8_t>((value & 1) != 0 ? port_c_ | bit : port_c_ & ~bit));
      }
      break;
    default:
      break;
    }
  }
  [[nodiscard]] std::uint8_t read_keys() {
    polled_ = true;
    const std::uint8_t switches = pio_.output_b();
    if ((switches & kKeyboardOn) == 0) {
      return keyboard_.joystick((switches & kSecondJoystick) != 0 ? 1 : 0);
    }
    return keyboard_.column(port_c_ & kKeyColumn);
  }
  void set_port_c(std::uint8_t value) {
    port_c_ = value;
    cassette_.motor((value & kTapeMotorOff) == 0);
    cassette_.output((value & kTapeOutput) != 0);
    click_.set_level(synth_, sound_time(), (value & kKeyClick) != 0);
  }

  void write_sound(std::uint8_t value) {
    sound_.update(synth_, frame_cycle_);
    sound_.select_register(sound_register_);
    sound_.write(sound_register_ == kSoundEnable ? value ^ kSoundEnableBits : value);
  }

  // ---- the disk unit ----
  [[nodiscard]] std::uint8_t read_disk(int port) {
    disks_.catch_up(clock_);
    return (port & 1) == 0 ? disks_.controller().read_status() : disks_.controller().read_data();
  }
  void write_disk(int port, std::uint8_t value) {
    disks_.catch_up(clock_);
    if (port == 0x41) {
      disks_.controller().write_data(value);
    } else if (port >= 0x48) {
      const int rising = value & ~disk_latch_;
      disk_latch_ = value;
      disks_.set_motors((value & kMotors) != 0);
      if ((rising & kTerminalCount) != 0) {
        disks_.controller().terminal_count();
      }
      if ((rising & kDiskReset) != 0) {
        disks_.controller().reset();
      }
    }
  }

  // ---- loader acceleration ----
  // The ROM times the tape with the MSX's two loops, here at fixed places: one counts passes in C until the input
  // changes from E's bit 7, the other makes B passes and counts the changes in them. The passes before the next change
  // are made at once, and the tape moved on by their time, so each count is what it would have been.
  void skip_tape_wait(std::uint16_t address) {
    constexpr std::uint16_t kTimer = 0x0D04;
    constexpr std::uint16_t kWindow = 0x0CE8;
    if ((address != kTimer && address != kWindow) || slot_of(address) != kSystemSlot || cpu_.IFF1() ||
        cassette_.ear() != ((cpu_.Regs[Cpu::E] & 0x80) != 0)) {
      return;
    }
    constexpr std::int64_t kSpare = 3; // passes left for the loop itself, which must meet the change
    const std::int64_t edge = cassette_.deck().cycles_to_next_edge(clock_);
    const auto pass_over = [&](std::int64_t most, int cycles, int fetches) -> std::int64_t {
      const std::int64_t passes = std::min(edge / cycles - kSpare, most);
      if (edge < 0 || passes <= 0) {
        return 0;
      }
      cassette_.deck().advance(clock_, passes * cycles);
      auto& refresh = cpu_.Regs[Cpu::R];
      refresh = static_cast<std::uint8_t>((refresh & 0x80) | ((refresh + passes * fetches) & 0x7F));
      return passes;
    };
    if (address == kTimer) {
      auto& counter = cpu_.Regs[Cpu::C];
      counter = static_cast<std::uint8_t>(counter + pass_over(254 - std::int64_t{counter}, 41, 5));
    } else {
      auto& counter = cpu_.Regs[Cpu::B];
      counter = static_cast<std::uint8_t>(counter - pass_over(((counter + 255) & 0xFF), 62, 8));
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"a5105"}; }

  Cpu cpu_;
  devices::Z80Ctc ctc_;
  devices::Z80Pio pio_;
  a5105::Video video_;
  a5105::Keyboard keyboard_;
  devices::Ay3891x sound_;
  devices::OneBitBeeper click_{"key_click"};
  devices::OneBitBeeper tape_sound_{"tape_in"};
  Cassette cassette_;
  Upd765Station disks_;
  TapeAndDiskLight light_;
  SlotBay bay_;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> disk_rom_; // empty without the disk unit
  bool disk_unit_ = true;
  bool accelerate_ = true;
  std::uint8_t slots_ = 0;
  std::uint8_t port_c_ = 0;
  std::uint8_t disk_latch_ = 0;
  std::uint8_t sound_register_ = 0;
  std::uint8_t interrupt_vector_ = 0xFF;
  std::uint8_t last_fetch_ = 0;
  int wait_ = 0; // of the CPU
  std::int64_t next_event_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain picture_domain_{"Video RAM", video_.memory()};
  ByteSpanDomain characters_domain_{"Characters", video_.characters()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

// The SVG has the CPU wait a cycle in every opcode's fetch: the delays in the ROM's listing are counted so.
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  ++machine_->wait_;
  const std::uint8_t value = machine_->peek(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) {
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port & 0xFF); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port & 0xFF, value);
}
std::uint8_t Link::FetchDB() { return machine_->interrupt_vector_; }
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->skip_tape_wait(address);
  }
}
void Link::IRQACKCallback() {
  ++machine_->wait_;
  machine_->acknowledge_interrupt();
}

class A5105Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Robotron ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"a5105",
                                "",
                                "A 5105",
                                "Robotron A 5105",
                                "Vitrine contributors",
                                "East Germany's last school computer, the BIC: a Z80 with a BASIC that follows the MSX's, "
                                "sixteen colours, three voices, cassettes and disks.",
                                "Robotron",
                                1989};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "UA880D (a Zilog Z80A), 3.75 MHz",
         "U82720 (NEC uPD7220) with Robotron's VIS: 640x200 in 4 of 16 colours, 320x200 in 16",
         "Robotron's SVG (like an AY-3-8910): 3 tones, noise", "64K and 128K of video RAM",
         "cassette; disk unit: two 5.25-inch drives (U8272, a uPD765)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "a5105", {{"a5105", "A 5105"}});
      schema.add_bool("disk_unit", "Disk unit", "The K 5651 with two disk drives and its ROM. Off, BASIC has 16K more.",
                      true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The sound chip and the keys' click.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal as the machine reads it.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const RomFile& rom) {
        list.push_back({rom.id, rom.label, true, {{rom.sha1, rom.size, rom.label}}});
      };
      std::ranges::for_each(kSystemRoms, add);
      std::ranges::for_each(kDiskRoms, add);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return a5105::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<A5105>(params);
  }
};

} // namespace

const emu::CoreFactory& a5105_factory() {
  static const A5105Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
