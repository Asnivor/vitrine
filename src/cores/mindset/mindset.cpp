// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/mame/misc/mindset.cpp (the ports, the traps and what the microcontrollers are wired to)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Mindset (1984): an 80186 at 6 MHz with a graphics coprocessor that moves blocks of pixels, built by people who
// had left Atari. It runs MS-DOS, and enough of IBM's software to be useful: the ports of a PC lie in a range that is
// only watched. Each access there is noted, a DMA channel takes the note to memory, and an interrupt has the BIOS act
// on it.
//
//   0000-7FFF  watched                   8280  the system's 8042, to which the keyboard's 8749 talks
//   8040-8048  the notes                 82A0  the sound's 8042
//   8050-8062  the floppy drives         8300  the graphics coprocessor
//   8080-81FF  six expansion modules     8320  the display
//
// See docs/mindset.md.

#include "cores/mindset/mindset.h"

#include "common/least.h"
#include "cores/mindset/coprocessor.h"
#include "cores/mindset/display.h"
#include "cores/mindset/keyboard.h"
#include "cores/shared/i80186_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 6'000'000;
constexpr std::size_t kRamBytes = 0x40000;
constexpr std::size_t kVideoBytes = 0x8000;
constexpr std::size_t kRomBytes = 0x8000;
constexpr std::size_t kControllerRomBytes = 0x800;
constexpr std::uint32_t kVideoStart = mindset::Coprocessor::kVideoStart;
constexpr std::uint32_t kRomStart = 0xF8000;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

struct Rom {
  const char* id;
  const char* description;
  const char* sha1;
  std::size_t size;
};
constexpr std::array<Rom, 5> kRoms = {{
    {"mindset.bios.even", "Mindset: BIOS 1.7, even bytes", "676f30f170c14174dbff3b5cbf98d0f23472b7c4", kRomBytes / 2},
    {"mindset.bios.odd", "Mindset: BIOS 1.7, odd bytes", "39105eacdd7ddc13e449e2c32743e828bef33595", kRomBytes / 2},
    {"mindset.system", "Mindset: system controller (8042)", "2f0bf5b134dc703cbc72e0c6df5b7beda1b39e70",
     kControllerRomBytes},
    {"mindset.sound", "Mindset: sound controller (8042)", "30cdc0dedaa5246f4952df452a99ca22e3cd0636",
     kControllerRomBytes},
    {"mindset.keyboard", "Mindset: keyboard controller (8749), 3.0", "1d01dbda4730f26125ba2564a608c2f8ddfc05b3",
     kControllerRomBytes},
}};

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const Rom& rom) {
  auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error(std::string("The Mindset needs its firmware (") + rom.id + "): see the firmware manager.");
  }
  return std::move(*data);
}

// The four microcontrollers' time is in sevenths of a CPU clock: the system's runs at half 14.318 MHz, the others at
// 6 MHz, and each instruction cycle is fifteen of their clocks.
constexpr std::int64_t kFineClocks = 7;
constexpr std::int64_t kSystemCycle = 88;
constexpr std::int64_t kOtherCycle = 105;

class Mindset final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Mindset(const CoreCreateParams& params)
      : MachineBase("Mindset Controller", kClockHz, mindset::Display::kFrameClocks), ram_(kRamBytes),
        video_memory_(kVideoBytes), rom_(load_bios(params)), system_rom_(load_rom(params, kRoms[2])),
        sound_rom_(load_rom(params, kRoms[3])), keyboard_rom_(load_rom(params, kRoms[4])),
        stereo_module_(params.sync_settings.get_bool("stereo_module")), display_(video_memory_),
        coprocessor_(ram_, video_memory_, rom_), keyboard_(controller_),
        drives_{PcDriveSlot({"drive_a", "Drive A", PcDriveSlot::extensions()},
                            devices::FloppyDriveProfile::kFloppy525Pc360, "5.25inch", kClockHz),
                PcDriveSlot({"drive_b", "Drive B", PcDriveSlot::extensions()},
                            devices::FloppyDriveProfile::kFloppy525Pc360, "5.25inch", kClockHz)},
        system_cpu_({this}, system_rom_, kControllerRam, devices::Mcs48<SystemLink>::Variant::Upi41),
        keyboard_cpu_({this}, keyboard_rom_, kControllerRam),
        sound_cpus_{SoundCpu({this, 0}, sound_rom_, kControllerRam, SoundCpu::Variant::Upi41),
                    SoundCpu({this, 1}, sound_rom_, kControllerRam, SoundCpu::Variant::Upi41)},
        unit_(*this) {
    add_power_buttons();
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      floppy_.drives[i] = &drives_[i].drive();
      reports_.attach(drives_[i]);
      media_.attach(drives_[i]);
    }
    // READY isn't wired, so the controller finds every drive ready, whether there is one or not.
    floppy_.ready_tied = true;
    floppy_.ready_all_units = true;
    floppy_.ready_changes_share_irq = true;
    floppy_.clock_8mhz = true;
    floppy_.configure_timing(kClockHz);

    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_memory_);
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    using mindset::Display;
    constexpr int kVirtualWidth = 640;
    constexpr int kVirtualHeight = 480;
    return {display_.picture().data(), Display::kWidth, Display::kHeight,
            Display::kWidth,           kVirtualWidth,   kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mindset", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_memory", std::span(video_memory_));
      archive.sync("copy_done", copy_done_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("floppy_line", floppy_line_);
      archive.sync("floppy_interrupt", floppy_interrupt_);
      archive.sync("floppy_quiet_until", floppy_quiet_until_);
      archive.sync("transfer_count", transfer_count_);
      archive.sync("note_interrupt", note_interrupt_);
      archive.sync_array("notes", std::span(notes_));
      archive.sync("notes_written", notes_written_);
      archive.sync("notes_read", notes_read_);
      archive.sync("system_port", system_port_);
      archive.sync("keyboard_ports", keyboard_ports_);
      archive.sync("system_time", system_time_);
      archive.sync("keyboard_time", keyboard_time_);
      for (std::size_t i = 0; i < sound_cpus_.size(); ++i) {
        archive.section(i == 0 ? "sound_left" : "sound_right", 1, [&] {
          archive.sync("time", sound_time_[i]);
          archive.sync("wave", wave_[i]);
          archive.sync("loudness", loudness_[i]);
          archive.sync("level", level_[i]);
          sound_cpus_[i].sync_state(archive);
        });
      }
      archive.section("system", 1, [&] { system_cpu_.sync_state(archive); });
      archive.section("keys", 1, [&] { keyboard_cpu_.sync_state(archive); });
      display_.sync_state(archive);
      keyboard_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  // ---- the 80186's board (see I80186Unit) ----
  devices::X86Page page(std::uint32_t address) {
    if (address < kRamBytes) {
      return {&ram_[address], &ram_[address], 0};
    }
    if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      std::uint8_t* memory = &video_memory_[address - kVideoStart];
      return {memory, memory, 0};
    }
    if (address >= kRomStart) {
      return {&rom_[address - kRomStart], nullptr, 0};
    }
    return {nullptr, nullptr, 0};
  }
  std::uint8_t read_memory(std::uint32_t) { return 0xFF; }
  void write_memory(std::uint32_t, std::uint8_t) {}
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < kRamBytes) {
      return ram_[address];
    }
    if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      return video_memory_[address - kVideoStart];
    }
    return address >= kRomStart ? rom_[address - kRomStart] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < kRamBytes) {
      ram_[address] = value;
    } else if (address >= kVideoStart && address < kVideoStart + kVideoBytes) {
      video_memory_[address - kVideoStart] = value;
    }
  }

  std::uint16_t read_io(std::uint16_t port, std::uint16_t mask) {
    const std::uint16_t value = read_port(port, mask);
    update_lines();
    return value;
  }
  void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
    write_port(port, value, mask);
    update_lines();
  }
  std::uint8_t cascade_vector(int) { return 0xFF; } // there is no other interrupt controller

  void run_to(std::int64_t now) {
    if (now < clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    display_.run_to(now);
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
    }
    if (now > floppy_time_) {
      floppy_.clock(static_cast<int>(now - floppy_time_));
      floppy_time_ = now;
    }
    if (now >= copy_done_) {
      finish_copy();
    }
    run_controllers(now * kFineClocks);
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    // How long the CPU may run before the microcontrollers do: 8 us, about four of their instructions.
    constexpr std::int64_t kSlice = 48;
    std::int64_t next = least(clock_ + kSlice, display_.next_event(), copy_done_);
    for (const PcDriveSlot& drive : drives_) {
      next = std::min(next, drive.next_event());
    }
    return next;
  }

private:
  static constexpr int kControllerRam = 128;

  // ---- what the microcontrollers are wired to ----
  struct SystemLink {
    Mindset* machine;
    std::uint8_t port_in(int) const { return 0xFF; }
    void port_out(int port, std::uint8_t value) const {
      if (port == 2) {
        machine->system_port_ = value;
      }
    }
    std::uint8_t bus_in() const { return 0xFF; }
    void bus_out(std::uint8_t) const {}
    bool t0() const { return (machine->keyboard_ports_ & 0x4000) != 0; }
    bool t1() const { return !machine->floppy_interrupt_; }
    bool irq() const { return false; }
  };
  struct KeyboardLink {
    Mindset* machine;
    std::uint8_t port_in(int) const { return 0xFF; }
    void port_out(int port, std::uint8_t value) const {
      std::uint16_t& ports = machine->keyboard_ports_;
      ports = static_cast<std::uint16_t>(port == 1 ? (ports & 0xFF00) | value : (ports & 0x00FF) | value << 8);
    }
    std::uint8_t bus_in() const {
      machine->polled_ = true;
      return static_cast<std::uint8_t>(machine->keyboard_.scan(machine->keyboard_ports_, true));
    }
    void bus_out(std::uint8_t) const {}
    bool t0() const { return true; }
    bool t1() const { return (machine->keyboard_.scan(machine->keyboard_ports_, false) & 0x100) != 0; }
    bool irq() const { return false; }
  };
  struct SoundLink {
    Mindset* machine;
    std::size_t channel;
    std::uint8_t port_in(int) const { return 0xFF; }
    void port_out(int port, std::uint8_t value) const { machine->set_sound(channel, port, value); }
    std::uint8_t bus_in() const { return 0xFF; }
    void bus_out(std::uint8_t) const {}
    bool t0() const { return true; }
    bool t1() const { return true; }
    bool irq() const { return false; }
  };
  using SoundCpu = devices::Mcs48<SoundLink>;

  static std::vector<std::uint8_t> load_bios(const CoreCreateParams& params) {
    const auto even = load_rom(params, kRoms[0]);
    const auto odd = load_rom(params, kRoms[1]);
    std::vector<std::uint8_t> bios(kRomBytes);
    for (std::size_t i = 0; i < even.size(); ++i) {
      bios[i * 2] = even[i];
      bios[i * 2 + 1] = odd[i];
    }
    return bios;
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_memory_, std::uint8_t{0});
    reset_line();
  }

  void reset_line() override {
    copy_done_ = kNever;
    floppy_line_ = false;
    floppy_interrupt_ = false;
    floppy_quiet_until_ = 0;
    transfer_count_ = 0;
    note_interrupt_ = false;
    notes_written_ = 0;
    notes_read_ = 0;
    display_.reset();
    keyboard_.reset();
    floppy_.reset();
    for (PcDriveSlot& drive : drives_) {
      drive.drive().motor_on = false;
    }
    system_cpu_.reset();
    keyboard_cpu_.reset();
    for (SoundCpu& cpu : sound_cpus_) {
      cpu.reset();
    }
    for (std::size_t channel = 0; channel < sound_cpus_.size(); ++channel) {
      set_sound(channel, 2, 0);
      set_sound(channel, 1, kSilence);
    }
    unit_.reset();
    unit_.refresh_pages();
  }

  // ---- ports ----
  std::uint16_t read_port(int port, std::uint16_t mask) {
    if (port < 0x8000) {
      note(static_cast<std::uint16_t>(port | 0x8000), 0);
      return 0;
    }
    if (port >= 0x8080 && port < 0x8200) {
      return (mask & 0xFF) != 0 ? read_module((port - 0x8080) / 0x40, port) : std::uint16_t{0xFFFF};
    }
    switch (port) {
    case 0x8040:
      return take_note();
    case 0x8048:
      note_interrupt_ = false;
      return 0;
    case 0x8054: {
      const std::uint8_t value = floppy_.dma_read();
      count_transfer();
      return value;
    }
    case 0x805C:
      floppy_interrupt_ = false;
      return 0;
    case 0x8060:
      return floppy_.read_status();
    case 0x8062:
      return floppy_.read_data();
    case 0x8280:
    case 0x8282:
      return system_cpu_.host_read(port == 0x8282);
    case 0x82A0:
    case 0x82A2:
      return sound_cpus_[0].host_read(port == 0x82A2);
    case 0x8320:
      return display_.read_register();
    case 0x8322:
      return display_.control();
    default:
      return 0xFFFF;
    }
  }

  void write_port(int port, std::uint16_t value, std::uint16_t mask) {
    const auto byte = static_cast<std::uint8_t>(value);
    if (port < 0x8000) {
      note(static_cast<std::uint16_t>(port), value);
      return;
    }
    if (port >= 0x8080 && port < 0x80C0) {
      if (stereo_module_ && modules_answer() && (mask & 0xFF) != 0) {
        sound_cpus_[1].host_write((port & 2) != 0, byte);
      }
      return;
    }
    switch (port) {
    case 0x8050:
      write_floppy_control(byte);
      break;
    case 0x8054:
      floppy_.dma_write(byte);
      count_transfer();
      break;
    case 0x8058:
      transfer_count_ = value;
      break;
    case 0x8062:
      floppy_.write_data(byte);
      break;
    case 0x8280:
    case 0x8282:
      system_cpu_.host_write(port == 0x8282, byte);
      break;
    case 0x82A0:
    case 0x82A2:
      sound_cpus_[0].host_write(port == 0x82A2, byte);
      break;
    case 0x8300:
      start_copy();
      break;
    case 0x8320:
      display_.write_register(value);
      break;
    case 0x8322:
      display_.write_control(value);
      break;
    default:
      break;
    }
  }

  void update_lines() {
    const bool line = floppy_.int_pending() && clock_ >= floppy_quiet_until_;
    floppy_interrupt_ = floppy_interrupt_ || (line && !floppy_line_);
    floppy_line_ = line;
    auto& chip = unit_.peripherals();
    chip.set_interrupt_pin(0, floppy_interrupt_ || note_interrupt_);
    chip.set_interrupt_pin(1, display_.blanking_interrupt());
    chip.set_interrupt_pin(2, display_.position_interrupt());
    chip.set_interrupt_pin(3, (system_port_ & 0x80) == 0);
    chip.set_dma_request(1, floppy_.data_request() || notes_read_ < notes_written_);
  }

  // ---- the notes on accesses to a PC's ports ----
  void note(std::uint16_t port, std::uint16_t value) {
    if (notes_written_ + 2U <= notes_.size()) {
      notes_[notes_written_++] = port;
      notes_[notes_written_++] = value;
    }
  }
  std::uint16_t take_note() {
    if (notes_read_ >= notes_written_) {
      return 0;
    }
    const std::uint16_t value = notes_[notes_read_++];
    if (notes_read_ == notes_written_) {
      notes_read_ = 0;
      notes_written_ = 0;
      note_interrupt_ = true;
    }
    return value;
  }

  // ---- the floppy drives ----
  void write_floppy_control(std::uint8_t value) {
    // After a reset the controller looks at its drives for a while before it reports them. The BIOS forgets any
    // interrupt right after the reset, and then waits for that one.
    constexpr std::int64_t kFirstPoll = kClockHz / 1000;
    if ((value & 4) != 0) {
      floppy_.reset();
      floppy_quiet_until_ = clock_ + kFirstPoll;
    }
    const std::size_t selected = value & 1;
    drives_[selected].drive().motor_on = (value & 2) != 0;
    drives_[selected ^ 1].drive().motor_on = false;
  }
  void count_transfer() {
    if (transfer_count_ == 0) {
      floppy_.terminal_count();
    } else {
      --transfer_count_;
    }
  }

  // ---- the graphics coprocessor ----
  // What it draws is there at once, but it says that it is done after as long as its accesses take, each a bus cycle of
  // the CPU's: an estimate.
  void start_copy() {
    constexpr int kAccessClocks = 4;
    if (copy_done_ != kNever) {
      finish_copy();
    }
    copy_done_ = clock_ + std::int64_t{coprocessor_.start()} * kAccessClocks;
  }
  void finish_copy() {
    constexpr std::uint8_t kDone = 0x07;
    copy_done_ = kNever;
    video_memory_[mindset::Coprocessor::kStatus - kVideoStart + 1] |= kDone;
  }

  // ---- the modules ----
  // A line of the system's controller has the modules tell what they are instead of working.
  [[nodiscard]] bool modules_answer() const { return (system_port_ & 0x40) != 0; }
  std::uint16_t read_module(int slot, int port) {
    constexpr std::uint8_t kStereoModule = 0x13;
    if (slot != 0 || !stereo_module_) {
      return 0xFFFF;
    }
    return modules_answer() ? sound_cpus_[1].host_read((port & 2) != 0) : kStereoModule;
  }

  // ---- the microcontrollers ----
  // The one that is behind goes first, as the system's and the keyboard's talk to each other over a line.
  void run_controllers(std::int64_t until) {
    while (system_time_ < until || keyboard_time_ < until) {
      if (system_time_ <= keyboard_time_) {
        system_time_ += system_cpu_.step() * kSystemCycle;
      } else {
        keyboard_time_ += keyboard_cpu_.step() * kOtherCycle;
      }
    }
    const std::size_t channels = stereo_module_ ? 2 : 1;
    for (std::size_t channel = 0; channel < channels; ++channel) {
      while (sound_time_[channel] < until) {
        sound_time_[channel] += sound_cpus_[channel].step() * kOtherCycle;
      }
    }
  }

  static constexpr std::uint8_t kSilence = 0x80;

  // Port 1 is the wave and port 2 how loud it is. The machine's own channel is the left one, once a module gives the
  // right one.
  void set_sound(std::size_t channel, int port, std::uint8_t value) {
    constexpr int kFullLoudness = 255;
    constexpr int kFullVolume = 100;
    constexpr int kGain = 100;
    (port == 1 ? wave_ : loudness_)[channel] = value;
    const int level =
        (int{wave_[channel]} - kSilence) * loudness_[channel] * kGain / kFullLoudness * volume_ / kFullVolume;
    const int change = level - level_[channel];
    level_[channel] = level;
    if (change == 0) {
      return;
    }
    const std::int64_t behind = clock_ - sound_time_[channel] / kFineClocks;
    const auto time =
        static_cast<std::uint32_t>(std::clamp<std::int64_t>(std::int64_t{sound_time()} - behind, 0, frame_cycles_ - 1));
    const bool alone = !stereo_module_;
    synth_.add_delta(time, channel == 0 ? change : 0, channel == 1 || alone ? change : 0);
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"mindset"}; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> video_memory_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> system_rom_;
  std::vector<std::uint8_t> sound_rom_;
  std::vector<std::uint8_t> keyboard_rom_;
  bool stereo_module_;

  mindset::Display display_;
  mindset::Coprocessor coprocessor_;
  std::int64_t copy_done_ = kNever;
  mindset::Keyboard keyboard_;

  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Upd765 floppy_;
  std::int64_t floppy_time_ = 0;
  bool floppy_line_ = false;
  bool floppy_interrupt_ = false;
  std::int64_t floppy_quiet_until_ = 0;
  std::uint16_t transfer_count_ = 0;

  bool note_interrupt_ = false;
  std::array<std::uint16_t, 8> notes_{};
  std::uint8_t notes_written_ = 0;
  std::uint8_t notes_read_ = 0;

  std::uint8_t system_port_ = 0;
  std::uint16_t keyboard_ports_ = 0;
  std::int64_t system_time_ = 0;
  std::int64_t keyboard_time_ = 0;
  std::array<std::int64_t, 2> sound_time_{};
  std::array<std::uint8_t, 2> wave_{kSilence, kSilence};
  std::array<std::uint8_t, 2> loudness_{};
  std::array<int, 2> level_{};
  int volume_ = 75;
  devices::Mcs48<SystemLink> system_cpu_;
  devices::Mcs48<KeyboardLink> keyboard_cpu_;
  std::array<SoundCpu, 2> sound_cpus_;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I80186Unit<Mindset> unit_;
};

class MindsetFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mindset",
        "",
        "Mindset",
        "Mindset",
        "Olivier Galibert, Vitrine contributors",
        "A computer made for graphics: an 80186 with a coprocessor that moves blocks of pixels, "
        "512 colours and sampled sound. It runs MS-DOS and some of the IBM PC's software.",
        "Mindset Corporation",
        1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Intel 80186, 6 MHz; two Intel 8042 and an 8749", "Mindset graphics coprocessor, 16 of 512 colours",
         "8-bit converters, each played by an 8042", "256K, 32K video", "5.25\" floppy disk (uPD765)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Mindset with its memory full and two drives.", "mindset",
                      {{"mindset", "Mindset"}});
      schema.add_bool("stereo_module", "Stereo sound module", "The right channel, in the first expansion slot.", true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The machine's sound.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : kRoms) {
        list.push_back({rom.id, rom.description, true, {{rom.sha1, rom.size, rom.description}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = mindset::Keyboard::bindings();
    for (const char* direction : {"Left", "Right", "Up", "Down"}) {
      bindings[std::string("P1 ") + direction] = std::string("Pad1 ") + direction;
    }
    bindings["P1 Fire"] = "Pad1 A";
    bindings["P1 Fire 2"] = "Pad1 B";
    bindings["P1 Mouse Left"] = "Mouse Left";
    bindings["P1 Mouse Right"] = "Mouse Right";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mindset>(params);
  }
};

} // namespace

const emu::CoreFactory& mindset_factory() {
  static const MindsetFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
