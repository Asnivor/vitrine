// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/archimedes.h"

#include "cores/archimedes/cmos.h"
#include "cores/archimedes/ioc.h"
#include "cores/archimedes/keyboard.h"
#include "cores/archimedes/storage.h"
#include "cores/archimedes/vidc.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores {
namespace archimedes {
using namespace emu;
using devices::ArmCycle;
using devices::ArmRead;

namespace {
struct Dump {
  std::string_view system;
  unsigned lane;
  unsigned bytes;
  const char* file;
  const char* hash;
};

constexpr Dump kDumps[] = {
#include "cores/archimedes/firmware.inc"
};

std::string firmware_id(const Dump& dump) { return std::format("archimedes.{}.{}", dump.system, dump.lane); }

// The floppy controller: the WD1772 behind IOC (A300, A400, A3000, A540), or the PC-style uPD765 of a Super I/O chip
// (MAME aa310.cpp: the 82C710 on the A5000, the 82C711 on the ARM250 machines).
enum class Board { Wd1772, Smc710, Smc711 };

struct Model {
  std::string_view id;
  std::string_view label;
  unsigned ram;
  devices::ArmModel cpu;
  unsigned cpu_hz; // the ARM3's own clock; the ARM250's memory clock
  Board board;
  bool joystick; // the A3010's two joystick ports on IOEB
  HardDiskCable hard_disk = HardDiskCable::None;
};

constexpr unsigned kKilo = 1024;
constexpr Model kModels[] = {
    {"aa310", "Archimedes 310 (1 MB)", 1024 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false},
    {"aa305", "Archimedes 305 (512 KB)", 512 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false},
    {"aa440", "Archimedes 440 (4 MB)", 4096 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false,
     HardDiskCable::St506},
    {"aa3000", "BBC A3000 (1 MB)", 1024 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false},
    {"aa4101", "Archimedes 410/1 (1 MB)", 1024 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false,
     HardDiskCable::St506},
    {"aa4201", "Archimedes 420/1 (2 MB)", 2048 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false,
     HardDiskCable::St506},
    {"aa4401", "Archimedes 440/1 (4 MB)", 4096 * kKilo, devices::ArmModel::Arm2, 8000000, Board::Wd1772, false,
     HardDiskCable::St506},
    // MAME aa540: an ARM3 at 26 MHz on the 400/1 board (MAME fits 16 MB through slave MEMCs; one MEMC maps 4 MB).
    {"aa540", "Archimedes 540 (4 MB)", 4096 * kKilo, devices::ArmModel::Arm3, 26000000, Board::Wd1772, false},
    {"aa5000", "Acorn A5000 (2 MB)", 2048 * kKilo, devices::ArmModel::Arm3, 25000000, Board::Smc710, false,
     HardDiskCable::Ide},
    // MAME aa3010_common: the ARM250 (ARM2 core, MEMC, VIDC and IOC on one chip) at 72 MHz / 6.
    {"aa3010", "Acorn A3010 (1 MB)", 1024 * kKilo, devices::ArmModel::Arm250, 12000000, Board::Smc711, true},
    {"aa3020", "Acorn A3020 (2 MB)", 2048 * kKilo, devices::ArmModel::Arm250, 12000000, Board::Smc711, true,
     HardDiskCable::Ide},
    {"aa4000", "Acorn A4000 (2 MB)", 2048 * kKilo, devices::ArmModel::Arm250, 12000000, Board::Smc711, true,
     HardDiskCable::Ide},
};

const Model& find_model(std::string_view id) {
  for (const auto& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  return kModels[0];
}

constexpr unsigned kClock = 8000000;
constexpr unsigned kIoebSelect = 0x03250000;
constexpr unsigned kSuperIoStart = 0x03010000;
constexpr unsigned kSuperIoEnd = 0x0302c000;
constexpr unsigned kSuperIoMask = 0x03e7ffff;

bool super_io_port(unsigned address) {
  address &= kSuperIoMask;
  return address >= kSuperIoStart && address < kSuperIoEnd;
}
constexpr unsigned kIoebIdentity = 0x50;
constexpr unsigned kMonitorIdentity = 0x70;
constexpr unsigned kJoystick = 0x78; // MAME aa4000_state::ioeb_r: the A3010's ports at 78 and 7C
constexpr unsigned kIocSelect = 0x03200000;
constexpr unsigned kIocMask = 0x03e70000;
constexpr unsigned kOpenBus = 0xffffffff;

std::uint32_t load(std::span<const std::uint8_t> bytes, unsigned offset, bool byte) {
  if (byte) {
    return bytes[offset];
  }
  offset &= ~3u;
  return bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) |
         (static_cast<unsigned>(bytes[offset + 3]) << 24);
}
} // namespace

// A310 family motherboard. Every CPU request advances MEMC, IOC and VIDC before
// completing its transfer. Only the frame boundary crosses the Core interface.
class Machine final : public Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : model_(find_model(params.sync_settings.get_string("model"))), a5000_(model_.board != Board::Wd1772),
        smc711_(model_.board == Board::Smc711), arm250_(model_.cpu == devices::ArmModel::Arm250), ram_(model_.ram),
        memory_(static_cast<unsigned>(ram_.size())), cpu_(*this, model_.cpu) {
    auto system = params.sync_settings.get_string("rom");
    system_ = system;
    if (a5000_ && system[0] != '3') {
      throw std::runtime_error(std::format("The {} needs RISC OS 3.", model_.label));
    }
    if (arm250_) {
      if (system != "311") {
        throw std::runtime_error(std::format("The {} has its own RISC OS 3.11.", model_.label));
      }
      system = "a3010";
    }
    if (model_.joystick) {
      for (unsigned port = 0; port < 2; ++port) {
        for (const auto* name : {"Up", "Down", "Left", "Right", "Fire"}) {
          joystick_.push_back(controller_.add_button(std::format("P{} {}", port + 1, name), "Joystick"));
        }
      }
    }
    const std::string_view defaults = system[0] == '2'                       ? "riscos2"
                                      : system[0] == '0' || system[0] == '1' ? "arthur"
                                                                             : "riscos3";
    for (const auto& dump : kDumps) {
      if (dump.system != system && dump.system != defaults) {
        continue;
      }
      const auto bytes = params.firmware ? params.firmware(firmware_id(dump)) : std::nullopt;
      if (!bytes || bytes->size() != dump.bytes) {
        throw std::runtime_error(std::format("Acorn Archimedes needs {}.", dump.file));
      }
      if (dump.system == defaults) {
        std::copy(bytes->begin(), bytes->end(), cmos_.bytes_.begin());
      } else if (dump.lane >= 4) {
        // the A3010's two 16-bit ROMs (MAME ROM_LOAD32_WORD): the low and high halves of each word
        rom_.resize(dump.bytes * 2);
        const unsigned half = 2 * (dump.lane - 4);
        for (unsigned i = 0; i < dump.bytes; ++i) {
          rom_[4 * (i / 2) + half + (i & 1)] = (*bytes)[i];
        }
      } else {
        rom_.resize(dump.bytes * 4);
        for (unsigned i = 0; i < dump.bytes; ++i) {
          rom_[4 * i + dump.lane] = (*bytes)[i];
        }
      }
    }
    rom_domain_.rebind(rom_);
    storage_.reset(0);
    default_settings_ = cmos_.bytes_;
    cmos_.initialise_calendar();
    cpu_.reset();
    put_settings(params.settings);
  }

  void advance(unsigned clocks) {
    cycles_ += clocks;
    ioc_.advance(clocks);
    cmos_.advance(clocks);
    storage_.run_to(static_cast<std::int64_t>(cycles_));
    ioc_.floppy(floppy_.drq(), floppy_.intrq(), a5000_);
    if (a5000_) {
      ioc_.index(floppy_.index_high());
    }
    hard_disk_line();
    keyboard_.advance(ioc_, clocks);
    video_.advance(clocks, memory_, ram_);
    ioc_.flyback(video_.flyback());
    ioc_.sound(memory_.sound_irq());
  }

  // Memory clocks: 8 MHz MEMC, or the ARM250's 12 MHz memory system, scaled to the 8 MHz of IOC and VIDC.
  void charge(unsigned clocks) {
    if (!arm250_) {
      advance(clocks);
      return;
    }
    fast_phase_ += clocks * kClock;
    const auto whole = static_cast<unsigned>(fast_phase_ / model_.cpu_hz);
    fast_phase_ -= whole * model_.cpu_hz;
    advance(whole);
  }

  void idle(ArmCycle cycle) { charge(memory_.clocks(cycle)); }

  void fast() {
    fast_phase_ += kClock;
    if (fast_phase_ >= model_.cpu_hz) {
      fast_phase_ -= model_.cpu_hz;
      memory_.bus_free();
      advance(1);
    }
  }

  ArmRead read(ArmCycle cycle, unsigned address, bool byte, bool user, bool fetch) {
    memory_.select(address);
    charge(memory_.clocks(cycle, address));
    if (memory_.overlay() || address >= Memc::kTranslator) {
      return {load(rom_, rom_offset(address), byte)};
    }
    if (address < Memc::kIo) {
      const auto offset = memory_.translate(address, user, false);
      if (offset == Memc::kAbort) {
        return {0, true};
      }
      if (!fetch && ram_hook_) {
        ram_hook_(address, false);
      }
      return {load(ram_, offset, byte)};
    }
    if (address >= Memc::kVidc) {
      return {kOpenBus};
    }
    if (user) {
      return {0, true};
    }
    if ((address & kIocMask) == kIocSelect) {
      const auto offset = address & 0x7c;
      if (offset == Ioc::Control) {
        // A310 C2 is the selected floppy drive's ready signal.
        ioc_.pins(static_cast<std::uint8_t>(0x3a | (cmos_.released() ? 1 : 0) | (a5000_ || floppy_.ready() ? 4 : 0)));
      }
      if (offset == Ioc::Serial) {
        polled_ = true;
      }
      return {ioc_.read(offset)};
    }
    peripheral_wait(address);
    if (a5000_) {
      if ((address & kSuperIoMask) == kSerialScratch) {
        // The 82C711's UART starts at 2F8 and moves to 3F8 once configured (RISC OS 3.11 &03821C24 sets register 2
        // to 1C), so the kernel reads back the AA it wrote at 2FF and identifies an 82C711 (&03821C88).
        return {smc711_ && uart_moved_ ? low_scratch_ : serial_scratch_};
      }
      if (const int port = ide_port(address); port >= 0) {
        return {read_ide(port)};
      }
      if (super_io_port(address)) {
        const auto value = floppy_.read(address);
        ioc_.floppy(floppy_.drq(), floppy_.intrq(), true);
        return {value};
      }
      // IOEB on IOC peripheral 5, MAME aa310.cpp aa4000_state::ioeb_r.
      if ((address & kIocMask) == kIoebSelect) {
        switch (address & 0xf8) {
        case kIoebIdentity:
          return {0xf5};
        case kMonitorIdentity:
          return {0xfe}; // standard colour monitor
        case kJoystick:
          if (model_.joystick) {
            return {joystick_bits_[(address >> 2) & 1]};
          }
          break;
        }
      }
      return {kOpenBus};
    }
    if ((address & kIocMask) == (Floppy::kController & kIocMask)) {
      const auto value = floppy_.read(address);
      ioc_.floppy(floppy_.drq(), floppy_.intrq());
      return {value};
    }
    if (st506_port(address)) {
      return {read_st506(address)};
    }
    return {kOpenBus};
  }

  void peripheral_wait(unsigned address) {
    // VLSI chapter 6, table 2. The first two clocks were charged by MEMC.
    constexpr unsigned kExtra[] = {5, 4, 3, 3};
    const auto speed = (address >> 19) & 3;
    advance(kExtra[speed]);
    if (speed == 3) {
      advance(static_cast<unsigned>((0 - cycles_) & 3));
    }
  }

  bool write(ArmCycle cycle, unsigned address, unsigned value, bool byte, bool user) {
    memory_.select(address);
    charge(memory_.clocks(cycle, address, true));
    if (address < Memc::kIo) {
      auto offset = memory_.translate(address, user, true);
      if (offset == Memc::kAbort) {
        return true;
      }
      if (ram_hook_) {
        ram_hook_(address, true);
      }
      if (byte) {
        ram_[offset] = static_cast<std::uint8_t>(value);
      } else {
        offset &= ~3u;
        for (unsigned i = 0; i < 4; ++i) {
          ram_[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
        }
      }
      return false;
    }
    if (user) {
      return true;
    }
    if (address >= Memc::kRegisters) {
      memory_.program(address);
    } else if (address >= Memc::kVidc) {
      video_.write(value);
    } else if ((address & kIocMask) == kIocSelect) {
      // RISC OS 3.11 &03802A5C tests IOC masks with STR on D23:D16.
      // STRB drives the same byte in every lane.
      ioc_.write(address & 0x7c, static_cast<std::uint8_t>(byte ? value : value >> 16));
      if ((address & 0x7c) == Ioc::Control) {
        cmos_.drive(ioc_.outputs());
        ioc_.pins(cmos_.released() ? 0x3f : 0x3e);
      }
    } else {
      peripheral_wait(address);
      if (st506_port(address)) {
        write_st506(address, static_cast<std::uint16_t>(value >> 16));
      } else if (!a5000_) {
        floppy_.write(address, static_cast<std::uint8_t>(byte ? value : value >> 16));
      } else if ((address & kSuperIoMask) == kSerialScratch) {
        serial_scratch_ = static_cast<std::uint8_t>(value);
      } else if ((address & kSuperIoMask) == kLowScratch) {
        low_scratch_ = static_cast<std::uint8_t>(value);
      } else if (const int port = ide_port(address); port >= 0) {
        write_ide(port, byte ? value : value >> 16); // words are driven on D16-D31
      } else if (super_io_port(address)) {
        if (smc711_ && (address & kSuperIoMask) == kConfigData) {
          uart_moved_ = true;
        }
        floppy_.write(address, static_cast<std::uint8_t>(value));
      }
      ioc_.floppy(floppy_.drq(), floppy_.intrq(), a5000_);
    }
    return false;
  }

  const ControllerDefinition& controller() const override { return controller_; }
  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    }
    const bool restart = input.pressed(power_) || input.pressed(reset_);
    if (counters_.frame == 0 || restart) {
      count_hard_disks();
    }
    if (restart) {
      memory_.reset();
      storage_.reset(static_cast<std::int64_t>(cycles_));
      ioc_ = {};
      cpu_.reset();
    }
    keyboard_.update(input);
    for (unsigned port = 0; port < 2 && model_.joystick; ++port) {
      // MAME aa3010 joy_p1/joy_p2: up, down, left, right and fire on bits 0-4, active low; bit 7 reads low.
      std::uint8_t bits = 0x7f;
      for (unsigned bit = 0; bit < 5; ++bit) {
        if (input.pressed(joystick_[5 * port + bit])) {
          bits &= static_cast<std::uint8_t>(~(1u << bit));
        }
      }
      joystick_bits_[port] = bits;
    }
    polled_ = false;
    const auto start = cycles_;
    const auto frame = video_.frames();
    // Bound time while the ROM is reprogramming the scan counters.
    while (video_.frames() == frame && cycles_ - start < kClock / 20) {
      if (exec_) {
        exec_(cpu_.pc());
      }
      if (step_) {
        step_({cpu_.pc(), cpu_.reg(13), interrupt_});
      }
      if (trace_) {
        trace_instruction();
      }
      interrupt_ =
          (ioc_.irq() && (cpu_.psr() & cpu_.kIrqDisable) == 0) || (ioc_.fiq() && (cpu_.psr() & cpu_.kFiqDisable) == 0);
      cpu_.step(ioc_.irq(), ioc_.fiq());
    }
    audio_ = video_.end_audio();
    monitor_.frame(video_.line_centihz(), video_.field_centihz(), video_.frame_ns());
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, cycles_ - start};
  }
  VideoView video() const override { return monitor_.showing() ? video_.video() : video_.blank_video(); }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override { return {kClock, std::max(1u, video_.period())}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override {
    const auto& monitor = settings.get_string("monitor");
    monitor_.set_scan(monitor == "akf18" ? devices::MonitorScan::akf18()
                      : monitor == "vga" ? devices::MonitorScan::vga()
                                         : devices::MonitorScan::standard());
  }
  void sync_state(StateArchive& archive) override {
    archive.section("archimedes", 4, [&] {
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync("Cycles", cycles_);
      if (a5000_ || model_.cpu == devices::ArmModel::Arm3) {
        archive.sync("FastPhase", fast_phase_);
      }
      if (a5000_) {
        archive.sync("SerialScratch", serial_scratch_);
        archive.sync("LowScratch", low_scratch_);
        archive.sync("UartMoved", uart_moved_);
      }
      archive.sync("Interrupt", interrupt_);
      archive.sync_array("RAM", std::span(ram_));
      archive.section("ARM", 1, [&] { cpu_.sync_state(archive); });
      archive.section("MEMC", 1, [&] { memory_.sync_state(archive); });
      archive.section("IOC", 1, [&] { ioc_.sync_state(archive); });
      if (archive.section_version() >= 4) {
        storage_.sync_state(archive);
      } else {
        archive.section("Floppy", 1, [&] { storage_.sync_floppy(archive, static_cast<std::int64_t>(cycles_)); });
      }
      archive.section("Keyboard", 2, [&] { keyboard_.sync_state(archive); });
      archive.section("CMOS", 2, [&] { cmos_.sync_state(archive); });
      archive.section("VIDC", 1, [&] { video_.sync_state(archive); });
      if (archive.section_version() >= 3) {
        monitor_.sync_state(archive);
      }
    });
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override {
    return model_.cpu == devices::ArmModel::Arm3 ? "ARM3" : arm250_ ? "ARM250" : "ARM2";
  }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return cycles_; }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (unsigned i = 0; i < 16; ++i) {
      values.push_back({std::format("R{}", i), cpu_.reg(i), 32});
    }
    values.push_back({"PC", cpu_.pc(), 26});
    values.push_back({"PSR", cpu_.psr(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.jump(static_cast<unsigned>(value));
      return true;
    }
    for (unsigned i = 0; i < 15; ++i) {
      if (name == std::format("R{}", i)) {
        cpu_.reg(i) = static_cast<unsigned>(value);
        return true;
      }
    }
    return false;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto location = static_cast<unsigned>(address) & cpu_.kProgram;
    return {devices::arm_disassemble(location, peek_word(location)), 4};
  }
  std::string trace_header() const override { return "PC       Opcode    Instruction    ARM registers"; }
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

  // ---- SaveRam: the CMOS RAM, with its clock ----
  std::string save_ram_name() const override { return std::format("archimedes-{}-{}-cmos", model_.id, system_); }
  std::vector<std::uint8_t> save_ram() const override { return {cmos_.bytes_.begin(), cmos_.bytes_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == cmos_.bytes_.size()) {
      std::ranges::copy(data, cmos_.bytes_.begin());
    } else {
      cmos_.bytes_ = default_settings_;
    }
    cmos_.initialise_calendar();
  }

private:
  // The IDE disk's registers are the chip's ports 1F0-1F7 and 3F6 (MAME upc82c710.cpp and upc82c711.cpp), its data 16
  // bits wide: the register, 8 for the control block's, or -1 for a port of another part.
  int ide_port(unsigned address) const {
    constexpr unsigned kDmaStart = 0x03012000;
    constexpr int kFirst = 0x1f0;
    constexpr int kControl = 0x3f6;
    address &= kSuperIoMask;
    if (model_.hard_disk != HardDiskCable::Ide || address < kSuperIoStart || address >= kDmaStart) {
      return -1;
    }
    const int port = static_cast<int>(address >> 2 & 0x3ff);
    return port == kControl ? 8 : port >= kFirst && port < kFirst + 8 ? port - kFirst : -1;
  }
  std::uint32_t read_ide(int reg) {
    auto& ide = storage_.ide();
    const auto now = static_cast<std::int64_t>(cycles_);
    const std::uint32_t value = reg == 0 ? ide.read_data(now) : reg == 8 ? ide.alternate_status() : ide.read(reg);
    hard_disk_line();
    return value;
  }
  void write_ide(int reg, std::uint32_t value) {
    auto& ide = storage_.ide();
    const auto now = static_cast<std::int64_t>(cycles_);
    if (reg == 0) {
      ide.write_data(static_cast<std::uint16_t>(value), now);
    } else if (reg == 8) {
      ide.write_control(static_cast<std::uint8_t>(value), now);
    } else {
      ide.write(reg, static_cast<std::uint8_t>(value), now);
    }
    hard_disk_line();
  }

  // The HD63463 is on IOC's peripheral 5, beside the latches: written on D16-D31, read on D0-D15, and its status on
  // D8-D15 (what RISC OS 3.11's driver at &038E0160 does).
  enum St506Register : unsigned {
    kCommand = 0x00,
    kDataOut = 0x04,
    kDmaIn = 0x08,
    kStatus = 0x20,
    kDataIn = 0x24,
    kDmaOut = 0x28
  };
  bool st506_port(unsigned address) const {
    const unsigned offset = address & 0x7c;
    return model_.hard_disk == HardDiskCable::St506 && (address & kIocMask) == kIoebSelect &&
           (offset < 0x10 || (offset >= kStatus && offset < kStatus + 0x10));
  }
  static std::uint16_t swapped(std::uint32_t value) {
    return static_cast<std::uint16_t>((value & 0xff) << 8 | (value >> 8 & 0xff));
  }
  std::uint32_t read_st506(unsigned address) {
    auto& controller = storage_.st506();
    std::uint32_t value = kOpenBus;
    switch (address & 0x7c) {
    case kDmaIn:
    case kDmaIn + 4:
      value = swapped(controller.read_dma(static_cast<std::int64_t>(cycles_)));
      break;
    case kStatus:
      value = static_cast<std::uint32_t>(controller.status()) << 8;
      break;
    case kDataIn:
      value = controller.read_data();
      break;
    }
    hard_disk_line();
    return value;
  }
  void write_st506(unsigned address, std::uint16_t value) {
    auto& controller = storage_.st506();
    switch (address & 0x7c) {
    case kCommand:
      controller.command(static_cast<std::uint8_t>(value), static_cast<std::int64_t>(cycles_));
      break;
    case kDataOut:
      controller.write_data(value);
      break;
    case kDmaOut:
    case kDmaOut + 4:
      controller.write_dma(swapped(value), static_cast<std::int64_t>(cycles_));
      break;
    }
    hard_disk_line();
  }
  void hard_disk_line() {
    if (model_.hard_disk == HardDiskCable::Ide) {
      ioc_.hard_disk(storage_.ide().interrupt());
    } else if (model_.hard_disk == HardDiskCable::St506) {
      ioc_.hard_disk(storage_.st506().interrupt() || storage_.st506().data_request());
    }
  }

  // ADFS looks for as many hard disks as its settings say, and waits long for one that isn't there. The disk's owner
  // would say *Configure IDEDiscs 1 (or HardDiscs 1), Drive 4 and Boot after fitting it: so does this, by itself, when
  // a disk is fitted or taken away.
  void count_hard_disks() {
    constexpr std::size_t kSettings = 0x10; // the clock's registers come before them
    constexpr std::size_t kChecksum = 0x3f;
    constexpr std::size_t kDrive = 0x4b;  // bits 0-2: the drive ADFS starts with
    constexpr std::size_t kStart = 0x50;  // bit 4: start from the disk
    constexpr std::size_t kDrives = 0xc7; // bits 7 and 6 count the IDE disks, 5 to 3 the ST-506 ones
    constexpr int kFirstHardDisk = 4;
    if (model_.hard_disk == HardDiskCable::None) {
      return;
    }
    const bool ide = model_.hard_disk == HardDiskCable::Ide;
    const int shift = ide ? 6 : 3;
    const int mask = (ide ? 3 : 7) << shift;
    auto& bytes = cmos_.bytes_;
    const int before = (bytes[kDrives] & mask) >> shift;
    const int count = storage_.hard_disk_fitted() ? std::max(before, 1) : 0;
    if (count == before) {
      return;
    }
    const bool fitted = count != 0;
    bytes[kDrives] = static_cast<std::uint8_t>((bytes[kDrives] & ~mask) | count << shift);
    bytes[kDrive] = static_cast<std::uint8_t>((bytes[kDrive] & ~7) | (fitted ? kFirstHardDisk : 0));
    bytes[kStart] = static_cast<std::uint8_t>((bytes[kStart] & ~0x10) | (fitted ? 0x10 : 0));
    int sum = 1;
    for (std::size_t i = kSettings; i < bytes.size(); ++i) {
      sum += i == kChecksum ? 0 : bytes[i];
    }
    bytes[kChecksum] = static_cast<std::uint8_t>(sum);
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&storage_);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&storage_);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&storage_);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
    default:
      return nullptr;
    }
  }
  unsigned rom_offset(unsigned address) const { return address & static_cast<unsigned>(rom_.size() - 1); }
  unsigned peek_word(unsigned address) const {
    if (memory_.overlay() || address >= Memc::kTranslator) {
      return load(rom_, rom_offset(address), false);
    }
    const auto offset = memory_.translate(address, false, false);
    return offset == Memc::kAbort ? kOpenBus : load(ram_, offset, false);
  }
  void trace_instruction() const {
    const auto pc = cpu_.pc();
    std::string values;
    for (unsigned i = 0; i < 16; ++i) {
      values += std::format(" R{}={:08X}", i, cpu_.reg(i));
    }
    trace_({std::format("{:07X}  {:08X}  {}", pc, peek_word(pc), disassemble(pc).text), values});
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 1u << 26; }
    int word_size() const override { return 4; }
    std::uint8_t peek(std::uint64_t address) const override {
      return static_cast<std::uint8_t>(machine_.peek_word(static_cast<unsigned>(address) & ~3u) >> ((address & 3) * 8));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const auto offset = machine_.memory_.translate(static_cast<unsigned>(address), false, true);
      if (offset != Memc::kAbort) {
        machine_.ram_[offset] = value;
      }
    }

  private:
    Machine& machine_;
  };

  ControllerDefinition controller_{"Acorn Archimedes"};
  Keyboard keyboard_{controller_};
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  std::uint64_t cycles_ = 0;
  std::uint64_t fast_phase_ = 0;
  const Model& model_;
  std::string system_; // the ROM's setting
  bool a5000_; // a Super I/O board: the A5000's or the ARM250 machines'
  bool smc711_;
  bool arm250_;
  std::vector<std::size_t> joystick_;
  std::array<std::uint8_t, 2> joystick_bits_{0x7f, 0x7f};
  static constexpr unsigned kLowScratch = 0x03010bfc; // port 2FF
  static constexpr unsigned kConfigData = 0x03010fc4; // port 3F1, the 82C711's configuration data
  std::uint8_t low_scratch_ = 0;
  bool uart_moved_ = false;
  // RISC OS 3.11 &03821C54 writes 55 to the UART scratch register
  // and checks it at &03821C7C to identify the Super I/O chip.
  static constexpr unsigned kSerialScratch = 0x03010ffc;
  std::uint8_t serial_scratch_ = 0;
  bool polled_ = false;
  bool interrupt_ = false;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  Memc memory_;
  Ioc ioc_;
  Storage storage_{{.super_io = a5000_, .hard_disk = model_.hard_disk}, kClock};
  Floppy& floppy_ = storage_.floppy();
  Cmos cmos_;
  std::array<std::uint8_t, 256> default_settings_{}; // the CMOS RAM's, as Acorn's defaults have them
  Vidc video_;
  // The monitor (a cosmetic setting): whether it takes the mode the VIDC is set to, and its blank while it locks
  // to a new one.
  devices::MultisyncTimebase monitor_{devices::MonitorScan::akf18()};
  AudioView audio_{};
  mutable devices::Arm<Machine> cpu_;
  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"Physical RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &rom_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

class Factory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"a310", "Archimedes 310", "The A310 with RISC OS 3.11.", {{"model", s("aa310")}}},
        {"a310-arthur",
         "Archimedes 310 with Arthur",
         "The A310 with Arthur 1.20, as it first came.",
         {{"model", s("aa310")}, {"rom", s("120")}}},
        {"a305", "Archimedes 305", "The A305 (512K).", {{"model", s("aa305")}}},
        {"a440", "Archimedes 440", "The A440 with 4 MB.", {{"model", s("aa440")}}},
        {"a410", "Archimedes 410/1", "The A410/1 with 1 MB.", {{"model", s("aa4101")}}},
        {"a420", "Archimedes 420/1", "The A420/1 with 2 MB, enough for most games.", {{"model", s("aa4201")}}},
        {"a441", "Archimedes 440/1", "The A440/1 with 4 MB.", {{"model", s("aa4401")}}},
        {"a3000", "BBC A3000", "The A3000 with RISC OS 3.11.", {{"model", s("aa3000")}}},
        {"a3000-ro2",
         "BBC A3000 with RISC OS 2",
         "The A3000 with RISC OS 2.01, as it came.",
         {{"model", s("aa3000")}, {"rom", s("201")}}},
        {"a540", "Archimedes 540", "The A540 with its ARM3.", {{"model", s("aa540")}}},
        {"a5000", "A5000", "The A5000 with its ARM3 and RISC OS 3.", {{"model", s("aa5000")}}},
        {"a3010", "A3010", "The ARM250 A3010.", {{"model", s("aa3010")}}},
        {"a3020", "A3020", "The ARM250 A3020.", {{"model", s("aa3020")}}},
        {"a4000", "A4000", "The ARM250 A4000.", {{"model", s("aa4000")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"archimedes",
                                "Archimedes",
                                "Acorn Archimedes",
                                "Acorn Archimedes",
                                "Vitrine contributors",
                                "The Archimedes 300 and 400 series, BBC A3000 and A5000 with Arthur or RISC OS.",
                                "Acorn", 1987};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Acorn ARM2, 8 MHz", "Acorn VIDC1a", "Acorn VIDC1a", "1M", "3.5-inch disk (WD1772)"},
        {"aa305", "", "", "", "512K", ""},
        {"aa440", "", "", "", "4M", "3.5-inch disk (WD1772), hard disk"},
        {"aa4101", "", "", "", "1M", "3.5-inch disk (WD1772), hard disk"},
        {"aa4201|aa4401", "", "", "", "2M", "3.5-inch disk (WD1772), hard disk"},
        {"aa4401", "", "", "", "4M", ""},
        {"aa540", "Acorn ARM3, 26 MHz", "", "", "4M", "3.5-inch disk (WD1772)"},
        {"aa5000", "Acorn ARM3, 25 MHz", "", "", "2M", "3.5-inch disk (82C710), hard disk"},
        {"aa3010|aa3020", "Acorn ARM250, 12 MHz", "", "", "1M", "3.5-inch disk (82C711)"},
        {"aa3020", "", "", "", "2M", "3.5-inch disk (82C711), hard disk"},
        {"aa4000", "Acorn ARM250, 12 MHz", "", "", "2M", "3.5-inch disk (82C711), hard disk"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const auto& model : kModels) {
        models.push_back({std::string(model.id), std::string(model.label)});
      }
      schema.add_enum("model", "Model", "Choose the computer and its fitted RAM.", "aa310", models);
      schema.add_enum("rom", "Operating system", "Choose the system ROM and matching CMOS defaults.", "311",
                      {{"311", "RISC OS 3.11"},
                       {"310", "RISC OS 3.10"},
                       {"300", "RISC OS 3.00"},
                       {"201", "RISC OS 2.01"},
                       {"200", "RISC OS 2.00"},
                       {"120", "Arthur 1.20"},
                       {"030", "Arthur 0.30"},
                       {"test", "Diagnostic ROMs"}});
      return schema;
    }();
    return kSync;
  }
  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      // The monitor (cosmetic: the machine runs the same): a mode it can't take shows nothing, as on the real one,
      // and a new mode blanks while a multiscan locks to it.
      schema.add_enum("monitor", "Monitor",
                      "The monitor on the video port: Acorn's standard colour monitor (15 kHz modes only), the AKF18 "
                      "multiscan (15-38 kHz: the 24 kHz modes and VGA ones as well), or a VGA monitor (31 kHz modes "
                      "only).",
                      "akf18", {{"standard", "Standard (15 kHz)"}, {"akf18", "AKF18 multiscan"}, {"vga", "VGA"}});
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const auto kFirmware = [] {
      std::vector<FirmwareRequirement> files;
      for (const auto& dump : kDumps) {
        files.push_back({firmware_id(dump),
                         dump.file,
                         dump.system == "311" || dump.system == "riscos3",
                         {{dump.hash, dump.bytes, dump.file}}});
        if (dump.system.starts_with("3") || dump.system == "riscos3") {
          files.back().known_dumps.push_back({dump.hash, dump.bytes, std::string("aa5000_") + (dump.file + 6)});
        }
        if (dump.system == "riscos3") {
          files.back().known_dumps.push_back({dump.hash, dump.bytes, "aa3010_cmos_riscos3.bin"});
        }
      }
      return files;
    }();
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};
} // namespace archimedes

const emu::CoreFactory& archimedes_factory() {
  static const archimedes::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
