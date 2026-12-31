// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald, Carl
// Derived from: MAME @ db241df3f0 src/mame/sharp/x68k.cpp (the wiring between the devices)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/x68000.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/x68000/bus.h"
#include "cores/x68000/disks.h"
#include "cores/x68000/firmware.h"
#include "cores/x68000/gamepads.h"
#include "cores/x68000/keyboard.h"
#include "cores/x68000/sasi.h"
#include "cores/x68000/video.h"
#include "devices/io/hd63450/hd63450.h"
#include "devices/io/mc68901/mc68901.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/rp5c15/rp5c15.h"
#include "devices/io/ym3802/ym3802.h"
#include "devices/io/z8530/z8530.h"
#include "devices/sound/msm6258/msm6258.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ym2151/ym2151.h"
#include "devices/storage/scsi/controllers/mb89352/mb89352.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <format>
#include <string>

namespace vitrine::cores {
namespace x68000 {
using namespace emu;

constexpr std::int64_t kMfpTicks = kTicksPerSecond / 4'000'000;
constexpr std::int64_t kSoundTicks = kTicksPerSecond / 4'000'000;
constexpr std::int64_t kDmaTicks = kTicksPerSecond / 10'000'000;
constexpr std::uint32_t kSerialClock = 5'000'000;
constexpr std::int64_t kScsiTicks = kTicksPerSecond / 5'000'000;
constexpr int kSoundClock = 4'000'000;
// The least and most a host frame lasts: a field, unless the CRTC is set to something no monitor would show.
constexpr std::int64_t kShortestFrame = kTicksPerSecond / 125;
constexpr std::int64_t kLongestFrame = kTicksPerSecond / 20;
// Each output passes an equal share: the YM2151 enters the summing amplifier through 3.9 kilohms and the MSM6258
// through 3.7 (Inside X68000 p. 260).
constexpr int kFmGain = 128;
constexpr int kAdpcmGain = kFmGain * 39 / 37;

// The internal SCSI controller's, which is fixed.
constexpr int kScsiVector = 0x6C;
// Its data register, and the longest the DMA controller is held for it, in steps of about 400 ns.
constexpr int kScsiData = 10;
constexpr int kScsiWaits = 1000;

constexpr std::size_t kStaticRamBytes = 0x4000;
constexpr std::uint8_t kStaticRamUnlock = 0x31;
// The ROM's table of what a new SRAM holds, found by the signature it begins with, and where the RAM's size is in it.
constexpr std::array<std::uint8_t, 8> kStaticRamSignature{0x82, 0x77, 0x36, 0x38, 0x30, 0x30, 0x30, 0x57};
constexpr std::size_t kStaticRamDefaults = 92;
constexpr std::size_t kStaticRamSize = 8;

constexpr std::uint32_t kNoPage = 0xFFFFFFFF;
constexpr std::size_t kMidiRoom = 4096;

int clock_rate(Model model, const std::string& switch_setting) {
  switch (model) {
  case Model::Xvi: return switch_setting == "10" ? 10'000'000 : 16'666'667;
  case Model::X68030: return 25'000'000;
  default: return 10'000'000;
  }
}

int ram_megabytes(Model model, const std::string& setting) {
  const int fitted = std::stoi(setting);
  return model == Model::X68030 ? std::max(fitted, 4) : fitted;
}

// The Sharp CZ-600 series' displays take three line rates.
devices::MonitorScan monitor_scan() {
  devices::MonitorScan scan;
  scan.line[0] = {1'500'000, 2'550'000};
  scan.line[1] = {3'000'000, 3'250'000};
  scan.line_bands = 2;
  scan.field = {4'500, 7'000};
  scan.relock_ms = 200;
  return scan;
}

class Machine;

class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}
  using Moira::sync;
  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // MC68000 User's Manual, Double Bus Fault: a second fault while the first is being taken stops the processor.
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  Machine& machine_;
};

// Moira's register and prefetch serializer onto an archive.
struct CpuArchive {
  StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("cpu", value);
    return *this;
  }
};

// The X68000's board. The 68000 is Moira, built privately with precise timing and bus and address errors; the chips are
// shared devices; the picture, disks, keyboard and pads are this folder's. Sources are in docs/x68000.md.
//
// Time is in 200 MHz ticks. Moira calls advance() at each bus boundary, which runs whichever devices have something to do
// by then: each says when its next event is, and is otherwise caught up when the program touches it. The DMA controller
// takes the bus in front of the CPU's accesses. The class lives in this file rather than a header because Moira is built
// in a private namespace for this core alone.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam,
                      public MidiOut {
public:
  explicit Machine(const CoreCreateParams& params)
      : model_(model_from(params.sync_settings.get_string("model"))),
        cpu_hz_(clock_rate(model_, params.sync_settings.get_string("speed"))),
        cpu_ticks_(static_cast<int>((kTicksPerSecond + cpu_hz_ / 2) / cpu_hz_)), roms_(load_roms(model_, params)),
        ram_(static_cast<std::size_t>(ram_megabytes(model_, params.sync_settings.get_string("ram"))) << 20),
        keyboard_(controller_), mouse_(controller_),
        gamepads_(controller_, pad_kind(params.sync_settings.get_string("port1")),
                  pad_kind(params.sync_settings.get_string("port2"))),
        disks_(model_ != Model::X68000) {
    if (model_ == Model::X68030) {
      cpu_.setModel(CPUModel::M68EC030);
    }
    ram_domain_.rebind(ram_);
    ipl_domain_.rebind(roms_.ipl);
    synth_.set_rates(kSoundClock, kAudioSampleRate);
    opm_.set_gain(kFmGain);
    adpcm_.set_output(true, true, kAdpcmGain);
    midi_fitted_ = params.sync_settings.get_bool("midi");
    put_settings(params.settings);
    // The clock keeps years from 1980.
    clock_.start("2010-01-01 09:00:00");
    clock_.write(13, 8);
    clock_.write(6, 1); // 1990-01-01, a Monday
    midi_sent_.reserve(kMidiRoom);
    format_static_ram();
    restart();
  }

  void restart() {
    supervisor_area_ = 0x2000;
    supervisor_blocks_ = 0;
    ram_page_ = kNoPage;
    system_ports_.fill(0);
    system_ports_[1] = 15;
    io_mask_ = 0;
    io_vector_ = 0;
    floppy_changed_ = false;
    nmi_ = false;
    nmi_blocked_ = false;
    mfp_ = {};
    mfp_.use_timer_b_for_serial(true);
    mfp_time_ = now_;
    dma_.reset();
    serial_.reset(serial_now());
    video_.reset();
    disks_.reset(now_);
    sasi_.reset();
    scsi_disk_.reset();
    scsi_.reset();
    keyboard_.reset(now_);
    mouse_.reset();
    gamepads_.reset();
    ports_.reset();
    midi_.reset(now_);
    ppi_port_c_output(0xFF, false, false);
    catch_up_sound();
    opm_.reset();
    adpcm_.reset();
    monitor_.reset();
    update_fm_outputs();
    update_mfp_inputs();
    update_requests();
    cpu_.reset();
    schedule();
  }

  // ---- time ----

  void advance(int clocks) {
    now_ += static_cast<std::int64_t>(clocks) * cpu_ticks_;
    if (now_ >= next_event_) {
      run_events();
    }
  }

  void run_events() {
    const std::int64_t target = now_;
    while (next_event_ <= target) {
      now_ = next_event_;
      if (video_.next_event() <= now_) {
        video_.run_to(now_);
        update_mfp_inputs();
      }
      if (mfp_event_ <= now_) {
        catch_up_mfp();
      }
      if (disks_.next_event() <= now_) {
        run_disks();
      }
      if (sasi_.next_event() <= now_) {
        sasi_.run_to(now_);
        update_requests();
      }
      if (scsi_event_ <= now_) {
        scsi_.run_to(now_ / kScsiTicks, disks_.hard_disk());
        update_requests();
      }
      if (adpcm_.next_event() * kSoundTicks <= now_) {
        catch_up_adpcm();
      }
      if (fm_event_ <= now_) {
        catch_up_fm();
      }
      if (keyboard_.next_event() <= now_) {
        const bool allowed = (system_ports_[4] & 8) != 0 && mfp_.receiver_ready();
        if (const int code = keyboard_.send(now_, allowed); code >= 0) {
          catch_up_mfp();
          mfp_.receive(static_cast<std::uint8_t>(code));
        }
      }
      if (mouse_.next_event() <= now_) {
        if (const int value = mouse_.send(now_); value >= 0) {
          serial_.receive(devices::Z8530::kChannelB, static_cast<std::uint8_t>(value), serial_now());
        }
      }
      if (midi_.next_event() <= now_) {
        midi_.run_to(now_);
      }
      serial_.advance(serial_now());
      schedule();
    }
    now_ = target;
    update_irq();
  }

  void schedule() {
    const int ticks = mfp_.next_timer_event();
    mfp_event_ = ticks == INT_MAX ? INT64_MAX : mfp_time_ + ticks * kMfpTicks;
    const std::int64_t fm = opm_.next_event();
    fm_event_ = fm == INT64_MAX ? INT64_MAX : fm * kSoundTicks;
    const std::int64_t adpcm = adpcm_.next_event();
    const std::int64_t scsi = scsi_.next_event();
    scsi_event_ = scsi == INT64_MAX ? INT64_MAX : scsi * kScsiTicks;
    const auto serial = static_cast<std::int64_t>(std::min<std::uint64_t>(serial_.next_event(), INT64_MAX));
    next_event_ = least(video_.next_event(), mfp_event_, disks_.next_event(), sasi_.next_event(),
                        adpcm == INT64_MAX ? INT64_MAX : adpcm * kSoundTicks, fm_event_, scsi_event_,
                        keyboard_.next_event(), mouse_.next_event(), midi_.next_event(), serial);
  }

  void catch_up_mfp() {
    const std::int64_t ticks = (now_ - mfp_time_) / kMfpTicks;
    if (ticks > 0) {
      mfp_time_ += ticks * kMfpTicks;
      mfp_.clock(static_cast<int>(ticks));
    }
    if (const int command = mfp_.take_transmitted(); command >= 0) {
      keyboard_.command(static_cast<std::uint8_t>(command), now_);
      update_mouse_control();
    }
  }

  [[nodiscard]] std::uint64_t serial_now() const { return static_cast<std::uint64_t>(now_); }

  void catch_up_fm() {
    opm_.run_to(now_ / kSoundTicks, synth_, sound_start_);
    if (opm_.interrupt() != fm_interrupt_) {
      fm_interrupt_ = opm_.interrupt();
      update_mfp_inputs();
    }
  }

  void catch_up_adpcm() {
    adpcm_.run_to(now_ / kSoundTicks, synth_, sound_start_);
    update_requests();
  }

  void catch_up_sound() {
    catch_up_fm();
    catch_up_adpcm();
  }

  void run_disks() {
    disks_.run_to(now_);
    if (disks_.take_disk_change()) {
      floppy_changed_ = true;
    }
    update_requests();
  }

  void update_requests() {
    dma_.set_request(0, disks_.controller().data_request());
    dma_.set_request(1, sasi_.data_request());
    dma_.set_request(3, adpcm_.data_request());
    dma_.set_pcl(3, !adpcm_.data_request());
  }

  void update_mfp_inputs() {
    const int pins = (clock_.alarm_line() ? 0x01 : 0) | 0x02 | (fm_interrupt_ ? 0 : 0x08) |
                     (video_.vertical_display() ? 0x10 : 0) | 0x20 | (video_.raster_match() ? 0 : 0x40) |
                     (video_.horizontal_sync() ? 0x80 : 0);
    if (pins == mfp_pins_) {
      return;
    }
    catch_up_mfp();
    mfp_pins_ = pins;
    mfp_.set_inputs(static_cast<std::uint8_t>(pins));
    mfp_.set_timer_input(0, video_.vertical_display());
  }

  void update_mouse_control() {
    // MSCTRL is the serial chip's RTS pin, low when the bit is set; a mouse on the keyboard gets the keyboard's.
    mouse_.set_control(!serial_.rts(devices::Z8530::kChannelB) && keyboard_.mouse_control(), now_);
  }

  void update_fm_outputs() {
    const int outputs = opm_.outputs();
    disks_.force_ready((outputs & 1) != 0);
    adpcm_slow_clock_ = (outputs & 2) != 0;
    update_adpcm_rate();
  }

  void update_adpcm_rate() {
    static constexpr std::array<int, 4> kPeriods{512, 384, 256, 256};
    adpcm_.set_period(kPeriods[static_cast<std::size_t>(adpcm_rate_)] * (adpcm_slow_clock_ ? 2 : 1));
  }

  // ---- interrupts ----

  [[nodiscard]] int io_status() const {
    // FDC, floppy change, hard disk; the printer is never busy.
    return (disks_.controller().int_pending() ? 0x80 : 0) | (floppy_changed_ ? 0x40 : 0) | 0x20 |
           (sasi_.interrupt() ? 0x10 : 0);
  }

  // The device bits of the vector, or -1.
  [[nodiscard]] int io_source() const {
    const int status = io_status();
    if ((status & 0x80) != 0 && (io_mask_ & 4) != 0) {
      return 0;
    }
    if ((status & 0x40) != 0 && (io_mask_ & 2) != 0) {
      return 1;
    }
    return (status & 0x10) != 0 && (io_mask_ & 8) != 0 ? 2 : -1;
  }

  void update_irq() {
    const int level = nmi_                              ? 7
                      : mfp_.irq()                      ? 6
                      : serial_.irq()                   ? 5
                      : midi_.interrupt()               ? 4
                      : dma_.irq()                      ? 3
                      : io_source() >= 0 || scsi_.irq() ? 1
                                                        : 0;
    if (level != irq_level_) {
      irq_level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  IrqMode acknowledge(int level, std::uint8_t* vector) {
    int source = -1;
    switch (level) {
    case 7:
      nmi_ = false;
      nmi_blocked_ = true;
      update_irq();
      return IrqMode::AUTO;
    case 6: source = mfp_.acknowledge(); break;
    case 5: source = serial_.acknowledge(); break;
    case 4:
      source = midi_.interrupt() ? midi_.vector() : -1;
      break;
    case 3: source = dma_.acknowledge(); break;
    case 1:
      source = io_source();
      if (source >= 0) {
        if (source == 1) {
          floppy_changed_ = false;
        }
        source |= io_vector_;
      } else if (scsi_.irq()) {
        source = kScsiVector;
      }
      break;
    default: break;
    }
    update_irq();
    if (source < 0) {
      return IrqMode::SPURIOUS;
    }
    *vector = static_cast<std::uint8_t>(source);
    return IrqMode::USER;
  }

  // ---- the bus ----

  // The 68000's address strobe is about to fall: the DMA controller goes first, then the device's waits.
  void begin_access(std::uint32_t address, bool write) {
    if (dma_.active()) {
      run_dma();
    }
    address &= 0xFFFFFF;
    if (model_ == Model::X68030) {
      if (const int clocks = wait_x68030(address, write); clocks != 0) {
        cpu_.sync(clocks);
      }
      return;
    }
    if (address >= kGraphicsMemory && address < kCharacterRom) {
      if (const int clocks = wait_for(address); clocks != 0) {
        cpu_.sync(clocks);
      }
    }
  }

  // X68030 Inside/Out pp. 122-135. System port 5 sets the waits of the ROM and RAM. With the RAM's at 0 its rows stay
  // open: another access to one has no wait, and a new row has four. The row's 4 KB is that of the board's 1M x 4 chips,
  // eight wide. Refresh isn't modelled.
  int wait_x68030(std::uint32_t address, bool write) {
    if (address < kGraphicsMemory) {
      const int setting = system_ports_[5] & 15;
      if (setting != 0) {
        return setting + 2;
      }
      const std::uint32_t page = address >> 12;
      const int clocks = page == ram_page_ ? 0 : 4;
      ram_page_ = page;
      return clocks;
    }
    if (address >= kCharacterRom) {
      return (system_ports_[5] >> 4) + 2;
    }
    return io_wait_x68030(address, write);
  }

  // How wide the X68030's bus is there, for the CPU: its RAM and ROM have 32 bits, the X68000's chips 16.
  [[nodiscard]] bool wide_port(std::uint32_t address) const {
    address &= 0xFFFFFF;
    return address < kGraphicsMemory || address >= kCharacterRom;
  }

  // In the CPU's own clocks. The I/O waits last as long whatever the CPU's speed.
  int wait_for(std::uint32_t address) {
    if (address < kCrtc) {
      return cpu_ticks_ == 20 ? 1 : 3;
    }
    if (address >= kSprites && address < kUserIo) {
      if (!video_.sprites_displayed()) {
        return cpu_ticks_ == 20 ? 0 : 2;
      }
      // One slot a character clock for the registers, one in two for the patterns (Inside X68000 pp. 254-256).
      const std::int64_t character = video_.scans_31khz() ? 64 : 160;
      const std::int64_t slot = (address & 0x8000) != 0 ? character * 2 : character;
      const std::int64_t wait = slot - now_ % slot;
      return static_cast<int>((wait + cpu_ticks_ - 1) / cpu_ticks_);
    }
    const int clocks = io_wait(address);
    // At 16.67 MHz the 10 MHz bus cycle's own four clocks are seven.
    return cpu_ticks_ == 20 ? clocks : ((clocks + 4) * 20 + 11) / 12 - 4;
  }

  void run_dma() {
    while (dma_.wants_bus(now_ / kDmaTicks)) {
      in_dma_ = true;
      dma_.transfer(now_ / kDmaTicks, *this);
      in_dma_ = false;
      update_irq();
    }
  }

  void dma_cycle(std::uint32_t address) {
    int ticks = 4 * static_cast<int>(kDmaTicks);
    address &= 0xFFFFFF;
    if (address >= kGraphicsMemory && address < kCharacterRom) {
      // The X68030's controller has a 12.5 MHz clock, but its bus cycles still last 400 ns (X68030 Inside/Out p. 133).
      ticks += model_ == Model::X68030 ? (address < kCrtc ? 1 : io_wait(address)) * 20 : wait_for(address) * cpu_ticks_;
    }
    dma_debt_ += ticks;
    const int clocks = static_cast<int>(dma_debt_ / cpu_ticks_);
    dma_debt_ -= clocks * cpu_ticks_;
    cpu_.sync(clocks);
  }

  // The DMA controller's bus: false is a bus error.
  bool dma_read16(std::uint32_t address, int code, std::uint16_t& value) {
    dma_cycle(address);
    return read_bus(address & 0xFFFFFE, 0xFFFF, (code & 4) != 0, value);
  }
  bool dma_read8(std::uint32_t address, int code, std::uint8_t& value) {
    dma_cycle(address);
    const bool odd = (address & 1) != 0;
    std::uint16_t word = 0;
    if (!read_bus(address & 0xFFFFFE, odd ? 0x00FF : 0xFF00, (code & 4) != 0, word)) {
      return false;
    }
    value = static_cast<std::uint8_t>(odd ? word : word >> 8);
    return true;
  }
  bool dma_write16(std::uint32_t address, int code, std::uint16_t value) {
    dma_cycle(address);
    return write_bus(address & 0xFFFFFE, value, 0xFFFF, (code & 4) != 0);
  }
  bool dma_write8(std::uint32_t address, int code, std::uint8_t value) {
    dma_cycle(address);
    return write_bus(address & 0xFFFFFE, static_cast<std::uint16_t>(value * 0x101), (address & 1) != 0 ? 0x00FF : 0xFF00,
                     (code & 4) != 0);
  }
  void dma_done(int channel) {
    if (channel == 0) {
      disks_.controller().terminal_count();
      run_disks();
    }
  }

  [[nodiscard]] bool supervisor() const { return (cpu_.getFC() & 4) != 0; }

  [[nodiscard]] bool extra_area_set(std::uint32_t address) const {
    return model_ == Model::X68030 && address >= kExtraAreaSet && address < kExtraAreaSet + 10;
  }

  [[nodiscard]] bool on_midi_card(std::uint32_t address) const {
    return midi_fitted_ && address >= kMidiCard && address < kMidiCard + 16;
  }

  // Whether the area-set registers leave this RAM to supervisor programs.
  [[nodiscard]] bool protected_area(std::uint32_t address) const {
    return address < supervisor_area_ ||
           (supervisor_blocks_ != 0 && address >= 0x200000 && (supervisor_blocks_ >> ((address - 0x200000) >> 18) & 1) != 0);
  }

  // A 16-bit bus cycle, `mask` the byte lanes strobed. False: nothing answers, or the area is the supervisor's.
  bool read_bus(std::uint32_t address, std::uint16_t mask, bool super, std::uint16_t& value) {
    if (address < kGraphicsMemory) {
      if (address >= ram_.size() || (!super && protected_area(address))) {
        return false;
      }
      if (ram_hook_) {
        ram_hook_(address, false);
      }
      value = static_cast<std::uint16_t>(ram_[address] << 8 | ram_[address + 1]);
      return true;
    }
    if (!super && (address < kUserIo || address >= kStaticRam)) {
      return false;
    }
    if (address < kTextMemory) {
      value = video_.read_graphics(address - kGraphicsMemory);
      return true;
    }
    if (address < kCrtc) {
      value = video_.read_text(address - kTextMemory);
      return true;
    }
    if (address >= kCharacterRom) {
      return read_rom(address, value);
    }
    return read_io(address, mask, value);
  }

  bool read_rom(std::uint32_t address, std::uint16_t& value) const {
    const auto word = [&](const std::vector<std::uint8_t>& rom, std::uint32_t offset) {
      value = static_cast<std::uint16_t>(rom[offset] << 8 | rom[offset + 1]);
      return true;
    };
    if (address >= kIplRom) {
      return word(roms_.ipl, address - kIplRom);
    }
    if (address < kCharacterRom + roms_.characters.size()) {
      return word(roms_.characters, address - kCharacterRom);
    }
    if (address >= kScsiRom && address - kScsiRom < roms_.scsi.size()) {
      return word(roms_.scsi, address - kScsiRom);
    }
    return false;
  }

  bool write_bus(std::uint32_t address, std::uint16_t value, std::uint16_t mask, bool super) {
    if (address < kGraphicsMemory) {
      if (address >= ram_.size() || (!super && protected_area(address))) {
        return false;
      }
      if (ram_hook_) {
        ram_hook_(address, true);
      }
      if ((mask & 0xFF00) != 0) {
        ram_[address] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((mask & 0x00FF) != 0) {
        ram_[address + 1] = static_cast<std::uint8_t>(value);
      }
      return true;
    }
    if (!super && (address < kUserIo || address >= kStaticRam)) {
      return false;
    }
    if (address < kTextMemory) {
      video_.write_graphics(address - kGraphicsMemory, value, mask);
      return true;
    }
    if (address < kCrtc) {
      video_.write_text(address - kTextMemory, value, mask);
      return true;
    }
    if (address >= kCharacterRom) {
      std::uint16_t unused = 0;
      return read_rom(address, unused);
    }
    return write_io(address, value, mask);
  }

  // The 8-bit chips are on the low half of the bus; the high half reads as ones.
  bool read_io(std::uint32_t address, std::uint16_t mask, std::uint16_t& value) {
    const bool low = (mask & 0x00FF) != 0;
    const int reg = static_cast<int>(address >> 1 & 0xFFF);
    int byte = 0xFF;
    value = 0xFFFF;
    switch (address & 0xFFE000) {
    case kCrtc: value = video_.read_crtc(address - kCrtc); return true;
    case kVideoController: value = video_.read_controller(address - kVideoController); return true;
    case kDmaController: {
      const int offset = static_cast<int>(address & 0xFF);
      value = static_cast<std::uint16_t>(dma_.read(offset) << 8 | dma_.read(offset + 1));
      return true;
    }
    case kAreaSet: return true;
    case kMfp:
      if (low) {
        catch_up_mfp();
        byte = mfp_.read(reg & 31);
        schedule();
      }
      break;
    case kClock: byte = low ? 0xF0 | clock_.read(reg & 15) : 0xFF; break;
    case kPrinter: break;
    case kSystemPort: byte = read_system_port(reg & 7); break;
    case kFmSound:
      if (low) {
        catch_up_fm();
        byte = opm_.status();
      }
      break;
    case kAdpcm:
      if (low) {
        catch_up_adpcm();
        byte = adpcm_.status();
      }
      break;
    case kFloppyController:
      if (low) {
        run_disks();
        byte = read_floppy(reg & 3);
        update_requests();
        schedule();
      }
      break;
    case kHardDisk: return read_hard_disk(address, low, value);
    case kSerial:
      if (low) {
        const int channel = (reg & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
        byte = (reg & 1) != 0 ? serial_.read_data(channel, serial_now()) : serial_.read_control(channel, serial_now());
      }
      break;
    case kPorts: byte = low ? ports_.read(reg & 3) : 0xFF; break;
    case kIoController: byte = (reg & 7) == 0 ? io_status() | io_mask_ : 0xFF; break;
    default:
      if (address >= kSprites && address < kUserIo) {
        value = video_.read_sprites(address - kSprites);
        return true;
      }
      if (address >= kStaticRam && address < kStaticRam + kStaticRamBytes) {
        const std::uint32_t offset = address - kStaticRam;
        value = static_cast<std::uint16_t>(static_ram_[offset] << 8 | static_ram_[offset + 1]);
        return true;
      }
      if (on_midi_card(address)) {
        if (low) {
          byte = midi_.read(reg & 7, now_);
          schedule();
        }
        break;
      }
      return extra_area_set(address); // which can only be written
    }
    value = static_cast<std::uint16_t>(0xFF00 | byte);
    update_irq();
    return true;
  }

  bool write_io(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
    const bool low = (mask & 0x00FF) != 0;
    const int reg = static_cast<int>(address >> 1 & 0xFFF);
    const auto byte = static_cast<std::uint8_t>(value);
    switch (address & 0xFFE000) {
    case kCrtc:
      video_.write_crtc(address - kCrtc, value, mask, now_);
      update_mfp_inputs();
      return true;
    case kVideoController: video_.write_controller(address - kVideoController, value, mask, now_); return true;
    case kDmaController: {
      const int offset = static_cast<int>(address & 0xFF);
      if ((mask & 0xFF00) != 0) {
        dma_.write(offset, static_cast<std::uint8_t>(value >> 8));
      }
      if (low) {
        dma_.write(offset + 1, byte);
      }
      update_irq();
      return true;
    }
    default: break;
    }
    if (address >= kSprites && address < kUserIo) {
      video_.write_sprites(address - kSprites, value, mask);
      return true;
    }
    if (address >= kStaticRam && address < kStaticRam + kStaticRamBytes) {
      if (system_ports_[7] == kStaticRamUnlock) {
        const std::uint32_t offset = address - kStaticRam;
        if ((mask & 0xFF00) != 0) {
          static_ram_[offset] = static_cast<std::uint8_t>(value >> 8);
        }
        if (low) {
          static_ram_[offset + 1] = byte;
        }
      }
      return true;
    }
    if (on_midi_card(address)) {
      if (low) {
        midi_.write(reg & 7, byte, now_);
        schedule();
        update_irq();
      }
      return true;
    }
    if (address >= kExpansion && !extra_area_set(address)) {
      return false;
    }
    if (!low) {
      return true;
    }
    switch (address & 0xFFE000) {
    case kUnusedExpansion:
      // The X68030's extra area-set registers: a bit for each 256 KB from 200000.
      supervisor_blocks_ &= ~(std::uint64_t{0xFF} << ((address & 0x0E) * 4));
      supervisor_blocks_ |= static_cast<std::uint64_t>(byte) << ((address & 0x0E) * 4);
      break;
    case kAreaSet: supervisor_area_ = static_cast<std::uint32_t>(byte + 1) << 13; break;
    case kMfp:
      catch_up_mfp();
      mfp_.write(reg & 31, byte);
      break;
    case kClock:
      clock_.write(reg & 15, byte);
      update_mfp_inputs();
      break;
    case kSystemPort: write_system_port((reg & 7) + 1, byte); break;
    case kFmSound:
      catch_up_fm();
      if ((reg & 1) == 0) {
        opm_.write_address(byte);
      } else {
        catch_up_adpcm();
        opm_.write_data(byte);
        update_fm_outputs();
        catch_up_fm();
      }
      break;
    case kAdpcm:
      catch_up_adpcm();
      if ((reg & 1) == 0) {
        adpcm_.write_control(byte);
      } else {
        adpcm_.write_data(byte);
      }
      update_requests();
      break;
    case kFloppyController:
      run_disks();
      write_floppy(reg & 3, byte);
      run_disks();
      break;
    case kHardDisk:
      if (!write_hard_disk(address, byte)) {
        return false;
      }
      break;
    case kSerial: {
      const int channel = (reg & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      if ((reg & 1) != 0) {
        serial_.write_data(channel, byte, serial_now());
      } else {
        serial_.write_control(channel, byte, serial_now());
        update_mouse_control();
      }
      break;
    }
    case kPorts: ports_.write(reg & 3, byte); break;
    case kIoController:
      if ((reg & 7) == 0) {
        io_mask_ = byte & 15;
      } else if ((reg & 7) == 1) {
        io_vector_ = byte & 0xFC;
      }
      break;
    default: break;
    }
    schedule();
    update_irq();
    return true;
  }

  // Ports 1 to 8 at E8E001 on; `index` from 0.
  [[nodiscard]] int read_system_port(int index) const {
    switch (index) {
    case 0: return 0xF0 | system_ports_[1];
    case 1: return 0xF0 | (system_ports_[2] & 8);
    // The keyboard is plugged in; HRL reads back, or Baraduke's read-modify-write of the NMI bit would clear it.
    case 3: return 0xF8 | (system_ports_[4] & 2);
    // The processor and its clock: a 68030 at 25 MHz, or a 68000 at 16 or 10 MHz.
    case 5: return model_ == Model::X68030 ? 0xDC : cpu_hz_ == 16'666'667 ? 0xFE : 0xFF;
    default: return 0xFF;
    }
  }

  void write_system_port(int port, std::uint8_t value) {
    system_ports_[static_cast<std::size_t>(port)] = value;
    switch (port) {
    case 1:
      system_ports_[1] = value & 15;
      video_.set_contrast(value, now_);
      break;
    case 4:
      video_.set_high_resolution_clock((value & 2) != 0);
      if ((value & 4) != 0) {
        nmi_blocked_ = false;
      }
      break;
    default: break;
    }
  }

  [[nodiscard]] int read_floppy(int reg) {
    devices::Upd765& controller = disks_.controller();
    switch (reg) {
    case 0: return controller.read_status();
    case 1:
      if (in_dma_ && controller.data_request()) {
        return controller.dma_read();
      }
      return controller.read_data();
    case 2: return disks_.drive_status();
    default: return 0xFF;
    }
  }

  void write_floppy(int reg, std::uint8_t value) {
    devices::Upd765& controller = disks_.controller();
    switch (reg) {
    case 0: controller.write_data(value); break; // the uPD72065's auxiliary commands
    case 1:
      if (in_dma_ && controller.data_request()) {
        controller.dma_write(value);
      } else {
        controller.write_data(value);
      }
      break;
    case 2: disks_.write_drive_control(value); break;
    default: disks_.write_drive_select(value); break;
    }
  }

  // The ROM has the DMA controller move SCSI data without requests: the board holds each of its cycles until the SPC has
  // a byte, or room for one.
  void wait_for_scsi() {
    for (int i = 0; i < kScsiWaits && scsi_.transferring() && !scsi_.data_request(); ++i) {
      cpu_.sync(cpu_ticks_ == 20 ? 4 : cpu_ticks_ == 12 ? 8 : 10);
    }
  }

  bool read_hard_disk(std::uint32_t address, bool low, std::uint16_t& value) {
    if (!low) {
      return true;
    }
    const std::uint32_t offset = address & 0x1FFF;
    if (model_ != Model::X68000 && offset >= 0x20 && offset < 0x40) {
      const int reg = static_cast<int>(offset >> 1 & 15);
      if (in_dma_ && reg == kScsiData) {
        wait_for_scsi();
      }
      value = static_cast<std::uint16_t>(0xFF00 | scsi_.read(reg, now_ / kScsiTicks, disks_.hard_disk()));
      schedule();
      update_irq();
      return true;
    }
    if (model_ == Model::X68000 && offset < 0x20) {
      const int byte = sasi_.read(static_cast<int>(address >> 1 & 3), now_, disks_.hard_disk());
      value = static_cast<std::uint16_t>(0xFF00 | byte);
      update_requests();
      schedule();
      update_irq();
    }
    return true;
  }

  bool write_hard_disk(std::uint32_t address, std::uint8_t value) {
    const std::uint32_t offset = address & 0x1FFF;
    if (model_ != Model::X68000 && offset >= 0x20 && offset < 0x40) {
      const int reg = static_cast<int>(offset >> 1 & 15);
      if (in_dma_ && reg == kScsiData) {
        wait_for_scsi();
      }
      scsi_.write(reg, value, now_ / kScsiTicks, disks_.hard_disk());
    } else if (model_ == Model::X68000 && offset < 0x20) {
      sasi_.write(static_cast<int>(address >> 1 & 3), value, now_, disks_.hard_disk());
      update_requests();
    }
    return true;
  }

  // ---- the 8255 ----

  int ppi_port_a_input() {
    polled_ = true;
    return gamepads_.read(0, now_);
  }
  int ppi_port_b_input() {
    polled_ = true;
    return gamepads_.read(1, now_);
  }
  void ppi_port_a_output(int) {}
  int ppi_port_c_pins() { return 0xFF; }
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out) {
    // Pins that are inputs are pulled up.
    const int pins = (upper_out ? latch & 0xF0 : 0x30) | (lower_out ? latch & 0x0F : 0x03);
    gamepads_.set_common(0, (pins & 0x10) != 0, now_);
    gamepads_.set_common(1, (pins & 0x20) != 0, now_);
    gamepads_.pull_triggers((pins & 0x40) != 0, (pins & 0x80) != 0);
    catch_up_adpcm();
    adpcm_rate_ = pins >> 2 & 3;
    adpcm_.set_output((pins & 1) == 0, (pins & 2) == 0, kAdpcmGain);
    update_adpcm_rate();
  }

  // ---- static RAM ----

  void format_static_ram() {
    static_ram_.fill(0);
    const auto found =
        std::search(roms_.ipl.begin(), roms_.ipl.end(), kStaticRamSignature.begin(), kStaticRamSignature.end());
    if (found != roms_.ipl.end() && roms_.ipl.end() - found >= static_cast<std::ptrdiff_t>(kStaticRamDefaults)) {
      std::copy_n(found, kStaticRamDefaults, static_ram_.begin());
    }
    set_static_ram_size();
  }

  // The memory size the system software goes by is a setting; it is kept true to the RAM fitted.
  void set_static_ram_size() {
    if (!std::equal(kStaticRamSignature.begin(), kStaticRamSignature.end(), static_ram_.begin())) {
      return;
    }
    const auto size = static_cast<std::uint32_t>(ram_.size());
    for (std::size_t i = 0; i < 4; ++i) {
      static_ram_[kStaticRamSize + i] = static_cast<std::uint8_t>(size >> (24 - i * 8));
    }
  }

  std::string save_ram_name() const override { return "X68000-sram"; }
  std::vector<std::uint8_t> save_ram() const override { return {static_ram_.begin(), static_ram_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == static_ram_.size()) {
      std::copy(data.begin(), data.end(), static_ram_.begin());
      set_static_ram_size();
    } else {
      format_static_ram();
    }
  }

  // ---- Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    }
    if (input.pressed(power_) || input.pressed(reset_)) {
      restart();
    }
    const bool interrupt = input.pressed(interrupt_);
    if (interrupt && !interrupt_held_ && !nmi_blocked_) {
      nmi_ = true;
      update_irq();
    }
    interrupt_held_ = interrupt;
    keyboard_.update(input);
    mouse_.update(input);
    gamepads_.update(input);
    polled_ = false;
    const std::int64_t start = now_;
    const std::int64_t start_clock = cpu_.getClock();
    while (true) {
      const std::int64_t elapsed = now_ - start;
      if ((video_.fields() != field_ && elapsed >= kShortestFrame) || elapsed >= kLongestFrame) {
        break;
      }
      if (dma_.active()) {
        run_dma();
      }
      if (exec_) {
        exec_(cpu_.getPC());
      }
      if (step_) {
        step_({cpu_.getPC(), cpu_.getA(7), false});
      }
      if (trace_) {
        std::string values = std::format("SR={:04X} SP={:08X}", cpu_.getSR(), cpu_.getA(7));
        for (int n = 0; n < 8; ++n) {
          values += std::format(" D{}={:08X}", n, cpu_.getD(n));
        }
        for (int n = 0; n < 7; ++n) {
          values += std::format(" A{}={:08X}", n, cpu_.getA(n));
        }
        trace_({std::format("{:06X}  {}", cpu_.getPC(), disassemble(cpu_.getPC()).text), std::move(values)});
      }
      cpu_.execute_instruction();
    }
    field_ = video_.fields();
    const std::int64_t elapsed = now_ - start;
    clock_.advance(elapsed, static_cast<int>(kTicksPerSecond));
    update_mfp_inputs();
    update_irq();
    monitor_.frame(video_.line_rate(), video_.line_rate() / video_.lines_per_field(), elapsed * 5);
    catch_up_sound();
    const std::int64_t sound = now_ / kSoundTicks;
    audio_.samples = synth_.end_frame(static_cast<std::uint32_t>(sound - sound_start_));
    sound_start_ = sound;
    midi_.run_to(now_);
    take_midi();
    schedule();
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, static_cast<std::uint64_t>(cpu_.getClock() - start_clock)};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    static const std::vector<std::uint32_t> kBlack(static_cast<std::size_t>(Video::kWidth) * Video::kHeight, 0xFF000000);
    return {monitor_.showing() ? video_.pixels() : kBlack.data(), Video::kWidth, Video::kHeight, Video::kWidth,
            Video::kWidth, Video::kVirtualHeight, 1};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(video_.line_rate()), static_cast<std::uint64_t>(video_.lines_per_field()) * 100};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { record_midi_ = settings.get_bool("record_midi"); }

  // ---- the MIDI card ----

  std::span<const Byte> midi_sent() const override { return midi_sent_; }
  bool record_midi() const override { return record_midi_; }

  void take_midi() {
    midi_sent_.clear();
    for (const auto& sent : midi_.sent()) {
      if (midi_sent_.size() < kMidiRoom) {
        midi_sent_.push_back({static_cast<std::uint64_t>(sent.clock / (kTicksPerSecond / 1'000'000)), sent.value});
      }
    }
    midi_.sent().clear();
  }

  void sync_state(StateArchive& archive) override {
    archive.section("X68000", 2, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("frame", counters_.frame);
      archive.sync("lag", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("now", now_);
      archive.sync("field", field_);
      archive.sync("mfp_time", mfp_time_);
      archive.sync("sound_start", sound_start_);
      archive.sync("dma_debt", dma_debt_);
      archive.sync("mfp_pins", mfp_pins_);
      archive.sync("irq_level", irq_level_);
      archive.sync("fm_interrupt", fm_interrupt_);
      archive.sync("supervisor_area", supervisor_area_);
      archive.sync("supervisor_blocks", supervisor_blocks_);
      archive.sync("ram_page", ram_page_);
      archive.sync_array("system_ports", std::span(system_ports_));
      archive.sync("io_mask", io_mask_);
      archive.sync("io_vector", io_vector_);
      archive.sync("floppy_changed", floppy_changed_);
      archive.sync("nmi", nmi_);
      archive.sync("nmi_blocked", nmi_blocked_);
      archive.sync("interrupt_held", interrupt_held_);
      archive.sync("adpcm_rate", adpcm_rate_);
      archive.sync("adpcm_slow_clock", adpcm_slow_clock_);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("static_ram", std::span(static_ram_));
      video_.sync_state(archive);
      mfp_.sync_state(archive);
      dma_.sync_state(archive);
      serial_.sync_state(archive);
      clock_.sync_state(archive);
      ports_.sync_state(archive);
      disks_.sync_state(archive);
      sasi_.sync_state(archive);
      scsi_.sync_state(archive);
      keyboard_.sync_state(archive);
      mouse_.sync_state(archive);
      gamepads_.sync_state(archive);
      opm_.sync_state(archive);
      adpcm_.sync_state(archive);
      synth_.sync_state(archive);
      monitor_.sync_state(archive);
      midi_.sync_state(archive);
    });
    if (archive.is_reading()) {
      schedule();
    }
  }

  // ---- debugging ----

  // What the CPU would read, without the effects of reading it: the chips whose registers have such effects show as FF.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= 0xFFFFFF;
    std::uint16_t word = 0xFFFF;
    const std::uint32_t even = address & ~1U;
    if (address < kGraphicsMemory) {
      return address < ram_.size() ? ram_[address] : 0xFF;
    }
    if (address < kTextMemory) {
      word = video_.read_graphics(even - kGraphicsMemory);
    } else if (address < kCrtc) {
      word = video_.read_text(even - kTextMemory);
    } else if (address >= kCharacterRom) {
      (void)read_rom(even, word);
    } else if (address >= kSprites && address < kUserIo) {
      word = video_.read_sprites(even - kSprites);
    } else if (address >= kStaticRam && address < kStaticRam + kStaticRamBytes) {
      return static_ram_[address - kStaticRam];
    } else if ((address & 0xFFE000) == kVideoController) {
      word = video_.read_controller(even - kVideoController);
    } else if ((address & 0xFFE000) == kCrtc) {
      word = video_.read_crtc(even - kCrtc);
    } else if ((address & 0xFFE000) == kDmaController) {
      return dma_.read(static_cast<int>(address & 0xFF));
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return model_ == Model::X68030 ? "68EC030" : "68000"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cpu_.getClock()); }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC(), 32});
    values.push_back({"SR", cpu_.getSR(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.jump(static_cast<std::uint32_t>(value));
      return true;
    }
    for (int i = 0; i < 8; ++i) {
      if (name == std::format("D{}", i)) {
        cpu_.setD(i, static_cast<std::uint32_t>(value));
        return true;
      }
      if (name == std::format("A{}", i)) {
        cpu_.setA(i, static_cast<std::uint32_t>(value));
        return true;
      }
    }
    return false;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {text, length};
  }
  std::string trace_header() const override { return "PC      Instruction    SR SP"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

private:
  static Gamepads::Kind pad_kind(std::string_view name) {
    return name == "six-button" ? Gamepads::Kind::SixButton
           : name == "none"     ? Gamepads::Kind::None
                                : Gamepads::Kind::Joystick;
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(&disks_);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(&disks_);
    case ServiceId::DiskInfo: return static_cast<DiskInfo*>(&disks_);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(&disks_);
    case ServiceId::SaveRam: return static_cast<SaveRam*>(this);
    case ServiceId::MidiOut:
      return midi_fitted_ ? static_cast<MidiOut*>(this) : nullptr;
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 1U << 24; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      if (address < machine_.ram_.size()) {
        machine_.ram_[address] = value;
      }
    }

  private:
    Machine& machine_;
  };

  Model model_;
  int cpu_hz_;
  int cpu_ticks_;
  RomSet roms_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kStaticRamBytes> static_ram_{};

  ControllerDefinition controller_{"Sharp X68000"};
  Keyboard keyboard_;
  Mouse mouse_;
  Gamepads gamepads_;
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  std::size_t interrupt_ = controller_.add_button("Interrupt", "Power");
  FrameCounters counters_{};
  bool polled_ = false;

  // Master time, and how far each clocked part has been run.
  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t mfp_time_ = 0;
  std::int64_t mfp_event_ = 0;
  std::int64_t fm_event_ = 0;
  std::int64_t scsi_event_ = INT64_MAX;
  std::int64_t sound_start_ = 0; // in 4 MHz clocks
  std::int64_t dma_debt_ = 0;
  std::uint32_t field_ = 0;

  std::uint32_t supervisor_area_ = 0x2000;
  std::uint64_t supervisor_blocks_ = 0;
  std::uint32_t ram_page_ = kNoPage;
  std::array<std::uint8_t, 9> system_ports_{};
  int io_mask_ = 0;
  int io_vector_ = 0;
  int mfp_pins_ = -1;
  int irq_level_ = 0;
  int adpcm_rate_ = 0;
  bool adpcm_slow_clock_ = false;
  bool fm_interrupt_ = false;
  bool floppy_changed_ = false;
  bool nmi_ = false;
  bool nmi_blocked_ = false;
  bool interrupt_held_ = false;
  bool in_dma_ = false;

  Processor cpu_{*this};
  Video video_;
  devices::Mc68901 mfp_;
  devices::Hd63450 dma_;
  devices::Z8530 serial_{{static_cast<std::uint64_t>(kTicksPerSecond), 1, kSerialClock, kSerialClock}};
  devices::Rp5c15 clock_;
  devices::Ppi8255<Machine> ports_{*this};
  Disks disks_;
  Sasi sasi_;
  // An average seek and half a turn, 25 ms, and 1.25 MB/s asynchronous.
  devices::ScsiDisk scsi_disk_{0, 125'000, 4};
  devices::Mb89352 scsi_{scsi_disk_};
  devices::Ym2151 opm_;
  devices::Msm6258 adpcm_;
  devices::Ym3802 midi_{kTicksPerSecond};
  bool midi_fitted_ = false;
  bool record_midi_ = false;
  std::vector<Byte> midi_sent_;
  // Room for the longest frame.
  devices::StereoSynth synth_{8192};
  devices::MultisyncTimebase monitor_{monitor_scan()};
  AudioView audio_{};

  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain ipl_domain_{"IPL ROM", roms_.ipl, false};
  ByteSpanDomain static_ram_domain_{"SRAM", static_ram_};
  std::array<MemoryDomain*, 4> domains_{&bus_, &ram_domain_, &static_ram_domain_, &ipl_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

std::uint16_t read_cycle(const Moira& cpu, std::uint32_t address, std::uint16_t mask) {
  Machine& machine = board(cpu);
  machine.begin_access(address, false);
  std::uint16_t value = 0;
  if (!machine.read_bus(address & 0xFFFFFE, mask, machine.supervisor(), value)) {
    throw BusError(address);
  }
  return value;
}

void write_cycle(const Moira& cpu, std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  Machine& machine = board(cpu);
  machine.begin_access(address, true);
  if (!machine.write_bus(address & 0xFFFFFE, value, mask, machine.supervisor())) {
    throw BusError(address);
  }
}

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t value = read_cycle(*this, address, odd ? 0x00FF : 0xFF00);
  return static_cast<std::uint8_t>(odd ? value : value >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return read_cycle(*this, address, 0xFFFF); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  if (board(*this).wide_port(address)) {
    // One cycle of the X68030's 32-bit bus.
    Machine& machine = board(*this);
    machine.begin_access(address, false);
    std::uint16_t high = 0;
    std::uint16_t low = 0;
    if (!machine.read_bus(address & 0xFFFFFE, 0xFFFF, machine.supervisor(), high) ||
        !machine.read_bus((address + 2) & 0xFFFFFE, 0xFFFF, machine.supervisor(), low)) {
      throw BusError(address);
    }
    return static_cast<std::uint32_t>(high) << 16 | low;
  }
  const std::uint32_t high = read16(address);
  return high << 16 | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  write_cycle(*this, address, static_cast<std::uint16_t>(value * 0x101), (address & 1) != 0 ? 0x00FF : 0xFF00);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { write_cycle(*this, address, value, 0xFFFF); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  if (board(*this).wide_port(address)) {
    Machine& machine = board(*this);
    machine.begin_access(address, true);
    if (!machine.write_bus(address & 0xFFFFFE, static_cast<std::uint16_t>(value >> 16), 0xFFFF, machine.supervisor()) ||
        !machine.write_bus((address + 2) & 0xFFFFFE, static_cast<std::uint16_t>(value), 0xFFFF, machine.supervisor())) {
      throw BusError(address);
    }
    return;
  }
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value));
}
std::uint16_t Moira::read16OnReset(std::uint32_t address) const {
  // RAM is hidden behind the IPL ROM's second half until the reset vectors have been read.
  return read16(address < 8 ? 0xFF0000 + address : address);
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).peek(address) << 8 | board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* vector) const {
  return board(*this).acknowledge(level, vector);
}

std::uint8_t Moira::dsack(std::uint32_t address) const { return board(*this).wide_port(address) ? DSACK_32 : DSACK_16; }
// The chips' registers and the video memory must not stay in the data cache.
bool Moira::ciin(std::uint32_t address) const { return !board(*this).wide_port(address); }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_DSACK
#define VITRINE_MOIRA_HOST_CIIN
#define VITRINE_MOIRA_HOST_READ16_ON_RESET
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"x68000",
                                "X68000",
                                "Sharp X68000",
                                "Sharp X68000",
                                "Vitrine contributors",
                                "The X68000 (and its ACE, EXPERT and PRO), SUPER, XVI and X68030, with FM and ADPCM sound and Human68k.",
                                "Sharp",
                                1987};
    return kInfo;
  }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Motorola 68000, 10 MHz", "Sharp X68000 graphics, text and sprites", "Yamaha YM2151, Oki MSM6258", "2M",
         "5.25-inch disk, SASI hard disk"},
        {"super", "", "", "", "", "5.25-inch disk, SCSI hard disk"},
        {"xvi", "Motorola 68000, 16 MHz", "", "", "", "5.25-inch disk, SCSI hard disk"},
        {"x68030", "Motorola 68030, 25 MHz", "", "", "4M", "5.25-inch disk, SCSI hard disk"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "x68000",
                      {{"x68000", "X68000, ACE, EXPERT and PRO"}, {"super", "X68000 SUPER"}, {"xvi", "X68000 XVI"},
                       {"x68030", "X68030"}});
      schema.add_enum("speed", "Speed", "The XVI's clock switch.", "16", {{"16", "16 MHz"}, {"10", "10 MHz"}})
          .for_models({"xvi"});
      schema.add_enum("ram", "Memory", "The first machine has 1 MB; most software for the later ones wants 2 MB. "
                      "The X68030 has at least 4 MB.", "2",
                      {{"1", "1 MB"}, {"2", "2 MB"}, {"4", "4 MB"}, {"6", "6 MB"}, {"8", "8 MB"}, {"12", "12 MB"}});
      const std::vector<SettingOption> kPads{
          {"joystick", "Joystick"}, {"six-button", "Six-button pad (CPSF-MD)"}, {"none", "Nothing"}};
      schema.add_enum("port1", "Joystick port 1", "What is plugged in at the front.", "joystick", kPads);
      schema.add_enum("port2", "Joystick port 2", "What is plugged in at the back.", "joystick", kPads);
      schema.add_bool(
          "midi", "MIDI card",
          "Sharp's CZ-6BM1, for games with music for an MT-32 or CM-32L. Vitrine plays it on the MIDI sound "
          "module chosen in the machine's own settings, and can keep it as a MIDI file.",
          false);
      return schema;
    }();
    return kSchema;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", "Sharp "); }
  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = Keyboard::bindings();
    bindings.merge(Gamepads::bindings());
    return bindings;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      emu::add_midi_module_settings(schema);
      schema.add_bool("record_midi", "Record MIDI out",
                      "Keep what the MIDI card sends as a MIDI file, in userdata/midi.", false);
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_files(); }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};
} // namespace x68000

const emu::CoreFactory& x68000_factory() {
  static const x68000::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
