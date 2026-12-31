// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/falcon030.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/atari030/clocks.h"
#include "cores/atari030/firmware.h"
#include "cores/atari030/nvram.h"
#include "cores/atari030/table_walk.h"
#include "cores/atarist/blitter.h"
#include "cores/atarist/ikbd.h"
#include "cores/atarist/ports.h"
#include "cores/falcon030/crossbar.h"
#include "cores/falcon030/falcon_scsi.h"
#include "cores/falcon030/firmware.h"
#include "cores/falcon030/pads.h"
#include "cores/falcon030/storage.h"
#include "cores/falcon030/videl.h"
#include "devices/cpu/dsp56001/dsp56001.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/io/mc68901/mc68901.h"
#include "devices/io/z8530/z8530.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <climits>
#include <format>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace falcon030 {
using namespace emu;
using atari030::kBoardClock;
using atari030::kBoardTicks;
using atari030::kMasterClock;
using atari030::kMfpClock;
using atarist::Blitter;
using atarist::Ikbd;
using atarist::MidiPort;
using atarist::ParallelPort;

// The memory map (Atari's Falcon030 Service Guide; Hatari stMemory.c, ioMemTabFalcon.c and ide.c). The processor has
// 24 address lines here.
constexpr std::uint32_t kAddressMask = 0x00ffffff;
constexpr std::uint32_t kRom = 0x00e00000;
constexpr std::uint32_t kIde = 0x00f00000;
constexpr std::uint32_t kIdeEnd = 0x00f00040;
constexpr std::uint32_t kCartridge = 0x00fa0000;
constexpr std::uint32_t kCartridgeEnd = 0x00fc0000;
constexpr std::uint32_t kIo = 0x00ff8000;
constexpr std::uint32_t kMegabyte = 1024 * 1024;
constexpr std::uint32_t kProtected = 0x800; // no user program reaches the first 2K

// The I/O space's addresses, by their low sixteen bits.
constexpr int kConfiguration = 0x8001;
constexpr int kMonitorMemory = 0x8006;
constexpr int kBusControl = 0x8007;
constexpr int kVidelRegisters = 0x8200;
constexpr int kVidelEnd = 0x82c4;
constexpr int kDma = 0x8604;
constexpr int kDmaAddress = 0x8608;
constexpr int kDensity = 0x860e;
constexpr int kDmaEnd = 0x8610;
constexpr int kPsg = 0x8800;
constexpr int kPsgEnd = 0x8804;
constexpr int kCrossbar = 0x8900;
constexpr int kCrossbarEnd = kCrossbar + Crossbar::kRegisters;
constexpr int kNvram = 0x8960;
constexpr int kNvramEnd = 0x8964;
constexpr int kBlitter = 0x8a00;
constexpr int kBlitterEnd = 0x8a40;
constexpr int kScc = 0x8c80;
constexpr int kSccEnd = 0x8c88;
constexpr int kPads = 0x9200;
constexpr int kPadsEnd = 0x9204;
constexpr int kPaddles = 0x9210;
constexpr int kPaddlesEnd = 0x9218;
constexpr int kLightPen = 0x9220;
constexpr int kLightPenEnd = 0x9224;
constexpr int kPalette = 0x9800;
constexpr int kPaletteEnd = 0x9c00;
constexpr int kDsp = 0xa200;
constexpr int kDspEnd = 0xa208;
constexpr int kMfp = 0xfa00;
constexpr int kMfpEnd = 0xfa30;
constexpr int kAcia = 0xfc00;
constexpr int kAciaEnd = 0xfc08;

// Where an ST's program may look for what isn't there: these answer while the bus behaves as an STE's (Hatari ioMem.c).
constexpr std::pair<int, int> kSteVoids[] = {
    {0x8002, 0x8005}, {0x8008, 0x800b}, {0x800e, 0x805f}, {0x8064, 0x81ff}, {0x82c4, 0x83ff}, {0x8560, 0x8560},
    {0x8564, 0x8564}, {0x8804, 0x88ff}, {0x8964, 0x896f}, {0x8c00, 0x8c7f}, {0x8c88, 0x8cff}, {0x9000, 0x91ff},
    {0x9204, 0x920f}, {0x9218, 0x921f}, {0x9224, 0x97ff}, {0x9c00, 0x9fff}, {0xc020, 0xc021}, {0xd020, 0xd020},
    {0xd074, 0xd075}, {0xd420, 0xd420}, {0xd425, 0xd425}, {0xd520, 0xd521}, {0xd530, 0xd531},
};

// FF8006: the monitor above, then the memory fitted, and the memory's waits (Hatari stMemory.c).
constexpr std::uint8_t kFourMegabytes = 0x16;
constexpr std::uint8_t kFourteenMegabytes = 0x26;
constexpr std::uint8_t kOneMegabyte = 0x06;

// FF8007.
constexpr std::uint8_t kFastProcessor = 0x01;
constexpr std::uint8_t kFastBlitter = 0x04;
constexpr std::uint8_t kFalconBus = 0x20;

// The YM2149's port A.
constexpr std::uint8_t kDspReset = 0x10;
constexpr std::uint8_t kIdeReset = 0x80;

// Waits, in the 68030's clocks beyond what Moira's tables have. The bus to the memory is sixteen bits wide and a cycle
// on it takes four clocks. The tables have two for a bus cycle, and one cycle for a longword; for a fetch, Moira counts
// six for the longword that a miss brings.
constexpr int kWordWait = 2;
constexpr int kSecondWordWait = 4;
constexpr int kFetchWait = 1;
constexpr int kRomWait = 2; // the ROM's own, on top of those
constexpr int kAcknowledge = 24;

// The board's side, in its own cycles of 8 MHz.
constexpr int kChunk = 96;     // the parts that count time are never further behind than this
constexpr int kBusyChunk = 8;  // while a hard disk sends its bytes
constexpr int kIoWait = 4;     // a bus cycle on the 8 MHz side
constexpr int kFastIoWait = 1; // and to the Videl, the crossbar and the DSP
constexpr int kDspByte = 2;    // the DSP's port is eight bits wide: each byte after the first is another bus cycle
constexpr int kChipWait = 4;   // the MFP, the DMA chip and the YM2149 hold the processor for another
constexpr int kEClock = 10;
constexpr int kAciaWait = 6;
constexpr int kSerialClock = 3672000; // the SCC's own crystal

constexpr std::int64_t kLongestFrame = kMasterClock / 13; // the most that a frame's sound has room for

Monitor monitor_type(std::string_view name) {
  if (name == "vga") {
    return Monitor::kVga;
  }
  if (name == "mono") {
    return Monitor::kMono;
  }
  return name == "tv" ? Monitor::kTelevision : Monitor::kRgb;
}

devices::MonitorScan monitor_scan(Monitor monitor) {
  auto scan = devices::MonitorScan::standard(); // Atari's SC1435
  if (monitor == Monitor::kVga) {
    scan.line[0] = {3000000, 4000000}; // a multisync one: programs set modes a little beyond VGA's
    scan.field = {4500, 10000};
  } else if (monitor == Monitor::kMono) {
    scan.line[0] = {3500000, 3650000}; // the SM124
    scan.field = {6900, 7400};
  }
  return scan;
}

// What the clock chip's settings start with: the mode that the desktop opens in, as TOS numbers them.
atari030::Nvram::Defaults first_settings(const SettingsValues& settings) {
  const auto monitor = monitor_type(settings.get_string("monitor"));
  const std::uint8_t language = atari030::language_number(settings.get_string("language"));
  switch (monitor) {
  case Monitor::kVga:
    return {language, 0x00, 0x1a}; // 640 x 480 in 16 colours
  case Monitor::kMono:
    return {language, 0x00, 0x88}; // 640 x 400 in two
  default:
    return {language, 0x01, 0x2a}; // 640 x 400 in 16, interlaced, 50 Hz
  }
}

class Machine;
class Processor final : public Moira {
public:
  Processor(Machine& machine, bool coprocessor) : machine_(machine) {
    setModel(CPUModel::M68030);
    setCPModel(coprocessor ? CPModel::M68882 : CPModel::NONE);
  }
  void elapse(int clocks);
  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // MC68030 User's Manual, 8.1.2: a second bus fault while the first is being taken stops the processor
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  // STOP, with no interrupt to look at: nothing happens until something outside does.
  [[nodiscard]] bool idle() const { return (flags & (State::STOPPED | State::CHECK_IRQ)) == State::STOPPED; }
  Machine& machine_;
};

// Moira's register and prefetch serializer onto an archive.
struct CpuArchive {
  StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The DSP's memories as the tools see them: a word of 24 bits in each four bytes, the highest first.
class DspDomain final : public MemoryDomain {
public:
  DspDomain(std::string name, devices::Dsp56001& dsp, devices::Dsp56001::Space space)
      : name_(std::move(name)), dsp_(dsp), space_(space) {}
  std::string_view name() const override { return name_; }
  std::uint64_t size() const override { return 0x10000 * 4; }
  Endian endian() const override { return Endian::Big; }
  int word_size() const override { return 4; }
  std::uint8_t peek(std::uint64_t address) const override {
    return static_cast<std::uint8_t>(word(address) >> shift(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    const std::uint32_t kept = word(address) & ~(0xffu << shift(address));
    const std::uint32_t changed = kept | static_cast<std::uint32_t>(value) << shift(address);
    dsp_.poke(space_, static_cast<std::uint16_t>(address / 4), changed & 0xffffff);
  }

private:
  static int shift(std::uint64_t address) { return static_cast<int>(3 - (address & 3)) * 8; }
  [[nodiscard]] std::uint32_t word(std::uint64_t address) const {
    return dsp_.peek(space_, static_cast<std::uint16_t>(address / 4));
  }
  std::string name_;
  devices::Dsp56001& dsp_;
  devices::Dsp56001::Space space_;
};

// The Atari Falcon030's board: a 68030 at 16 MHz with its caches and MMU (Moira, built privately with bus errors) on a
// sixteen-bit bus that it shares with the Videl and the blitter, a DSP56001 at 32 MHz, and the crossbar that joins the
// DSP, the sound DMA and the codec. Round them are the ST's parts, which are the atarist core's own and shared devices.
// This folder has the Falcon's: videl.h, crossbar.h, falcon_scsi.h, storage.h and pads.h. The TT's core lends the clock
// chip with its settings. Sources are in docs/falcon030.md.
//
// Time is in clocks of the 32 MHz crystal, two to each of the processor's. Moira gives an instruction's time at its end
// and calls advance(), which runs whatever has something to do by then; a program that touches the I/O space brings
// everything up to the moment first. The class lives in this file rather than a header because Moira is built in a
// private namespace for this core alone.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : monitor_type_(monitor_type(params.sync_settings.get_string("monitor"))),
        ram_(std::min<std::size_t>(std::stoul(params.sync_settings.get_string("ram")) * kMegabyte, kRom)),
        rom_(load_rom(params)), nvram_(first_settings(params.sync_settings)), keyboard_(controller_, params),
        parallel_(controller_, params.sync_settings.get_string("parallel")), pads_(controller_),
        cpu_(*this, params.sync_settings.get_string("fpu") == "68882") {
    ram_domain_.rebind(ram_);
    rom_domain_.rebind(rom_);
    if (parallel_.device() == ParallelPort::Device::Joysticks) {
      psg_.port_a_input = [this] { return parallel_.port_a(); };
      psg_.port_b_input = [this] { return parallel_.port_b(); };
    }
    for (std::size_t id = 0; id < Storage::kHardDisks - Storage::kIdeDisks; ++id) {
      scsi_.connect(static_cast<int>(id), &storage_.scsi_disk(id));
    }
    put_settings(params.settings);
    synth_.set_rates(kBoardClock, kAudioSampleRate);
    psg_.set_variant(devices::Ay3891x::Variant::YM2149);
    psg_.init_variable(kBoardClock / 4, kBoardClock);
    restart();
  }

  void restart() {
    configuration_ = 0;
    pending_ = 0;
    monitor_.reset();
    videl_.reset(now_);
    reset_parts();
    cpu_.reset();
    schedule();
  }

  // What the /RESET line reaches: the reset button's, and the RESET instruction's.
  void reset_parts() {
    board_time_ = now_;
    dsp_time_ = now_;
    mfp_phase_ = 0;
    set_bus_control(kFalconBus | kFastBlitter | kFastProcessor);
    mfp_ = {};
    mfp_.use_timer_d_for_serial(true);
    main_pins_ = -1;
    serial_.reset(board_cycles());
    blitter_ = {};
    crossbar_.reset(now_);
    dsp_.reset();
    psg_.reset();
    psg_register_ = 0;
    port_a_ = 0;
    storage_.chip().reset();
    storage_.ide().reset(now_);
    scsi_.reset(now_);
    keyboard_.reset();
    pads_.reset();
    midi_.reset();
    density_.fill(0);
    for (auto& port : acia_) {
      port.power_on();
    }
    mfp_.set_timer_input(1, videl_.display());
    update_inputs();
  }

  // ---- time ----

  void advance(int clocks) {
    now_ += static_cast<std::int64_t>(clocks) * scale_;
    if (now_ >= next_) {
      run_events();
    }
  }

  void run_events() {
    const std::int64_t target = now_;
    while (next_ <= target) {
      now_ = next_;
      catch_up();
      if (videl_.next_event() <= now_) {
        const auto events = videl_.step(ram_);
        if (events.display) {
          mfp_.set_timer_input(1, videl_.display());
        }
        if (events.line) {
          pending_ |= 1 << kLineLevel;
        }
        if (events.field) {
          pending_ |= 1 << kFieldLevel;
          field_done_ = true;
        }
      }
      schedule();
    }
    now_ = target;
    update_irq();
  }

  void schedule() {
    const bool busy = storage_.chip().hard_disk_busy() || scsi_.active();
    const std::int64_t chunk = (busy ? kBusyChunk : kChunk) * kBoardTicks;
    next_ = least(videl_.next_event(), board_time_ + chunk, crossbar_.next_event(), storage_.ide().next_event());
    const int ticks = mfp_.next_timer_event();
    if (ticks != INT_MAX) {
      const std::int64_t wanted = ticks * kMasterClock - mfp_phase_;
      // the MFP is as far on as the board: whole cycles of it, so never earlier than the next
      const std::int64_t due = std::max<std::int64_t>((wanted + kMfpClock - 1) / kMfpClock, 1);
      next_ = std::min(next_, board_time_ + (due + kBoardTicks - 1) / kBoardTicks * kBoardTicks);
    }
    next_ = std::max(next_, now_ + 1);
  }

  [[nodiscard]] std::uint64_t board_cycles() const { return static_cast<std::uint64_t>(board_time_ / kBoardTicks); }

  // Brings everything but the Videl up to now.
  void catch_up() {
    if (now_ > dsp_time_) {
      dsp_.run(static_cast<int>(now_ - dsp_time_)); // it has the crystal's own rate
      dsp_time_ = now_;
      crossbar_.advance(now_, ram_, dsp_);
      storage_.ide().run_to(now_);
      bool gpip = false;
      bool timer = false;
      if (crossbar_.take_repeat(gpip, timer)) {
        if (timer) {
          mfp_.set_timer_input(0, true);
        }
        if (gpip) {
          update_inputs(true);
        }
      }
      mfp_.set_timer_input(0, crossbar_.timer_line());
    }
    const int cycles = static_cast<int>((now_ - board_time_) / kBoardTicks);
    if (cycles != 0) {
      const std::int64_t ticks = static_cast<std::int64_t>(cycles) * kBoardTicks;
      board_time_ += ticks;
      mfp_phase_ += ticks * kMfpClock;
      if (mfp_phase_ >= kMasterClock) {
        const int mfp_ticks = static_cast<int>(mfp_phase_ / kMasterClock);
        mfp_phase_ %= kMasterClock;
        mfp_.clock(mfp_ticks);
      }
      keyboard_.advance(cycles, kBoardClock, acia_[0]);
      (void)midi_.advance(cycles, board_time_ / kBoardTicks, kBoardClock, acia_[1]);
      (void)storage_.chip().advance(cycles, ram_);
      stolen_ += storage_.chip().stolen() * kBoardTicks;
      scsi_.advance(board_time_, ram_);
      if (serial_.next_event() <= board_cycles()) {
        serial_.advance(board_cycles());
      }
      nvram_.advance(ticks);
    }
    update_inputs();
  }

  // Board cycles into the frame, for the sound.
  [[nodiscard]] int sound_time() const { return static_cast<int>((board_time_ - frame_start_) / kBoardTicks); }

  // ---- interrupts ----

  void update_inputs(bool repeated = false) {
    int pins = 0xff;
    if (!crossbar_.gpip_line() && !repeated) {
      pins &= ~0x80;
    }
    if (storage_.chip().intrq() || storage_.ide().interrupt() || scsi_.interrupt()) {
      pins &= ~0x20;
    }
    if (acia_[0].irq() || acia_[1].irq()) {
      pins &= ~0x10;
    }
    if (dsp_.host_request()) {
      pins &= ~0x08;
    }
    if (!parallel_.busy()) {
      pins &= ~0x01;
    }
    if (pins != main_pins_) {
      main_pins_ = pins;
      mfp_.set_inputs(static_cast<std::uint8_t>(pins));
    }
  }

  void update_irq() {
    int level = 0;
    if (mfp_.irq() || dsp_.host_request()) {
      level = kChipLevel;
    } else if (serial_.irq()) {
      level = kSerialLevel;
    } else if ((pending_ >> kFieldLevel & 1) != 0) {
      level = kFieldLevel;
    } else if ((pending_ >> kLineLevel & 1) != 0) {
      level = kLineLevel;
    }
    cpu_.setIPL(static_cast<std::uint8_t>(level));
  }

  IrqMode acknowledge(int level, std::uint8_t* vector) {
    cpu_.elapse(kAcknowledge);
    int channel = -1;
    if (level == kChipLevel) {
      channel = mfp_.irq() ? mfp_.acknowledge() : (dsp_.host_request() ? dsp_.host_vector() : -1);
    } else if (level == kSerialLevel) {
      channel = serial_.acknowledge();
    } else {
      pending_ &= ~(1 << level);
      update_irq();
      return IrqMode::AUTO;
    }
    update_irq();
    if (channel < 0) {
      return IrqMode::SPURIOUS;
    }
    *vector = static_cast<std::uint8_t>(channel);
    return IrqMode::USER;
  }

  // ---- memory ----

  void set_bus_control(std::uint8_t value) {
    bus_control_ = value;
    scale_ = (value & kFastProcessor) != 0 ? 2 : 4;
  }

  [[nodiscard]] bool user() const { return (cpu_.getFC() & 4) == 0; }
  [[nodiscard]] bool data_access() const { return (cpu_.getFC() & 3) == 1; }

  // A cycle on the bus to the memory. The Videl's reads come first: a longword costs the processor about one clock, in
  // bursts of sixteen (an estimate: the Service Guide gives the bursts and not their time).
  void wait_memory(std::uint32_t address, bool rom) {
    if (stolen_ != 0) {
      const int stolen = std::exchange(stolen_, 0);
      cpu_.elapse((stolen + scale_ - 1) / scale_);
    }
    const int fetched = videl_.take_fetched();
    if (fetched != 0) {
      cpu_.elapse((fetched * 2 + fetched / 8 + scale_ - 1) / scale_);
    }
    blitter_.cpu_access();
    int wait = kFetchWait;
    if (data_access()) {
      const bool second = (address & 2) != 0 && address == last_address_ + 2 && now_ == last_time_;
      wait = second ? kSecondWordWait : kWordWait;
    }
    cpu_.elapse(rom ? wait + kRomWait : wait);
    last_address_ = address;
    last_time_ = now_;
  }

  void program_cycle(std::uint32_t address) { walk_.program_cycle(address); }

  std::uint32_t read_table(std::uint32_t address) {
    walk_.table_cycle(address);
    const auto high = read<2, true>(address);
    return high << 16 | read<2, true>(address + 2);
  }

  void watch(std::uint32_t address, bool write) {
    if (ram_hook_ && data_access()) {
      ram_hook_(address, write);
    }
  }

  // `kTable`: the processor reads its translation tables, which is allowed anywhere whatever the program is.
  template <int kBytes, bool kTable = false>
  std::uint32_t read(std::uint32_t full) {
    const auto address = full & kAddressMask;
    const auto get = [](const std::uint8_t* from) {
      std::uint32_t value = 0;
      for (int i = 0; i < kBytes; ++i) {
        value = value << 8 | from[i];
      }
      return value;
    };
    if (address < kRom) {
      if (address < kProtected) {
        if (!kTable && user()) {
          throw BusError(full);
        }
        if (address < 8) {
          wait_memory(address, true);
          return get(&rom_[address]);
        }
      }
      if (address + kBytes > ram_.size()) {
        throw BusError(full);
      }
      wait_memory(address, false);
      watch(address, false);
      return get(&ram_[address]);
    }
    if (address - kRom < rom_.size()) {
      wait_memory(address, true);
      return get(&rom_[address - kRom]);
    }
    if (address >= kIde && address < kIdeEnd) {
      begin_io(kIoWait);
      const auto value = read_ide<kBytes>(static_cast<int>(address - kIde));
      end_io();
      return value;
    }
    if (address >= kCartridge && address < kCartridgeEnd) {
      wait_memory(address, true);
      std::uint32_t value = 0;
      for (int i = 0; i < kBytes; ++i) {
        value = value << 8 | storage_.chip().cartridge(address - kCartridge + static_cast<std::uint32_t>(i));
      }
      return value;
    }
    if (address < kIo || user()) {
      throw BusError(full);
    }
    const int offset = static_cast<int>(address & 0xffff);
    begin_io(io_wait(offset) + (is_dsp(offset) ? (kBytes - 1) * kDspByte : 0));
    std::uint32_t value = 0;
    for (int i = 0; i < kBytes; ++i) {
      value = value << 8 | read_io(offset + i, full);
    }
    end_io();
    return value;
  }

  template <int kBytes>
  void write(std::uint32_t full, std::uint32_t value) {
    const auto address = full & kAddressMask;
    if (address < kRom) {
      if (address < 8 || (address < kProtected && user() && !walk_.writes<kBytes>(full)) ||
          address + kBytes > ram_.size()) {
        throw BusError(full);
      }
      wait_memory(address, false);
      watch(address, true);
      for (int i = kBytes - 1; i >= 0; --i) {
        ram_[address + static_cast<std::uint32_t>(i)] = static_cast<std::uint8_t>(value);
        value >>= 8;
      }
      return;
    }
    if (address >= kIde && address < kIdeEnd) {
      begin_io(kIoWait);
      write_ide<kBytes>(static_cast<int>(address - kIde), value);
      end_io();
      return;
    }
    if (address < kIo || user()) {
      throw BusError(full);
    }
    const int offset = static_cast<int>(address & 0xffff);
    begin_io(io_wait(offset) + (is_dsp(offset) ? (kBytes - 1) * kDspByte : 0));
    for (int i = 0; i < kBytes; ++i) {
      write_io(offset + i, static_cast<std::uint8_t>(value >> (kBytes - 1 - i) * 8), full);
    }
    end_io();
  }

  // ---- the IDE port ----

  // The registers are on the odd addresses, four apart, and the data register is the first two words.
  static constexpr int kIdeAlternate = 0x39;
  static int ide_register(int offset) { return (offset & 3) == 1 && offset < 0x20 ? offset / 4 : 0; }

  template <int kBytes>
  std::uint32_t read_ide(int offset) {
    auto& ide = storage_.ide();
    if constexpr (kBytes == 2) {
      if (offset < 4) {
        return ide.read_data(now_);
      }
    }
    std::uint32_t value = 0;
    for (int i = 0; i < kBytes; ++i) {
      std::uint8_t byte = 0xff;
      if (offset + i == kIdeAlternate) {
        byte = ide.alternate_status();
      } else if (const int reg = ide_register(offset + i); reg != 0) {
        byte = ide.read(reg);
      }
      value = value << 8 | byte;
    }
    return value;
  }

  template <int kBytes>
  void write_ide(int offset, std::uint32_t value) {
    auto& ide = storage_.ide();
    if constexpr (kBytes == 2) {
      if (offset < 4) {
        ide.write_data(static_cast<std::uint16_t>(value), now_);
        return;
      }
    }
    for (int i = 0; i < kBytes; ++i) {
      const auto byte = static_cast<std::uint8_t>(value >> (kBytes - 1 - i) * 8);
      if (offset + i == kIdeAlternate) {
        ide.write_control(byte, now_);
      } else if (const int reg = ide_register(offset + i); reg != 0) {
        ide.write(reg, byte, now_);
      }
    }
  }

  // ---- the I/O space ----

  static bool is_dsp(int address) { return address >= kDsp && address < kDspEnd; }
  static int io_wait(int address) {
    const bool fast = (address >= kVidelRegisters && address < kVidelEnd) ||
                      (address >= kCrossbar && address < kCrossbarEnd) ||
                      (address >= kPalette && address < kPaletteEnd) || is_dsp(address);
    return fast ? kFastIoWait : kIoWait;
  }

  void wait_board(int cycles) { cpu_.elapse(cycles * kBoardTicks / scale_); }

  void begin_io(int cycles) {
    wait_board(cycles);
    catch_up();
  }
  void end_io() {
    update_inputs();
    mfp_.set_timer_input(0, crossbar_.timer_line());
    schedule();
    update_irq();
  }

  // A part with a slower bus of its own holds the processor up, and time goes on for everything meanwhile.
  void hold(int cycles) {
    wait_board(cycles);
    catch_up();
  }
  void hold_for_acia() {
    const auto phase = static_cast<int>(now_ / kBoardTicks % kEClock);
    hold(kAciaWait + (kEClock - phase) % kEClock);
  }

  // Where nothing answers: a bus error, but not everywhere while the bus is as the STE's.
  void check_void(int address, std::uint32_t full) const {
    const bool always = address == kConfiguration - 1 || address == 0x800c || address == 0x800d ||
                        (address >= 0xff82 && address < 0xff84);
    if (always) {
      return;
    }
    if ((bus_control_ & kFalconBus) == 0) {
      for (const auto& [first, last] : kSteVoids) {
        if (address >= first && address <= last) {
          return;
        }
      }
    }
    throw BusError(full);
  }

  std::uint8_t read_io(int address, std::uint32_t full) {
    const bool odd = (address & 1) != 0;
    if (address >= kVidelRegisters && address < kVidelEnd) {
      return videl_.read(address - kVidelRegisters, now_);
    }
    if (address >= kPalette && address < kPaletteEnd) {
      return videl_.read_palette(address - kPalette);
    }
    if (is_dsp(address)) {
      return dsp_.read_host(address - kDsp);
    }
    if (address >= kCrossbar && address < kCrossbarEnd) {
      return crossbar_.read(address - kCrossbar);
    }
    if (address >= kMfp && address < kMfpEnd) {
      if (!odd) {
        return 0xff;
      }
      hold(kChipWait);
      return mfp_.read((address - kMfp) / 2);
    }
    if (address >= kAcia && address < kAciaEnd) {
      if (odd) {
        return 0xff;
      }
      hold_for_acia();
      polled_ |= address == kAcia + 2;
      return acia_[static_cast<std::size_t>((address - kAcia) / 4)].read(address >> 1 & 1);
    }
    if (address >= kPsg && address < kPsgEnd) {
      if (odd) {
        return 0xff;
      }
      hold(kChipWait);
      return static_cast<std::uint8_t>(psg_.read());
    }
    if (address >= kDma && address < kDmaEnd) {
      return read_dma(address);
    }
    if (address >= kNvram && address < kNvramEnd) {
      return odd ? nvram_.read(address == kNvramEnd - 1) : 0xff;
    }
    if (address >= kBlitter && address < kBlitterEnd) {
      return blitter_.read(address - kBlitter);
    }
    if (address >= kScc && address < kSccEnd) {
      return odd ? read_serial(address) : 0xff;
    }
    if (address >= kPads && address < kPadsEnd) {
      polled_ = true;
      switch (address - kPads) {
      case 0:
        return 0xbf; // the board's switches: an AJAX floppy controller and the DMA sound (Hatari)
      case 1:
        return pads_.buttons();
      case 2:
        return pads_.directions();
      default:
        return 0xff;
      }
    }
    if ((address >= kPaddles && address < kPaddlesEnd) || (address >= kLightPen && address < kLightPenEnd)) {
      return 0xff;
    }
    if (address == kConfiguration) {
      return configuration_;
    }
    if (address == kMonitorMemory) {
      const std::uint8_t memory = ram_.size() == kRom        ? kFourteenMegabytes
                                  : ram_.size() == kMegabyte ? kOneMegabyte
                                                             : kFourMegabytes;
      return static_cast<std::uint8_t>(static_cast<int>(monitor_type_) << 6 | memory);
    }
    if (address == kBusControl) {
      return bus_control_;
    }
    check_void(address, full);
    return 0xff;
  }

  std::uint8_t read_dma(int address) {
    if (address >= kDensity) {
      return density_[static_cast<std::size_t>(address - kDensity)];
    }
    if (address < kDma + 2 && scsi_.selected()) {
      return scsi_.read(address - kDma, now_);
    }
    if ((address & 1) == 0 && storage_.chip().waits(static_cast<unsigned>(address - kDma), false)) {
      hold(kChipWait);
    }
    return storage_.chip().access(static_cast<unsigned>(address - kDma), false, 0);
  }

  std::uint8_t read_serial(int address) {
    const int channel = (address & 4) == 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
    return (address & 2) != 0 ? serial_.read_data(channel, board_cycles())
                              : serial_.read_control(channel, board_cycles());
  }

  void write_io(int address, std::uint8_t value, std::uint32_t full) {
    const bool odd = (address & 1) != 0;
    if (address >= kVidelRegisters && address < kVidelEnd) {
      videl_.write(address - kVidelRegisters, value);
      return;
    }
    if (address >= kPalette && address < kPaletteEnd) {
      videl_.write_palette(address - kPalette, value);
      return;
    }
    if (is_dsp(address)) {
      dsp_.write_host(address - kDsp, value);
      return;
    }
    if (address >= kCrossbar && address < kCrossbarEnd) {
      crossbar_.write(address - kCrossbar, value, dsp_);
      return;
    }
    if (address >= kMfp && address < kMfpEnd) {
      if (odd) {
        hold(kChipWait);
        mfp_.write((address - kMfp) / 2, value);
      }
      return;
    }
    if (address >= kAcia && address < kAciaEnd) {
      if (!odd) {
        hold_for_acia();
        acia_[static_cast<std::size_t>((address - kAcia) / 4)].write(address >> 1 & 1, value);
      }
      return;
    }
    if (address >= kPsg && address < kPsgEnd) {
      // the chip hears only the even addresses, but the second pair's odd ones only in the STE's way (Hatari psg.c)
      if (!odd) {
        hold(kChipWait);
        write_psg((address & 2) != 0, value);
      }
      return;
    }
    if (address >= kDma && address < kDmaEnd) {
      write_dma(address, value);
      return;
    }
    if (address >= kNvram && address < kNvramEnd) {
      if (odd) {
        nvram_.write(address == kNvramEnd - 1, value);
      }
      return;
    }
    if (address >= kBlitter && address < kBlitterEnd) {
      blitter_.write(address - kBlitter, value);
      return;
    }
    if (address >= kScc && address < kSccEnd) {
      if (odd) {
        const int channel = (address & 4) == 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
        if ((address & 2) != 0) {
          serial_.write_data(channel, value, board_cycles());
        } else {
          serial_.write_control(channel, value, board_cycles());
        }
      }
      return;
    }
    if (address >= kPads && address < kPadsEnd) {
      if (address == kPadsEnd - 1) {
        pads_.select(value);
      }
      return;
    }
    if (address == kConfiguration) {
      configuration_ = value;
      return;
    }
    if (address == kBusControl) {
      set_bus_control(value);
      return;
    }
    if (address == kMonitorMemory || (address >= kPaddles && address < kPaddlesEnd) ||
        (address >= kLightPen && address < kLightPenEnd)) {
      return;
    }
    check_void(address, full);
  }

  void write_dma(int address, std::uint8_t value) {
    if (address >= kDensity) {
      density_[static_cast<std::size_t>(address - kDensity)] = value;
      storage_.chip().set_high_density((density_[1] & 3) == 3);
      return;
    }
    if (address < kDma + 2) {
      if (scsi_.selected()) {
        scsi_.write(address - kDma, value, now_);
        return;
      }
      if ((storage_.chip().mode() & kSectorCountMode) != 0) {
        scsi_.write_count(address - kDma, value);
      }
    }
    if ((address & 1) == 0 && address < kDmaAddress &&
        storage_.chip().waits(static_cast<unsigned>(address - kDma), true)) {
      hold(kChipWait);
    }
    (void)storage_.chip().access(static_cast<unsigned>(address - kDma), true, value);
  }

  void write_psg(bool data, std::uint8_t value) {
    if (!data) {
      psg_register_ = value;
      psg_.select_register(value & 15);
      return;
    }
    psg_.update(synth_, sound_time());
    psg_.write(value);
    if (psg_register_ == 14) {
      storage_.chip().select_lines(value);
      parallel_.port_a_written(value, port_b_);
      if ((value & kDspReset) != 0) {
        dsp_.reset();
      }
      if ((value & kIdeReset) != 0 && (port_a_ & kIdeReset) == 0) {
        storage_.ide().reset(now_);
      }
      port_a_ = value;
    } else if (psg_register_ == 15) {
      port_b_ = value;
    }
  }

  // Without a trace, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (address < 8) {
      return rom_[address];
    }
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRom && address - kRom < rom_.size()) {
      return rom_[address - kRom];
    }
    return address >= kCartridge && address < kCartridgeEnd ? storage_.chip().cartridge(address - kCartridge) : 0xff;
  }

  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= 8 && address < ram_.size()) {
      ram_[address] = value;
    }
  }

  // ---- the core ----

  // The blitter has the bus: its next turn on it.
  void run_blitter() {
    blitter_.transfer(ram_, rom_, kRom);
    const bool fast = (bus_control_ & kFastBlitter) != 0;
    cpu_.elapse((fast ? 2 : 4) * kBoardTicks / scale_);
  }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      std::ranges::fill(ram_, std::uint8_t{0});
    }
    if (input.pressed(power_) || input.pressed(reset_)) {
      restart();
      frame_start_ = board_time_;
    }
    const auto clock_start = cpu_.getClock();
    const auto start = now_;
    keyboard_.update(input);
    pads_.update(input);
    midi_.begin_frame();
    parallel_.begin_frame(input);
    storage_.begin_frame();
    update_inputs();
    polled_ = false;
    field_done_ = false;
    while (!field_done_ && now_ - start < kLongestFrame) {
      if (blitter_.owns_bus()) {
        run_blitter();
        continue;
      }
      if (cpu_.idle()) {
        cpu_.elapse(static_cast<int>(std::max<std::int64_t>((next_ - now_ + scale_ - 1) / scale_, 2)));
        continue;
      }
      if (exec_) {
        exec_(cpu_.getPC());
      }
      if (step_) {
        step_({cpu_.getPC(), cpu_.getA(7), false});
      }
      if (trace_) {
        trace_({std::format("{:08X}  {}", cpu_.getPC(), disassemble(cpu_.getPC()).text),
                std::format("SR={:04X} SP={:08X}", cpu_.getSR(), cpu_.getA(7))});
      }
      cpu_.execute_instruction();
    }
    catch_up();
    schedule();
    monitor_.frame(videl_.line_rate(), videl_.field_rate(), (now_ - start) * 1'000'000'000 / kMasterClock);
    if (!monitor_.showing()) {
      videl_.blank();
    }
    const int cycles = sound_time();
    psg_.end_frame(synth_, cycles);
    const auto psg = synth_.end_frame(static_cast<std::uint32_t>(cycles));
    audio_ = crossbar_.finish(board_time_, psg);
    frame_start_ = board_time_;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, static_cast<std::uint64_t>(cpu_.getClock() - clock_start)};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override { return videl_.view(); }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    const auto field = std::max<std::int64_t>(videl_.field_length(), 1);
    return {static_cast<unsigned>(kMasterClock), static_cast<unsigned>(field)};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { midi_.record = settings.get_bool("record_midi"); }

  void sync_state(StateArchive& archive) override {
    archive.section("Falcon030", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync("Now", now_);
      walk_.sync_state(archive);
      archive.sync("BoardTime", board_time_);
      archive.sync("DspTime", dsp_time_);
      archive.sync("FrameStart", frame_start_);
      archive.sync("MfpPhase", mfp_phase_);
      archive.sync("LastAddress", last_address_);
      archive.sync("LastTime", last_time_);
      archive.sync("Stolen", stolen_);
      archive.sync("Pending", pending_);
      archive.sync("MainPins", main_pins_);
      archive.sync("Configuration", configuration_);
      archive.sync("BusControl", bus_control_);
      archive.sync("PsgRegister", psg_register_);
      archive.sync("PortA", port_a_);
      archive.sync("PortB", port_b_);
      archive.sync_array("Density", std::span(density_));
      archive.sync_array("Ram", std::span(ram_));
      videl_.sync_state(archive);
      monitor_.sync_state(archive);
      dsp_.sync_state(archive);
      crossbar_.sync_state(archive);
      blitter_.sync_state(archive);
      mfp_.sync_state(archive);
      serial_.sync_state(archive);
      nvram_.sync_state(archive);
      for (auto& port : acia_) {
        port.sync_state(archive);
      }
      storage_.sync_state(archive);
      scsi_.sync_state(archive);
      keyboard_.sync_state(archive);
      pads_.sync_state(archive);
      midi_.sync_state(archive);
      parallel_.sync_state(archive);
      psg_.sync_state(archive);
      synth_.sync_state(archive);
    });
    if (archive.is_reading()) {
      set_bus_control(bus_control_);
      schedule();
    }
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return "68030"; }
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
  std::string trace_header() const override { return "PC        Instruction    SR SP"; }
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

  std::string save_ram_name() const override { return "AtariFalcon030-nvram"; }
  std::vector<std::uint8_t> save_ram() const override { return nvram_.save(); }
  void load_save_ram(std::span<const std::uint8_t> data) override { nvram_.load(data); }

private:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&storage_);
    case ServiceId::MidiOut:
      return static_cast<MidiOut*>(&midi_);
    case ServiceId::Printer:
      return parallel_.device() == ParallelPort::Device::Printer ? static_cast<Printer*>(&parallel_) : nullptr;
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&storage_);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&storage_);
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    default:
      return nullptr;
    }
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return std::uint64_t{kAddressMask} + 1; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  static constexpr int kLineLevel = 2;
  static constexpr int kFieldLevel = 4;
  static constexpr int kSerialLevel = 5;
  static constexpr int kChipLevel = 6;
  static constexpr int kSectorCountMode = 0x10; // FF8606: FF8604 is the sector count

  Monitor monitor_type_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  atari030::Nvram nvram_;
  ControllerDefinition controller_{"Atari Falcon030"};
  Ikbd keyboard_;
  ParallelPort parallel_;
  Pads pads_;
  MidiPort midi_;
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  bool polled_ = false;
  bool field_done_ = false;

  std::int64_t now_ = 0;
  atari030::TableWalk walk_;
  std::int64_t next_ = 0;
  std::int64_t board_time_ = 0;  // how far the parts of catch_up() are
  std::int64_t dsp_time_ = 0;    // and those that count the crystal's clocks
  std::int64_t frame_start_ = 0; // in board_time_'s terms
  std::int64_t mfp_phase_ = 0;
  std::uint32_t last_address_ = 0; // of the memory's last cycle, to know a longword's second half
  std::int64_t last_time_ = -1;
  int scale_ = 2;  // the crystal's clocks to one of the processor's
  int stolen_ = 0; // clocks for which the DMA chip has had the bus

  int pending_ = 0; // the blanks waiting, a bit to a level
  int main_pins_ = -1;
  std::uint8_t configuration_ = 0;
  std::uint8_t bus_control_ = 0;
  std::uint8_t psg_register_ = 0;
  std::uint8_t port_a_ = 0;
  std::uint8_t port_b_ = 0;
  std::array<std::uint8_t, 2> density_{};

  Processor cpu_;
  Videl videl_{monitor_type_};
  devices::MultisyncTimebase monitor_{monitor_scan(monitor_type_)};
  devices::Dsp56001 dsp_;
  Crossbar crossbar_;
  Blitter blitter_;
  devices::Mc68901 mfp_;
  devices::Z8530 serial_{{static_cast<std::uint64_t>(kBoardClock), 1, static_cast<std::uint32_t>(kBoardClock),
                          static_cast<std::uint32_t>(kSerialClock)}};
  std::array<devices::Mc6850, 2> acia_;
  Storage storage_;
  FalconScsi scsi_{storage_.chip()};
  devices::Ay3891x psg_;
  devices::StereoSynth synth_{4096};
  AudioView audio_{};

  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  DspDomain dsp_x_{"DSP X", dsp_, devices::Dsp56001::Space::kX};
  DspDomain dsp_y_{"DSP Y", dsp_, devices::Dsp56001::Space::kY};
  DspDomain dsp_p_{"DSP P", dsp_, devices::Dsp56001::Space::kP};
  std::vector<MemoryDomain*> domains_{&bus_, &ram_domain_, &rom_domain_, &dsp_x_, &dsp_y_, &dsp_p_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Processor::elapse(int clocks) {
  clock += clocks;
  machine_.advance(clocks);
}

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  return static_cast<std::uint8_t>(board(*this).read<1>(address));
}
std::uint16_t Moira::read16(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).read<2>(address));
}
std::uint32_t Moira::read32(std::uint32_t address) const {
  // only for the translation tables: the program's longwords come by the word (dsack())
  return board(*this).read_table(address);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const { board(*this).write<1>(address, value); }
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).write<2>(address, value); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  board(*this).write<2>(address, value >> 16);
  board(*this).write<2>(address + 2, value & 0xffff);
}
std::uint16_t Moira::read16OnReset(std::uint32_t address) const { return read16(address); }
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).peek(address) * 256 + board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* vector) const {
  return board(*this).acknowledge(level, vector);
}
// The whole bus is sixteen bits wide, and what the I/O space and the cartridge hold isn't for the caches.
std::uint8_t Moira::dsack(std::uint32_t address) const {
  board(*this).program_cycle(address);
  return DSACK_16;
}
bool Moira::ciin(std::uint32_t address) const { return (address & kAddressMask) >= kIde; }
void Moira::didExecute(const char*, Instr instruction, Mode, Size, std::uint16_t) {
  if (instruction == Instr::RESET) {
    board(*this).reset_parts();
  }
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_ON_RESET
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#define VITRINE_MOIRA_HOST_DSACK
#define VITRINE_MOIRA_HOST_CIIN
#define VITRINE_MOIRA_HOST_DID_EXECUTE_INSTRUCTION
#include "moira_hooks.h"

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"falcon030",
                                "AtariFalcon",
                                "Atari Falcon030",
                                "Atari Falcon030",
                                "Vitrine contributors",
                                "Atari's last computer: a 68030 with a DSP and true colour, with TOS 4 or EmuTOS.",
                                "Atari",
                                1992};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Motorola 68030, 16 MHz; DSP56001, 32 MHz", "Atari Videl, BLiTTER", "16-bit stereo codec, Yamaha YM2149F",
         "4M or 14M RAM", "3.5-inch disk (AJAX), IDE and SCSI hard disks"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("port0", "Port 0", "Choose the device beside the joystick port.", "mouse",
                      {{"mouse", "Mouse"}, {"joystick", "Second joystick"}});
      schema.add_enum("parallel", "Parallel port",
                      "A printer prints to a file. The four-player adapter takes two more joysticks.", "none",
                      {{"none", "Nothing"}, {"printer", "Printer"}, {"joysticks", "Four-player adapter"}});
      schema.add_enum("model", "Model", "Choose the computer.", "falcon030", {{"falcon030", "Falcon030"}});
      schema.add_enum("ram", "RAM", "Most were sold with 4 MB. Many later programs want 14.", "14",
                      {{"1", "1 MB"}, {"4", "4 MB"}, {"14", "14 MB"}});
      schema.add_enum("fpu", "Coprocessor", "The socket for a 68882 was empty when the computer was new.", "none",
                      {{"none", "None"}, {"68882", "68882, 16 MHz"}});
      schema.add_enum(
          "rom", "TOS", "Choose the system ROM.", "404",
          {{"400", "4.00"}, {"401", "4.01"}, {"402", "4.02"}, {"404", "4.04"}, {"emutos", "EmuTOS 1.4 (free)"}});
      atari030::add_languages(schema);
      schema.add_enum("monitor", "Monitor",
                      "Some games and demos want an RGB monitor or a TV, and others VGA. The SM124 shows only ST high.",
                      "rgb", {{"rgb", "RGB colour"}, {"vga", "VGA"}, {"tv", "Television"}, {"mono", "SM124 mono"}});
      schema.add_enum("keyboard", "Keyboard processor",
                      "Atari's ROM is exact. Vitrine's own needs no file, but can't run programs that a few games and "
                      "demos load into the keyboard.",
                      "auto",
                      {{"auto", "Atari's ROM if it's there"}, {"rom", "Atari's ROM"}, {"protocol", "Vitrine's own"}});
      return schema;
    }();
    return kSchema;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", "Atari "); }
  std::map<std::string, std::string> default_bindings() const override { return Ikbd::bindings(); }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      emu::add_midi_module_settings(schema);
      schema.add_bool(
          "record_midi", "Record MIDI out",
          "Keep what the machine sends out of its MIDI port as a MIDI file (in userdata/midi), for music programs "
          "and games that play a synthesiser.",
          false);
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_files(); }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};
} // namespace falcon030

const emu::CoreFactory& falcon030_factory() {
  static const falcon030::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
