// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/atari030.h"

#include "Moira.h"
#include "cores/atari030/clocks.h"
#include "cores/atari030/firmware.h"
#include "cores/atari030/nvram.h"
#include "cores/atari030/storage.h"
#include "cores/atari030/table_walk.h"
#include "cores/atari030/tt_scsi.h"
#include "cores/atari030/tt_video.h"
#include "cores/atarist/dma_sound.h"
#include "cores/atarist/ikbd.h"
#include "cores/atarist/mega_ste.h"
#include "cores/atarist/ports.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/io/mc68901/mc68901.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <climits>
#include <format>
#include <stdexcept>

namespace vitrine::cores {
namespace atari030 {
using namespace emu;
using atarist::DmaSound;
using atarist::Ikbd;
using atarist::MegaSte;
using atarist::MidiPort;
using atarist::ParallelPort;

// The memory map (Atari's TT030 Hardware Reference Manual; Hatari stMemory.c and ioMemTabTT.c).
constexpr std::uint32_t kStEnd = 0x00e00000; // the ST RAM's space, up to 14 MB
constexpr std::uint32_t kRom = 0x00e00000;
constexpr std::uint32_t kCartridge = 0x00fa0000;
constexpr std::uint32_t kCartridgeEnd = 0x00fc0000;
constexpr std::uint32_t kIo = 0x00ff8000;
constexpr std::uint32_t kLowEnd = 0x01000000; // of the first 16 MB, which FF000000 repeats
constexpr std::uint32_t kTtRam = TtMemory::kTtBase;
constexpr std::uint32_t kMegabyte = 1024 * 1024;
constexpr std::uint32_t kProtected = 0x800; // no user program reaches the first 2K

// The I/O space's addresses, by their low sixteen bits.
constexpr int kConfiguration = 0x8001;
constexpr int kVideo = 0x8200;
constexpr int kVideoEnd = 0x8280;
constexpr int kTtPalette = 0x8400;
constexpr int kTtPaletteEnd = 0x8600;
constexpr int kDma = 0x8604;
constexpr int kDensity = 0x860e;
constexpr int kDmaEnd = 0x8610;
constexpr int kScsiDma = 0x8700;
constexpr int kScsiDmaEnd = 0x8720;
constexpr int kScsi = 0x8780;
constexpr int kScsiEnd = 0x8790;
constexpr int kPsg = 0x8800;
constexpr int kPsgEnd = 0x8900;
constexpr int kDmaSound = 0x8900;
constexpr int kDmaSoundEnd = 0x8926;
constexpr int kDmaSoundSpace = 0x8940;
constexpr int kNvram = 0x8960;
constexpr int kNvramEnd = 0x8964;
constexpr int kSccDma = 0x8c00; // the serial chip's DMA registers: kept, though nothing moves
constexpr int kSccDmaEnd = 0x8c20;
constexpr int kScc = 0x8c80;
constexpr int kSccEnd = 0x8c88;
constexpr int kSccSpace = 0x8c90;
constexpr int kScu = 0x8e00;
constexpr int kScuEnd = 0x8e10;
constexpr int kSwitches = 0x9200;
constexpr int kMfp = 0xfa00;
constexpr int kTtMfp = 0xfa80;
constexpr int kMfpLength = 0x30;
constexpr int kMfpSpace = 0x40;
constexpr int kAcia = 0xfc00;
constexpr int kAciaEnd = 0xfc08;
constexpr int kAciaSpace = 0xfc10;

// Waits, in the 68030's clocks beyond the two that Moira's tables have for a bus cycle. The ST RAM gives the processor
// a turn every 250 ns, between the shifter's; the TT RAM is page-mode memory of its own on the 32 MHz bus, and quick
// for the rest of a burst (Atari's TT030 Hardware Reference Manual describes both; the counts are estimates from it).
constexpr int kRamTurn = 8;
constexpr int kRamWait = 2;
constexpr int kTtRamWait = 5;
constexpr int kTtRamBurstWait = 1;
constexpr int kRomWait = 6;
constexpr int kFastRomWait = 4;                  // with the memory register's top bit set,
constexpr std::uint8_t kRomWaitStatesOff = 0x80; // as Atari's TT field diagnostic cartridge tests
constexpr int kCartridgeWait = 14;
constexpr int kAcknowledge = 24; // an interrupt's vector, over the 8 MHz bus

// The board's side, in its own cycles.
constexpr int kChunk = 96;    // the parts that count time are never further behind than this
constexpr int kBusyChunk = 8; // while a hard disk sends its bytes
constexpr int kIoWait = 4;    // a bus cycle on the 8 MHz side
constexpr int kChipWait = 4;  // the MFPs, the DMA chip and the YM2149 hold the processor for another
constexpr int kEClock = 10;
constexpr int kAciaWait = 6;

constexpr std::int64_t kColourField = 1016LL * 526;
constexpr std::int64_t kHighField = 448LL * 1002;

devices::MonitorScan monitor_scan(bool high) {
  auto scan = devices::MonitorScan::vga(); // Atari's PTC1426
  if (high) {
    scan.line[0] = {7000000, 7300000}; // the TTM195, 72 kHz at 72 Hz
    scan.field = {7000, 7300};
  }
  return scan;
}

class Machine;
class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {
    setModel(CPUModel::M68030);
    setCPModel(CPModel::M68882);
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

// The Atari TT030's board: a 68030 with its caches and MMU and a 68882, both at 32 MHz (Moira, built privately with bus
// errors), over the ST family's parts, which are the atarist core's own and shared devices. This folder has what is the
// TT's: its shifter and beam (tt_video.h), the SCSI port (tt_scsi.h), the clock with its settings (nvram.h) and what
// the drives hold (storage.h). Sources are in docs/atari030.md.
//
// Time is in clocks of the 32 MHz crystal. Moira gives an instruction's time at its end and calls advance(), which runs
// whatever has something to do by then; a program that touches the I/O space brings everything up to the moment first.
// The class lives in this file rather than a header because Moira is built in a private namespace for this core alone.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : high_monitor_(params.sync_settings.get_string("monitor") == "mono"),
        st_ram_(std::stoul(params.sync_settings.get_string("ram")) * kMegabyte),
        tt_ram_(std::stoul(params.sync_settings.get_string("tt_ram")) * kMegabyte), rom_(load_rom(params)),
        nvram_({language_number(params.sync_settings.get_string("language")), 0, 0}), keyboard_(controller_, params),
        parallel_(controller_, params.sync_settings.get_string("parallel")) {
    st_domain_.rebind(st_ram_);
    rom_domain_.rebind(rom_);
    if (!tt_ram_.empty()) {
      tt_domain_.rebind(tt_ram_);
      domains_.push_back(&tt_domain_);
    }
    if (parallel_.device() == ParallelPort::Device::Joysticks) {
      psg_.port_a_input = [this] { return parallel_.port_a(); };
      psg_.port_b_input = [this] { return parallel_.port_b(); };
    }
    for (std::size_t id = 0; id < Storage::kScsiDisks; ++id) {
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
    video_.reset(now_);
    reset_parts();
    cpu_.reset();
    schedule();
  }

  // What the /RESET line reaches: the reset button's, and the RESET instruction's.
  void reset_parts() {
    board_time_ = now_;
    mfp_phase_ = 0;
    for (auto* chip : {&mfp_, &tt_mfp_}) {
      *chip = {};
      chip->use_timer_d_for_serial(true);
    }
    main_pins_ = -1;
    tt_pins_ = -1;
    scu_.reset();
    dma_sound_.reset();
    psg_.reset();
    psg_register_ = 0;
    storage_.chip().reset();
    scsi_.reset(now_);
    keyboard_.reset();
    midi_.reset();
    density_.fill(0);
    scc_dma_.fill(0);
    for (auto& port : acia_) {
      port.power_on();
    }
    mfp_.set_timer_input(1, video_.display());
    tt_mfp_.set_timer_input(1, video_.display());
    update_inputs();
  }

  // ---- time ----

  void advance(int clocks) {
    now_ += clocks;
    if (now_ >= next_) {
      run_events();
    }
  }

  void run_events() {
    const std::int64_t target = now_;
    while (next_ <= target) {
      now_ = next_;
      catch_up();
      if (video_.next_event() <= now_) {
        const auto events = video_.step(st_ram_);
        if (events.display) {
          mfp_.set_timer_input(1, video_.display());
          tt_mfp_.set_timer_input(1, video_.display());
        }
        if (events.line) {
          pending_ |= MegaSte::kHblank;
        }
        if (events.field) {
          pending_ |= MegaSte::kVblank;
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
    next_ = std::min(video_.next_event(), board_time_ + chunk);
    const int ticks = std::min(mfp_.next_timer_event(), tt_mfp_.next_timer_event());
    if (ticks != INT_MAX) {
      const std::int64_t wanted = ticks * kMasterClock - mfp_phase_;
      // the MFPs are as far on as the board: whole cycles of it, so never earlier than the next
      const std::int64_t due = board_time_ + std::max<std::int64_t>((wanted + kMfpClock - 1) / kMfpClock, 1);
      next_ = std::min(next_, board_time_ + (due - board_time_ + kBoardTicks - 1) / kBoardTicks * kBoardTicks);
    }
    next_ = std::max(next_, now_ + 1);
  }

  // Brings the parts that count the board's cycles up to now.
  void catch_up() {
    const int cycles = static_cast<int>((now_ - board_time_) / kBoardTicks);
    if (cycles == 0) {
      return;
    }
    const std::int64_t ticks = static_cast<std::int64_t>(cycles) * kBoardTicks;
    board_time_ += ticks;
    mfp_phase_ += ticks * kMfpClock;
    if (mfp_phase_ >= kMasterClock) {
      const int mfp_ticks = static_cast<int>(mfp_phase_ / kMasterClock);
      mfp_phase_ %= kMasterClock;
      mfp_.clock(mfp_ticks);
      tt_mfp_.clock(mfp_ticks);
    }
    keyboard_.advance(cycles, kBoardClock, acia_[0]);
    (void)midi_.advance(cycles, board_time_ / kBoardTicks, kBoardClock, acia_[1]);
    (void)storage_.chip().advance(cycles, st_ram_);
    (void)storage_.chip().stolen(); // its turns on the bus are the shifter's to give, not the processor's
    scsi_.advance(board_time_, {st_ram_, tt_ram_});
    scu_.advance(cycles);
    nvram_.advance(ticks);
    const bool looped = dma_sound_.advance(cycles, sound_time(), st_ram_, mfp_);
    if (looped) {
      update_inputs(true); // XSINT falls for a moment between two passes (Hatari dmaSnd.c)
    }
    update_inputs();
  }

  // Board cycles into the frame, for the sound.
  [[nodiscard]] int sound_time() const { return static_cast<int>((board_time_ - frame_start_) / kBoardTicks); }

  // ---- interrupts ----

  void update_inputs(bool xsint_low = false) {
    int pins = 0xff;
    const bool xsint = dma_sound_.playing() && !xsint_low;
    if (high_monitor_ != xsint) {
      pins &= ~0x80;
    }
    if (storage_.chip().intrq()) {
      pins &= ~0x20;
    }
    if (acia_[0].irq() || acia_[1].irq()) {
      pins &= ~0x10;
    }
    if (!parallel_.busy()) {
      pins &= ~0x01;
    }
    if (pins != main_pins_) {
      main_pins_ = pins;
      mfp_.set_inputs(static_cast<std::uint8_t>(pins));
    }
    // The TT's own: 7 the NCR 5380, 6 the clock, 5 the SCSI port's DMA, 4 a disk changed (0 with one in), 3 the second
    // port's ring, 2 the serial chip's DMA (Atari's TT030 Hardware Reference Manual)
    int tt_pins = 0x4f;
    if (scsi_.interrupt()) {
      tt_pins |= 0x80;
    }
    if (nvram_.irq()) {
      tt_pins &= ~0x40;
    }
    if (!scsi_.dma_interrupt()) {
      tt_pins |= 0x20;
    }
    if (tt_pins != tt_pins_) {
      tt_pins_ = tt_pins;
      tt_mfp_.set_inputs(static_cast<std::uint8_t>(tt_pins));
    }
  }

  [[nodiscard]] int waiting() const { return pending_ | (mfp_.irq() || tt_mfp_.irq() ? MegaSte::kMfp : 0); }

  void update_irq() { cpu_.setIPL(static_cast<std::uint8_t>(scu_.level(waiting()))); }

  IrqMode acknowledge(int level, std::uint8_t* vector) {
    cpu_.elapse(kAcknowledge);
    int channel = -1;
    if (level == 6) {
      channel = tt_mfp_.irq() ? tt_mfp_.acknowledge() : mfp_.acknowledge();
    } else if (level == 5) {
      channel = scu_.acknowledge_serial();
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

  // The ST RAM as the memory configuration has it: banks of 2 or of 8 MB. TOS finds what is fitted by looking for where
  // a bank set too large repeats: its chips have nine address lines a side in place of eleven (Hatari stMemory.c).
  [[nodiscard]] std::uint32_t physical(std::uint32_t address) const {
    constexpr std::uint32_t kSmall = 2 * kMegabyte;
    constexpr std::uint32_t kLarge = 8 * kMegabyte;
    const auto fitted = static_cast<std::uint32_t>(st_ram_.size());
    const std::uint32_t first = fitted >= kLarge ? kLarge : kSmall;
    const std::uint32_t set = (configuration_ & 0x0c) == 0x08 ? kLarge : kSmall;
    if (set == first || configuration_ == 0) {
      return address;
    }
    if (address >= set) {
      return first + (address - set); // the second bank follows
    }
    if (set == kLarge) {
      return (address & 0xfff) | (address >> 13 & 0x1ff) << 12;
    }
    return (address & 0xfff) | (address >> 12 & 0x1ff) << 13;
  }

  [[nodiscard]] bool user() const { return (cpu_.getFC() & 4) == 0; }

  template <int kBytes>
  static std::uint32_t get(const std::uint8_t* from) {
    std::uint32_t value = 0;
    for (int i = 0; i < kBytes; ++i) {
      value = value << 8 | from[i];
    }
    return value;
  }
  template <int kBytes>
  static void put(std::uint8_t* to, std::uint32_t value) {
    for (int i = kBytes - 1; i >= 0; --i) {
      to[i] = static_cast<std::uint8_t>(value);
      value >>= 8;
    }
  }

  [[nodiscard]] int rom_wait() const { return (configuration_ & kRomWaitStatesOff) != 0 ? kFastRomWait : kRomWait; }

  void wait_st_ram() { cpu_.elapse(static_cast<int>(-now_ & (kRamTurn - 1)) + kRamWait); }

  void wait_tt_ram(std::uint32_t address) {
    // the rest of a burst comes at once after its first longword, in the same sixteen bytes
    const bool burst = now_ == tt_time_ && (address ^ tt_address_) < 16;
    cpu_.elapse(burst ? kTtRamBurstWait : kTtRamWait);
    tt_address_ = address;
    tt_time_ = now_;
  }

  // The processor's space: the first 16 MB again at the top. Anything between is the TT RAM or nothing.
  static std::uint32_t folded(std::uint32_t address) {
    return address >= 0xff000000 ? address & (kLowEnd - 1) : address;
  }

  void program_cycle(std::uint32_t address) { walk_.program_cycle(address); }

  void watch(std::uint32_t address, bool write) {
    if (ram_hook_ && (cpu_.getFC() & 3) == 1) {
      ram_hook_(address, write);
    }
  }

  template <int kBytes>
  std::uint32_t read(std::uint32_t full) {
    const auto address = folded(full);
    if (address < kStEnd) {
      if (address < kProtected) {
        if (user() && !walk_.reads<kBytes>(full)) {
          throw BusError(full);
        }
        if (address < 8) {
          cpu_.elapse(rom_wait());
          return get<kBytes>(&rom_[address]);
        }
      }
      const auto offset = physical(address);
      if (offset + kBytes > st_ram_.size()) {
        throw BusError(full);
      }
      wait_st_ram();
      watch(address, false);
      return get<kBytes>(&st_ram_[offset]);
    }
    if (address >= kTtRam) {
      const auto offset = address - kTtRam;
      if (offset + kBytes > tt_ram_.size()) {
        throw BusError(full);
      }
      wait_tt_ram(address);
      watch(address, false);
      return get<kBytes>(&tt_ram_[offset]);
    }
    if (address - kRom < rom_.size()) {
      cpu_.elapse(rom_wait());
      return get<kBytes>(&rom_[address - kRom]);
    }
    if (address >= kCartridge && address < kCartridgeEnd) {
      cpu_.elapse(kCartridgeWait);
      std::uint32_t value = 0;
      for (int i = 0; i < kBytes; ++i) {
        value = value << 8 | storage_.chip().cartridge(address - kCartridge + static_cast<std::uint32_t>(i));
      }
      return value;
    }
    if (address < kIo || user()) {
      throw BusError(full);
    }
    begin_io();
    std::uint32_t value = 0;
    for (int i = 0; i < kBytes; ++i) {
      value = value << 8 | read_io(static_cast<int>(address & 0xffff) + i, full);
    }
    end_io();
    return value;
  }

  template <int kBytes>
  void write(std::uint32_t full, std::uint32_t value) {
    const auto address = folded(full);
    if (address < kStEnd) {
      if (address < 8 || (address < kProtected && user() && !walk_.writes<kBytes>(full))) {
        throw BusError(full);
      }
      const auto offset = physical(address);
      if (offset + kBytes > st_ram_.size()) {
        throw BusError(full);
      }
      wait_st_ram();
      watch(address, true);
      put<kBytes>(&st_ram_[offset], value);
      return;
    }
    if (address >= kTtRam) {
      const auto offset = address - kTtRam;
      if (offset + kBytes > tt_ram_.size()) {
        throw BusError(full);
      }
      wait_tt_ram(address);
      watch(address, true);
      put<kBytes>(&tt_ram_[offset], value);
      return;
    }
    if (address < kIo || user()) {
      throw BusError(full);
    }
    begin_io();
    for (int i = 0; i < kBytes; ++i) {
      write_io(static_cast<int>(address & 0xffff) + i, static_cast<std::uint8_t>(value >> (kBytes - 1 - i) * 8), full);
    }
    end_io();
  }

  // ---- the I/O space ----

  void wait_board(int cycles) { cpu_.elapse(cycles * kBoardTicks); }

  void begin_io() {
    wait_board(kIoWait);
    catch_up();
  }
  void end_io() {
    update_inputs();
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

  std::uint8_t read_io(int address, std::uint32_t full) {
    const bool odd = (address & 1) != 0;
    if (address >= kVideo && address < kVideoEnd) {
      return video_.read(address - kVideo, now_);
    }
    if (address >= kTtPalette && address < kTtPaletteEnd) {
      return video_.read_palette(address - kTtPalette);
    }
    if (address >= kMfp && address < kMfp + kMfpSpace) {
      return read_mfp(mfp_, address - kMfp, full, false);
    }
    if (address >= kTtMfp && address < kTtMfp + kMfpSpace) {
      return read_mfp(tt_mfp_, address - kTtMfp, full, true);
    }
    if (address >= kAcia && address < kAciaSpace) {
      if (odd || address >= kAciaEnd) {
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
      if (address >= kDensity) {
        return density_[static_cast<std::size_t>(address - kDensity)];
      }
      if (!odd && storage_.chip().waits(static_cast<unsigned>(address - kDma), false)) {
        hold(kChipWait);
      }
      return storage_.chip().access(static_cast<unsigned>(address - kDma), false, 0);
    }
    if (address >= kDmaSound && address < kDmaSoundSpace) {
      return address < kDmaSoundEnd ? dma_sound_.access(address - kDmaSound, false, 0) : 0xff;
    }
    if (address >= kScsiDma && address < kScsiDmaEnd) {
      return scsi_.read_dma(address - kScsiDma);
    }
    if (address >= kScsi && address < kScsiEnd) {
      return odd ? scsi_.read_chip((address - kScsi) / 2, now_) : 0xff;
    }
    if (address >= kNvram && address < kNvramEnd) {
      return odd ? nvram_.read(address == kNvramEnd - 1) : 0xff;
    }
    if (address >= kSccDma && address < kSccDmaEnd) {
      return odd ? scc_dma_[static_cast<std::size_t>(address - kSccDma)] : 0;
    }
    if ((address >= kScc && address < kSccEnd) || (address >= kScu && address < kScuEnd)) {
      return access_scu(address, false, 0);
    }
    if (address >= kSccEnd && address < kSccSpace) {
      return 0;
    }
    if (address == kConfiguration) {
      return configuration_;
    }
    if (address == kSwitches || address == kSwitches + 1) {
      return address == kSwitches ? 0xbf : 0x00; // the board's switches (Hatari ioMemTabTT.c)
    }
    if (address == kConfiguration - 1 || address == 0x9000 || address == 0x9001) {
      return 0xff;
    }
    throw BusError(full);
  }

  std::uint8_t read_mfp(devices::Mc68901& chip, int offset, std::uint32_t full, bool second) {
    if (offset >= kMfpLength) {
      if (!second) {
        throw BusError(full);
      }
      return 0xff;
    }
    if ((offset & 1) == 0) {
      return 0xff;
    }
    hold(kChipWait);
    return chip.read(offset / 2);
  }

  std::uint8_t access_scu(int address, bool write, std::uint8_t value) {
    int waits = waiting();
    const auto result = scu_.access(0xff0000u | static_cast<std::uint32_t>(address), write, value, waits);
    // reaching the interrupt mask makes the blanks that are waiting go away
    pending_ &= waits;
    return result.value_or(0xff);
  }

  void write_io(int address, std::uint8_t value, std::uint32_t full) {
    const bool odd = (address & 1) != 0;
    if (address >= kVideo && address < kVideoEnd) {
      video_.write(address - kVideo, value);
      return;
    }
    if (address >= kTtPalette && address < kTtPaletteEnd) {
      video_.write_palette(address - kTtPalette, value);
      return;
    }
    if (address >= kMfp && address < kMfp + kMfpLength) {
      if (odd) {
        hold(kChipWait);
        mfp_.write((address - kMfp) / 2, value);
      }
      return;
    }
    if (address >= kTtMfp && address < kTtMfp + kMfpSpace) {
      if (odd && address < kTtMfp + kMfpLength) {
        hold(kChipWait);
        tt_mfp_.write((address - kTtMfp) / 2, value);
      }
      return;
    }
    if (address >= kAcia && address < kAciaSpace) {
      if (!odd && address < kAciaEnd) {
        hold_for_acia();
        acia_[static_cast<std::size_t>((address - kAcia) / 4)].write(address >> 1 & 1, value);
      }
      return;
    }
    if (address >= kPsg && address < kPsgEnd) {
      if (!odd) {
        hold(kChipWait);
        write_psg((address & 2) != 0, value);
      }
      return;
    }
    if (address >= kDma && address < kDmaEnd) {
      if (address >= kDensity) {
        density_[static_cast<std::size_t>(address - kDensity)] = value;
        storage_.chip().set_high_density((density_[1] & 3) == 3);
        return;
      }
      if (!odd && storage_.chip().waits(static_cast<unsigned>(address - kDma), true)) {
        hold(kChipWait);
      }
      (void)storage_.chip().access(static_cast<unsigned>(address - kDma), true, value);
      return;
    }
    if (address >= kDmaSound && address < kDmaSoundSpace) {
      if (address < kDmaSoundEnd) {
        (void)dma_sound_.access(address - kDmaSound, true, value);
        mfp_.set_timer_input(0, dma_sound_.playing());
      }
      return;
    }
    if (address >= kScsiDma && address < kScsiDmaEnd) {
      scsi_.write_dma(address - kScsiDma, value);
      return;
    }
    if (address >= kScsi && address < kScsiEnd) {
      if (odd) {
        scsi_.write_chip((address - kScsi) / 2, value, now_);
      }
      return;
    }
    if (address >= kNvram && address < kNvramEnd) {
      if (odd) {
        nvram_.write(address == kNvramEnd - 1, value);
      }
      return;
    }
    if (address >= kSccDma && address < kSccDmaEnd) {
      scc_dma_[static_cast<std::size_t>(address - kSccDma)] = value;
      return;
    }
    if ((address >= kScc && address < kSccEnd) || (address >= kScu && address < kScuEnd)) {
      access_scu(address, true, value);
      return;
    }
    if (address == kConfiguration) {
      configuration_ = value;
      return;
    }
    if ((address >= kSccEnd && address < kSccSpace) || address == kSwitches || address == kSwitches + 1 ||
        address == kConfiguration - 1 || address == 0x9000 || address == 0x9001) {
      return;
    }
    throw BusError(full);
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
    } else if (psg_register_ == 15) {
      port_b_ = value;
    }
  }

  // Without a trace, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address = folded(address);
    if (address < 8) {
      return rom_[address];
    }
    if (address < kStEnd) {
      const auto offset = physical(address);
      return offset < st_ram_.size() ? st_ram_[offset] : 0xff;
    }
    if (address >= kTtRam) {
      return address - kTtRam < tt_ram_.size() ? tt_ram_[address - kTtRam] : 0xff;
    }
    if (address - kRom < rom_.size()) {
      return rom_[address - kRom];
    }
    return address >= kCartridge && address < kCartridgeEnd ? storage_.chip().cartridge(address - kCartridge) : 0xff;
  }

  void poke(std::uint32_t address, std::uint8_t value) {
    address = folded(address);
    if (address >= 8 && address < kStEnd) {
      const auto offset = physical(address);
      if (offset < st_ram_.size()) {
        st_ram_[offset] = value;
      }
    } else if (address >= kTtRam && address - kTtRam < tt_ram_.size()) {
      tt_ram_[address - kTtRam] = value;
    }
  }

  // ---- the core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      std::ranges::fill(st_ram_, std::uint8_t{0});
      std::ranges::fill(tt_ram_, std::uint8_t{0});
    }
    if (input.pressed(power_) || input.pressed(reset_)) {
      restart();
      frame_start_ = board_time_;
    }
    const auto clock_start = cpu_.getClock();
    const auto start = now_;
    keyboard_.update(input);
    midi_.begin_frame();
    parallel_.begin_frame(input);
    storage_.begin_frame();
    update_inputs();
    polled_ = false;
    field_done_ = false;
    while (!field_done_) {
      if (cpu_.idle()) {
        cpu_.elapse(static_cast<int>(std::max<std::int64_t>(next_ - now_, 2)));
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
    monitor_.frame(video_.line_rate(), video_.field_rate(), (now_ - start) * 1'000'000'000 / kMasterClock);
    if (!monitor_.showing()) {
      video_.blank();
    }
    shown_high_ = video_.high();
    const int cycles = sound_time();
    frame_start_ = board_time_;
    psg_.end_frame(synth_, cycles);
    audio_.samples = synth_.end_frame(static_cast<std::uint32_t>(cycles));
    audio_ = dma_sound_.finish(cycles, audio_);
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, static_cast<std::uint64_t>(cpu_.getClock() - clock_start)};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    const int width = shown_high_ ? TtVideo::kHighWidth : TtVideo::kWidth;
    const int height = shown_high_ ? TtVideo::kHighHeight : TtVideo::kHeight;
    return {video_.pixels(), width, height, width, width, height, 1};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {static_cast<unsigned>(kMasterClock), static_cast<unsigned>(high_monitor_ ? kHighField : kColourField)};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { midi_.record = settings.get_bool("record_midi"); }

  void sync_state(StateArchive& archive) override {
    archive.section("Atari030", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync("Now", now_);
      archive.sync("BoardTime", board_time_);
      archive.sync("FrameStart", frame_start_);
      archive.sync("MfpPhase", mfp_phase_);
      archive.sync("Pending", pending_);
      archive.sync("MainPins", main_pins_);
      archive.sync("TtPins", tt_pins_);
      archive.sync("Configuration", configuration_);
      archive.sync("TtAddress", tt_address_);
      archive.sync("TtTime", tt_time_);
      walk_.sync_state(archive);
      archive.sync("PsgRegister", psg_register_);
      archive.sync("PortB", port_b_);
      archive.sync("ShownHigh", shown_high_);
      archive.sync_array("Density", std::span(density_));
      archive.sync_array("SccDma", std::span(scc_dma_));
      archive.sync_array("StRam", std::span(st_ram_));
      archive.sync_array("TtRam", std::span(tt_ram_));
      video_.sync_state(archive);
      monitor_.sync_state(archive);
      mfp_.sync_state(archive);
      tt_mfp_.sync_state(archive);
      scu_.sync_state(archive);
      nvram_.sync_state(archive);
      for (auto& port : acia_) {
        port.sync_state(archive);
      }
      storage_.sync_state(archive);
      scsi_.sync_state(archive);
      keyboard_.sync_state(archive);
      midi_.sync_state(archive);
      parallel_.sync_state(archive);
      dma_sound_.sync_state(archive);
      psg_.sync_state(archive);
      synth_.sync_state(archive);
    });
    if (archive.is_reading()) {
      schedule();
    }
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &st_domain_; }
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

  std::string save_ram_name() const override { return "AtariTT030-nvram"; }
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
    std::uint64_t size() const override { return kTtRam + machine_.tt_ram_.size(); }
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

  bool high_monitor_;
  std::vector<std::uint8_t> st_ram_;
  std::vector<std::uint8_t> tt_ram_;
  std::vector<std::uint8_t> rom_;
  Nvram nvram_;
  ControllerDefinition controller_{"Atari TT030"};
  Ikbd keyboard_;
  ParallelPort parallel_;
  MidiPort midi_;
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  bool polled_ = false;
  bool field_done_ = false;
  bool shown_high_ = false;

  std::int64_t now_ = 0;
  std::int64_t next_ = 0;
  std::int64_t board_time_ = 0;  // how far the parts of catch_up() are
  std::int64_t frame_start_ = 0; // in board_time_'s terms
  std::int64_t mfp_phase_ = 0;
  std::uint32_t tt_address_ = 0; // the TT RAM's last access, for its bursts
  std::int64_t tt_time_ = -1;
  TableWalk walk_;

  int pending_ = 0;
  int main_pins_ = -1;
  int tt_pins_ = -1;
  std::uint8_t configuration_ = 0;
  std::uint8_t psg_register_ = 0;
  std::uint8_t port_b_ = 0;
  std::array<std::uint8_t, 2> density_{};
  std::array<std::uint8_t, kSccDmaEnd - kSccDma> scc_dma_{};

  Processor cpu_{*this};
  TtVideo video_;
  devices::MultisyncTimebase monitor_{monitor_scan(high_monitor_)};
  devices::Mc68901 mfp_;
  devices::Mc68901 tt_mfp_;
  MegaSte scu_{kBoardClock}; // its System Control Unit and Z8530 are the TT's
  std::array<devices::Mc6850, 2> acia_;
  Storage storage_;
  TtScsi scsi_;
  DmaSound dma_sound_{kBoardClock};
  devices::Ay3891x psg_;
  devices::StereoSynth synth_;
  AudioView audio_{};

  BusDomain bus_{*this};
  ByteSpanDomain st_domain_{"RAM", st_ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain tt_domain_{"TT RAM", tt_ram_};
  std::vector<MemoryDomain*> domains_{&bus_, &st_domain_, &rom_domain_};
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
std::uint32_t Moira::read32(std::uint32_t address) const { return board(*this).read<4>(address); }
void Moira::write8(std::uint32_t address, std::uint8_t value) const { board(*this).write<1>(address, value); }
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).write<2>(address, value); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const { board(*this).write<4>(address, value); }
std::uint16_t Moira::read16OnReset(std::uint32_t address) const { return read16(address); }
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).peek(address) * 256 + board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* vector) const {
  return board(*this).acknowledge(level, vector);
}
// The ST side of the board and the cartridge port are sixteen bits wide, and what they hold isn't for the caches.
bool narrow(std::uint32_t address) {
  address = Machine::folded(address);
  return address >= kCartridge && address < kLowEnd;
}
std::uint8_t Moira::dsack(std::uint32_t address) const {
  board(*this).program_cycle(address);
  return narrow(address) ? DSACK_16 : DSACK_32;
}
bool Moira::ciin(std::uint32_t address) const { return narrow(address); }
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
    static const CoreInfo kInfo{"atari030",
                                "AtariTT",
                                "Atari TT030",
                                "Atari TT030",
                                "Vitrine contributors",
                                "Atari's 32 MHz 68030 workstation, with TOS 3 or EmuTOS.",
                                "Atari",
                                1990};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Motorola 68030 and 68882, 32 MHz", "Atari TT Shifter", "Yamaha YM2149F, DMA sound",
         "4M ST RAM, 4M TT RAM", "3.5-inch disk (WD1772), SCSI hard disk"},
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
      schema.add_enum("model", "Model", "Choose the computer.", "tt030", {{"tt030", "TT030"}});
      schema.add_enum("ram", "ST RAM", "The memory that the picture, the sound and the floppy disks can use.", "4",
                      {{"2", "2 MB"}, {"4", "4 MB"}, {"10", "10 MB"}});
      schema.add_enum("tt_ram", "TT RAM", "Fast memory for programs alone.", "4",
                      {{"0", "None"}, {"4", "4 MB"}, {"16", "16 MB"}, {"32", "32 MB"}, {"64", "64 MB"}});
      schema.add_enum("rom", "TOS", "Choose the system ROM.", "306",
                      {{"306", "3.06"}, {"emutos", "EmuTOS 1.4 (free)"}});
      add_languages(schema);
      schema.add_enum("monitor", "Monitor",
                      "The TTM195 shows TT high, 1280 x 960 in black and white, and nothing else. The colour monitor "
                      "shows all the other modes.",
                      "colour", {{"colour", "PTC1426 colour"}, {"mono", "TTM195 monochrome"}});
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
} // namespace atari030

const emu::CoreFactory& atari030_factory() {
  static const atari030::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
