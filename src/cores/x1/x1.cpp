// SPDX-License-Identifier: LGPL-2.1-or-later
// copyright-holders:Angelo Salese, Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/sharp/x1.cpp (memory and I/O map)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x1/x1.h"

#include "common/hash.h"
#include "cores/x1/sub_cpu.h"
#include "cores/x1/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/io/z80sio/z80sio.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ym2151/ym2151.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/tape/formats/x1_tape/x1_tape.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

constexpr int kCpuHz = 4'000'000;
constexpr int kFdcSlice = 32;
constexpr int kExtended = 0x20; // PC5 falling edge switches the I/O decoder
constexpr int kTapeOut = 1;
constexpr int kRamSelected = 0x10;
constexpr std::size_t kBankSize = 0x8000;
constexpr int kReplyEmpty = 0x20;
constexpr int kTapeIn = 2;
constexpr int kFmGain = 128;
enum Port {
  kFmAddress = 0x700, // the FM board, CZ-8BS1
  kFmData,
  kFmCtc = 0x704,
  kBank = 0xB00,
  kRomHigh = 0xE00,
  kRomMiddle,
  kRomLow,
  kCartridge,
  kCommand = 0xFF8,
  kTrack,
  kSector,
  kData,
  kDrive,
  kSub = 0x1900,
  kPpi = 0x1A00,
  kPsg = 0x1B00,
  kPsgAddress = 0x1C00,
  kIpl = 0x1D00,
  kRam = 0x1E00,
  kDma = 0x1F80,
  kSio = 0x1F90,
  kCtc = 0x1FA0,
  kSwitches = 0x1FF0
};

class X1;

struct Link {
  X1* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// Sharp X1 and X1 turbo. Every Z80 T-state advances the common 4 MHz clock.
// The disk controller catches up at register accesses and in short slices.
// Video is sampled at the beginning of each raster line.
class X1 final : public Core,
                 private MemoryDomains,
                 private MediaBay,
                 private OnScreenKeyboard,
                 private DriveLight,
                 private DriveActivity,
                 private DiskInfo,
                 private TapeDeckStatus,
                 private Debuggable,
                 private Disassembler,
                 private Tracer,
                 private ExecHooks {
  friend struct Link;
  friend class devices::Ppi8255<X1>;

public:
  explicit X1(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model")), turbo_(model_ != "x1"), video_(params, turbo_),
        keyboard_(controller_), deck_(tape_link_, kCpuHz / 3'500'000.0) {
    const auto data = params.firmware ? params.firmware("x1." + model_) : std::nullopt;
    if (!data || data->size() != (turbo_ ? 32768u : 4096u)) {
      throw std::runtime_error("The selected Sharp X1 needs its IPL ROM.");
    }
    std::copy(data->begin(), data->end(), rom_.begin());
    if (turbo_) {
      // MAME x1turbo_mem_r maps BMNO zero onto the main 64 KiB.
      expansion_.resize(15 * kBankSize);
    }
    fdc_.drives = {&floppy_drives_[0], &floppy_drives_[1], nullptr, nullptr};
    fdc_.ready_tied = true;
    fdc_.paced_reads = true;
    fdc_.configure_timing(kCpuHz);
    psg_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kCpuHz / 2, kCpuHz);
    psg_.port_a_input = [this] { return joystick(0); };
    psg_.port_b_input = [this] { return joystick(1); };
    accelerate_ = params.sync_settings.get_bool("accelerate");
    ctc_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t cycle) {
          if (channel == 0) {
            static_cast<X1*>(context)->ctc_.pulse_trigger(3, cycle);
          }
        },
        this);
    fm_board_ = params.sync_settings.get_bool("fm_board");
    fm_.set_gain(kFmGain);
    fm_ctc_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t cycle) {
          if (channel == 0) {
            static_cast<X1*>(context)->fm_ctc_.pulse_trigger(3, cycle);
          }
        },
        this);
    bus_.machine_ = this;
    tape_link_.machine_ = this;
    synth_.set_rates(kCpuHz, kAudioSampleRate);
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    reset(true);
    put_settings(params.settings);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {"x1"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> keys;
    if (keyboard_.caps_led()) {
      keys.emplace_back("Key CAPS");
    }
    if (keyboard_.kana_led()) {
      keys.emplace_back("Key KANA");
    }
    return keys;
  }
  Rational refresh_rate() const override { return {60, 1}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override { return video_.view(); }
  void put_settings(const SettingsValues& settings) override {
    video_.set_dual_scan(settings.get_string("monitor") != "standard");
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_button_);
    const bool restart = input.pressed(reset_button_);
    if ((power && !power_held_) || (restart && !reset_held_)) {
      reset(power);
    }
    power_held_ = power;
    reset_held_ = restart;
    keyboard_.sample(input);
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && tape_held_[index] == 0) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;
    const auto start = now();
    start_ = start;
    const int lines = video_.begin_frame();
    // Share the fractional CPU clock across fields even when SCRN changes.
    fraction_ += kCpuHz;
    const int frame_cycles = fraction_ / 60;
    fraction_ %= 60;
    for (int line = 0; line < lines; ++line) {
      video_.draw_line(line, flags.render_video, counters_.frame);
      const int cycles = (line + 1) * frame_cycles / lines - line * frame_cycles / lines;
      for (int cycle = 0; cycle < cycles; ++cycle) {
        dot_ = cycle * 1024 / cycles;
        if (now() >= next_ctc_) {
          ctc_.run_to(now());
          next_ctc_ = ctc_.next_event();
          timer_irq_ = ctc_.interrupt_request();
        }
        if (fm_board_ && now() >= next_fm_ctc_) {
          fm_ctc_.run_to(now());
          next_fm_ctc_ = fm_ctc_.next_event();
          fm_irq_ = fm_ctc_.interrupt_request();
        }
        cpu_.FlagI = keyboard_.interrupt() || timer_irq_ || (fm_irq_ && ctc_.ieo(true)) || dma_.interrupt();
        if (reset_held_ || (turbo_ && dma_cycle())) {
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
        if (++fdc_pending_ >= kFdcSlice) {
          flush_fdc();
        }
      }
    }
    keyboard_.transport(deck_, now());
    if (deck_.playing()) {
      deck_.ear_bit(now());
    }
    video_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(now() - start);
    psg_.end_frame(synth_, static_cast<int>(cycles));
    if (fm_board_) {
      fm_.run_to(now(), synth_, start_);
    }
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, cycles};
  }

private:
  std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      std::ranges::fill(expansion_, std::uint8_t{0});
    }
    video_.reset(power);
    cpu_.ResetLine();
    keyboard_.reset();
    deck_.stop(false);
    ctc_.reset();
    sio_.reset();
    dma_.reset();
    timer_irq_ = false;
    next_ctc_ = now();
    if (fm_board_) {
      fm_.run_to(now(), synth_, start_);
      fm_.reset();
      fm_ctc_.reset();
      fm_irq_ = false;
      next_fm_ctc_ = now();
    }
    last_fetch_ = 0;
    dma_wait_ = 0;
    ppi_.reset();
    psg_.reset();
    fdc_.reset();
    fdc_pending_ = 0;
    cartridge_address_.fill(0);
    bank_ = kRamSelected;
    rom_enabled_ = true;
    extended_ = false;
    port_c_ = 0;
    motor_delay_.fill(0);
    select_drive(0);
  }

  bool dma_cycle() {
    if (dma_wait_ > 0) {
      --dma_wait_;
      return true;
    }
    // MAME fdc_drq_w inverts the MB8877 pin before it reaches RDY.
    if (!dma_.ready(!fdc_.data_request())) {
      return false;
    }
    const auto value = dma_.source_io() ? in(dma_.source()) : peek_bus(dma_.source());
    if (dma_.transfers()) {
      if (dma_.destination_io()) {
        out(dma_.destination(), value);
      } else {
        write(dma_.destination(), value);
      }
    }
    dma_wait_ = dma_.complete(value) - 1;
    return true;
  }

  void accelerate_load(std::uint16_t address) {
    if (!accelerate_ || !deck_.playing() || (bank_ & kRamSelected) == 0) {
      return;
    }
    // CZ-800C IPL 0630/0638 wait for a falling/rising edge. Each failed
    // iteration takes 41 T-states. Leave the last pass to the Z80.
    // CZ-8CB01 copies the same pair of loops to 0D5C. Check the bytes
    // before accelerating a RAM loader, since games may replace it.
    constexpr std::array<std::uint8_t, 8> kLoop{0xED, 0x78, 0x2F, 0x0F, 0xD8, 0x0F, 0x30, 0xF8};
    if ((rom_enabled_ && turbo_) || (!rom_enabled_ && !std::equal(kLoop.begin(), kLoop.end(), ram_.begin() + 0xD5C))) {
      return;
    }
    const int falling = rom_enabled_ ? 0x630 : 0xD5C;
    const int rising = falling + 8;
    constexpr int kDelay = 0x643;
    if (address == falling || address == rising) {
      const auto cycles = deck_.cycles_to_next_edge(now());
      if (cycles > 82 && deck_.ear_level() == (address == falling)) {
        deck_.advance(now(), (cycles / 41 - 1) * 41);
      }
    } else if (rom_enabled_ && address == kDelay && cpu_.Regs[Cpu::A] == 35) {
      // DEC A / JP NZ at 0643 delays the second sample by 35 * 14 clocks.
      deck_.advance(now(), 34 * 14);
      cpu_.Regs[Cpu::A] = 1;
    }
  }

  std::uint8_t joystick(int player) {
    polled_ = true;
    return keyboard_.joystick(player);
  }

  // The turbo's banks lie at 0000-7FFF. Above is the machine's own RAM in every bank: the IPL's interrupt routine, in
  // F8xx, switches banks around itself and its stack.
  int bank_at(std::uint16_t address) const {
    return (bank_ & kRamSelected) == 0 && address < kBankSize ? bank_ & 15 : 0;
  }

  // MAME mem_w always writes through the IPL overlay.
  std::uint8_t peek_bus(std::uint16_t address) const {
    if (rom_enabled_ && (bank_ & kRamSelected) != 0 && address < (turbo_ ? 0x8000 : 0x1000)) {
      return rom_[address];
    }
    const int page = bank_at(address);
    return page == 0 ? ram_[address] : expansion_[(page - 1) * kBankSize + address];
  }

  void write(std::uint16_t address, std::uint8_t value) {
    const int page = bank_at(address);
    if (page == 0) {
      ram_[address] = value;
    } else {
      expansion_[(page - 1) * kBankSize + address] = value;
    }
  }

  void select_drive(int value) {
    flush_fdc();
    const int drive = value & 3;
    fdc_.set_system(drive, (value >> 4) & 1, true);
    for (int i = 0; i < 2; ++i) {
      // fdc_w in MAME holds the motor for 1.2 seconds after MOTOR drops.
      if (i == drive && (value & 0x80) != 0) {
        motor_delay_[i] = -1;
      } else if (motor_delay_[i] < 0) {
        motor_delay_[i] = kCpuHz * 12 / 10;
      }
      floppy_drives_[i].motor_on = motor_delay_[i] != 0;
    }
  }

  void flush_fdc() {
    if (fdc_pending_ <= 0) {
      return;
    }
    const int cycles = fdc_pending_;
    fdc_pending_ = 0;
    fdc_.clock(cycles);
    for (int i = 0; i < 2; ++i) {
      if (motor_delay_[i] > 0) {
        motor_delay_[i] = std::max(0, motor_delay_[i] - cycles);
        floppy_drives_[i].motor_on = motor_delay_[i] != 0;
      }
    }
  }

  int ppi_port_a_input() const { return 0xFF; }
  void ppi_port_a_output(int) {} // no printer attached
  int ppi_port_b_input() {
    return video_.status() | (rom_enabled_ ? 0 : kRamSelected) | (keyboard_.empty() ? kReplyEmpty : 0) |
           (deck_.playing() && deck_.ear_bit(now()) ? kTapeIn : 0) | (keyboard_.tape_test() ? 1 : 0);
  }
  int ppi_port_c_pins() const { return port_c_; }
  void ppi_port_c_output(int value, bool lower, bool upper) {
    if (upper && (port_c_ & kExtended) != 0 && (value & kExtended) == 0) {
      extended_ = true;
    }
    if (lower && deck_.recording()) {
      deck_.record_level((value & kTapeOut) != 0, now());
    }
    if (upper) {
      video_.set_width((value & 0x40) != 0); // PC6 divides the dot clock by two
    }
    port_c_ = value;
  }

  std::uint8_t in(int port) {
    extended_ = false; // even a read outside GRAM clears the simultaneous write mode
    if (port >= kCommand && port <= kData) {
      flush_fdc();
    }
    if ((port & 0xFFF4) == kCtc) {
      return ctc_.read(port & 3, now());
    }
    if (fm_board_ && (port & 0xFFF8) == kFmAddress) {
      if (port >= kFmCtc) {
        return fm_ctc_.read(port & 3, now());
      }
      fm_.run_to(now(), synth_, start_);
      return port == kFmData ? fm_.status() : std::uint8_t{0xFF};
    }
    if (turbo_ && (port & 0xFFF0) == kDma) {
      return dma_.read();
    }
    if (turbo_ && (port & 0xFFFC) == kSio) {
      return sio_.read((port >> 1) & 1, (port & 1) != 0);
    }
    switch (port) {
    case kCartridge: {
      // MAME rom_r and the IPL at 015D use a big-endian 24-bit address latch.
      const auto* cart = cartridges_.current_entry();
      const auto offset = static_cast<std::size_t>((cartridge_address_[0] << 16) | (cartridge_address_[1] << 8) |
                                                   cartridge_address_[2]);
      return cart && offset < cart->value.size() ? cart->value[offset] : 0;
    }
    case kCommand:
      return fdc_.read_status();
    case kTrack:
      return fdc_.read_track();
    case kSector:
      return fdc_.read_sector();
    case kData:
      return fdc_.read_data();
    case kSwitches:
      return turbo_ ? 0xF1 : 0xFF; // boot from 2D, non-interlaced
    case kBank:
      return turbo_ ? static_cast<std::uint8_t>(bank_) : 0xFF;
    }
    switch (port & 0xFF00) {
    case kSub:
      polled_ = true;
      return keyboard_.read();
    case kPpi:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case kPsg:
      return static_cast<std::uint8_t>(psg_.read());
    default:
      return video_.read(port, dot_);
    }
  }

  void out(int port, std::uint8_t value) {
    if (extended_) {
      video_.write(port, value, dot_, true);
      return;
    }
    if (port >= kCommand && port <= kData) {
      flush_fdc();
    }
    if ((port & 0xFFF4) == kCtc) {
      ctc_.write(port & 3, value, now());
      next_ctc_ = now();
      return;
    }
    if (fm_board_ && (port & 0xFFF8) == kFmAddress) {
      if (port >= kFmCtc) {
        fm_ctc_.write(port & 3, value, now());
        next_fm_ctc_ = now();
        return;
      }
      fm_.run_to(now(), synth_, start_);
      if (port == kFmAddress) {
        fm_.write_address(value);
      } else if (port == kFmData) {
        fm_.write_data(value);
      }
      return;
    }
    if (turbo_ && (port & 0xFFF0) == kDma) {
      dma_.write(value);
      return;
    }
    if (turbo_ && (port & 0xFFFC) == kSio) {
      sio_.write((port >> 1) & 1, (port & 1) != 0, value);
      return;
    }
    switch (port) {
    case kRomHigh:
    case kRomMiddle:
    case kRomLow:
      cartridge_address_[port - kRomHigh] = value;
      return;
    case kCommand:
      // The IPL at 0254 reads the old data register before it polls DRQ: with paced reads the first byte
      // arrives a byte time after the data mark, as on the MB8877, so that read finds the old value.
      fdc_.write_command(value);
      return;
    case kTrack:
      fdc_.write_track(value);
      return;
    case kSector:
      fdc_.write_sector(value);
      return;
    case kData:
      fdc_.write_data(value);
      return;
    case kDrive:
      select_drive(value);
      return;
    case kBank:
      if (turbo_) {
        bank_ = value & 0x3F;
      }
      return;
    }
    switch (port & 0xFF00) {
    case kSub:
      keyboard_.write(value, deck_);
      break;
    case kPpi:
      ppi_.write(port & 3, value);
      break;
    case kPsg:
      psg_.update(synth_, static_cast<int>(now() - start_));
      psg_.write(value);
      break;
    case kPsgAddress:
      psg_.select_register(value & 15);
      break;
    case kIpl:
    case kRam:
      rom_enabled_ = (port & 0xFF00) == kIpl;
      break;
    default:
      video_.write(port, value, dot_, false);
      break;
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("x1", 3, [&] {
      archive.sync_array("ram", std::span(ram_));
      if (turbo_) {
        if (archive.is_reading() && archive.section_version() < 3) { // when a bank was all 64K
          std::vector<std::uint8_t> old(15 * ram_.size());
          archive.sync_array("expansion", std::span(old));
          for (std::size_t page = 0; page < 15; ++page) {
            std::copy_n(old.begin() + static_cast<std::ptrdiff_t>(page * ram_.size()), kBankSize,
                        expansion_.begin() + static_cast<std::ptrdiff_t>(page * kBankSize));
          }
        } else {
          archive.sync_array("expansion", std::span(expansion_));
        }
      }
      archive.sync_array("tape_held", std::span(tape_held_));
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("fraction", fraction_);
      archive.sync("port_c", port_c_);
      archive.sync("rom_enabled", rom_enabled_);
      archive.sync("bank", bank_);
      archive.sync("extended", extended_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      psg_.sync_state(archive);
      dma_.sync_state(archive);
      ctc_.sync_state(archive);
      sio_.sync_state(archive);
      archive.sync("next_ctc", next_ctc_);
      archive.sync("timer_irq", timer_irq_);
      if (fm_board_) {
        fm_.sync_state(archive);
        fm_ctc_.sync_state(archive);
        archive.sync("next_fm_ctc", next_fm_ctc_);
        archive.sync("fm_irq", fm_irq_);
      }
      archive.sync("last_fetch", last_fetch_);
      archive.sync("dma_wait", dma_wait_);
      ppi_.sync_state(archive);
      synth_.sync_state(archive);
      archive.sync_array("cartridge_address", std::span(cartridge_address_));
      cartridges_.sync_state(archive, "x1/cartridge");
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "x1/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
      archive.sync_array("motor_delay", std::span(motor_delay_));
      archive.sync("fdc_pending", fdc_pending_);
      if (archive.section_version() < 2) {
        std::int64_t ready_at = 0; // version 1 held DRQ back after a read command; paced reads replaced it
        archive.sync("ready_at", ready_at);
      }
      fdc_.sync_state(archive);
      for (auto& drive : floppy_drives_) {
        drive.sync_state(archive);
      }
      for (std::size_t d = 0; d < disks_.size(); ++d) {
        disks_[d].sync_state(archive, "x1/disk" + std::to_string(d));
        if (archive.is_reading() && disks_[d].current() != in_drive_[d]) {
          load_drive(static_cast<int>(d));
        }
      }
      for (auto& queue : disks_) {
        for (auto& entry : queue.entries()) {
          entry.value->sync_writes(archive);
        }
      }
    });
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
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

  struct TapeLink final : devices::TapeHost {
    X1* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    switch (button) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kRomSlot = 3;
  static constexpr std::size_t kTapeSlot = 0;
  [[nodiscard]] int disk_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (slot == disk_slot_[static_cast<std::size_t>(d)]) {
        return d;
      }
    }
    return -1;
  }
  void load_drive(int drive) {
    const auto d = static_cast<std::size_t>(drive);
    report_disk_[d] = nullptr;
    in_drive_[d] = disks_[d].current();
    const auto* entry = disks_[d].current_entry();
    floppy_drives_[d].disk = entry != nullptr ? entry->value : nullptr;
  }
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == kRomSlot) {
      if (image.empty() || image.size() > 0x1000000) {
        throw std::runtime_error("An X1 cartridge must fit in the 24-bit ROM address space.");
      }
      const auto index = cartridges_.add(std::move(name), hash, std::move(image));
      if (!cartridges_.current()) {
        cartridges_.set_current(index);
      }
      return index;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      auto flux = devices::is_hfe(image)          ? devices::flux_from_hfe(image)
                  : devices::is_flux_image(image) ? devices::load_disk_image(image)
                  : devices::is_d88(image)        ? devices::flux_from_d88(image)
                                                  : devices::flux_from_2d(image);
      auto disk = std::make_shared<devices::FluxDisk>(std::move(flux));
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("No such media slot");
    }
    auto blocks = devices::read_x1_tape(image, name);
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kRomSlot) {
      cartridges_.set_current(index);
      return;
    }
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      disks_[static_cast<std::size_t>(drive)].set_current(index);
      load_drive(drive);
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kRomSlot) {
      cartridges_.remove(index);
      return;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      in_drive_[static_cast<std::size_t>(drive)] = queue.current();
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == kRomSlot) {
      return cartridges_.names();
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].names();
    }
    return tapes_.names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == kRomSlot) {
      return cartridges_.current();
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].current();
    }
    return tapes_.current();
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return false;
    }
    auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      const auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (index >= queue.entries().size()) {
        return std::nullopt;
      }
      const auto& entry = queue.entries()[index];
      if (!entry.value || !entry.value->has_writes()) {
        return std::nullopt;
      }
      return devices::write_disk_image(*entry.value, entry.name, "d88");
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  [[nodiscard]] bool floppy_active() const {
    return fdc_.active() || floppy_drives_[0].motor_on || floppy_drives_[1].motor_on;
  }
  bool light_on() const override { return deck_.playing() || deck_.recording() || floppy_active(); }
  std::string light_label() const override { return floppy_active() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the 5.25" minifloppy drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (const auto& drive : floppy_drives_) {
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = drive.motor_on;
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.step_ms = 6;
      out.push_back(activity);
    }
    return out;
  }

  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = floppy_drives_[static_cast<std::size_t>(drive & 1)];
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = floppy_drives_[d].disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  struct Bus final : MemoryDomain {
    X1* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  std::string model_;
  bool turbo_;
  x1::Video video_;
  Cpu cpu_{Link{this}};
  devices::Ppi8255<X1> ppi_{*this};
  devices::Ay3891x psg_;
  devices::Z80Ctc ctc_;
  devices::Z80Sio sio_;
  devices::Z80Dma dma_;
  std::int64_t next_ctc_ = 0;
  bool fm_board_ = false, fm_irq_ = false;
  devices::Ym2151 fm_;
  devices::Z80Ctc fm_ctc_;
  std::int64_t next_fm_ctc_ = 0;
  int dma_wait_ = 0;
  bool timer_irq_ = false, accelerate_ = true;
  std::uint8_t last_fetch_ = 0;
  devices::StereoSynth synth_;
  ControllerDefinition controller_{"Sharp X1"};
  x1::SubCpu keyboard_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, 65536> ram_{};
  std::vector<std::uint8_t> expansion_;
  std::array<std::uint8_t, 32768> rom_{};
  bool rom_enabled_ = true, extended_ = false, polled_ = false;
  int fraction_ = 0, port_c_ = 0, dot_ = 0, bank_ = 0;
  std::int64_t start_ = 0;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> cartridges_;
  std::array<std::uint8_t, 3> cartridge_address_{};
  std::vector<MediaSlot> slots_{{"tape", "Cassette", {"tap", "cas", "wav", "csw"}},
                                {"drive_0", "Drive 0", devices::with_flux_extensions({"2d", "d88"})},
                                {"drive_1", "Drive 1", devices::with_flux_extensions({"2d", "d88"})},
                                {"rom", "ROM cartridge", {"bin", "rom"}}};
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  devices::Wd1793 fdc_;
  std::array<devices::FloppyDrive, 2> floppy_drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                                     devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::array<std::size_t, 2> disk_slot_{1, 2};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  std::array<int, 2> motor_delay_{};
  int fdc_pending_ = 0;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"VRAM", video_.text_};
  ByteSpanDomain gram_domain_{"GRAM", video_.gram_};
  ByteSpanDomain pcg_domain_{"PCG", video_.pcg_};
  ByteSpanDomain monitor_domain_{"IPL", rom_, false};
  std::array<MemoryDomain*, 6> domains_{&ram_domain_,     &bus_,         &video_domain_,
                                        &monitor_domain_, &gram_domain_, &pcg_domain_};
};

void Link::OnExecFetch(std::uint16_t address) {
  if ((address >= 0x630 && address <= 0x643) || address == 0xD5C || address == 0xD64) {
    machine_->accelerate_load(address);
  }
}

std::uint8_t Link::FetchDB() {
  if (machine_->dma_.interrupt()) {
    return machine_->dma_.acknowledge();
  }
  if (machine_->timer_irq_) {
    machine_->timer_irq_ = false;
    return machine_->ctc_.acknowledge();
  }
  if (machine_->fm_irq_) {
    machine_->fm_irq_ = false;
    return machine_->fm_ctc_.acknowledge();
  }
  return machine_->keyboard_.acknowledge();
}
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const auto value = machine_->peek_bus(address);
  if (machine_->last_fetch_ == 0xED && value == 0x4D) { // RETI releases the daisy chain
    const bool served = machine_->ctc_.ieo(true);       // what interrupted hangs behind the turbo's own timers
    machine_->ctc_.reti();
    machine_->next_ctc_ = machine_->now();
    if (served && machine_->fm_board_) {
      machine_->fm_ctc_.reti();
      machine_->next_fm_ctc_ = machine_->now();
    }
  }
  machine_->last_fetch_ = value;
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->peek_bus(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->out(port, value);
}

class X1Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Sharp ");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"x1",
                                "X1",
                                "Sharp X1",
                                "X1",
                                "Vitrine contributors",
                                "Sharp X1 (CZ-800C, X1C, X1D, X1Cs, X1Ck, X1F and X1G) and X1 turbo models 40 and 10.",
                                "Sharp", 1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Motorola 6845 CRTC", "General Instrument AY-3-8910", "64K",
         "cassette, disk (Fujitsu MB8877A, a WD1793)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the Sharp X1 and its IPL.", "x1",
                      {{"x1", "X1 (CZ-800C)"},
                       {"x1turbo40", "X1 turbo model 40 (CZ-862C)"},
                       {"x1turbo", "X1 turbo model 10 (CZ-850C)"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "Skip cassette polling delays in the X1 IPL and Hu-BASIC.", true);
      schema.add_bool("fm_board", "FM sound board (CZ-8BS1)",
                      "Sharp's board with a YM2151, in stereo, and timers of its own. Many games from 1986 on play "
                      "their music on it when it is there.",
                      false);
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("monitor", "Monitor",
                      "The display: the X1 turbo's dual-scan one (15 and 24 kHz), or a 15 kHz monitor or TV, which "
                      "shows nothing of the turbo's 24 kHz high-resolution modes.",
                      "dual", {{"dual", "Dual-scan display"}, {"standard", "15 kHz monitor"}});
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"x1.ank",
         "Sharp X1 turbo 8 by 16 font",
         false,
         {{"0d4e072cd6195a24a1a9b68f1d37500caa60e599", 8192, "x1_ank.fnt"}}},
        {"x1.font", "Sharp X1 font ROM", false, {{"1c1a0d8c9f4c446ccd7470516b215ddca5052fb2", 2048, "x1_fnt0808.x1"}}},
        {"x1.x1", "Sharp X1 IPL", false, {{"c4db9a6e99873808c8022afd1c50fef556a8b44d", 4096, "x1_ipl.x1"}}},
        {"x1.turbo_font",
         "Sharp X1 turbo 8 by 8 font",
         false,
         {{"06c0995adc7a6609d4272417fe3570ca43bd0454", 2048, "x1turbo40_fnt0808_turbo.x1"}}},
        {"x1.x1turbo40",
         "Sharp X1 turbo model 40 IPL",
         false,
         {{"646cc3fb5d2d24ff4caa5167b0892a4196e9f843", 32768, "x1turbo40_ipl.bin"}}},
        {"x1.kanji1",
         "Sharp X1 kanji1 ROM",
         false,
         {{"dad7ada1b70c45f1e9db11db273ef7b385ef4f17", 32768, "x1turbo40_kanji1.rom"}}},
        {"x1.kanji2",
         "Sharp X1 kanji2 ROM",
         false,
         {{"103bbe459dc8da27a9400aa45b385255c18fcc75", 32768, "x1turbo40_kanji2.rom"}}},
        {"x1.kanji3",
         "Sharp X1 kanji3 ROM",
         false,
         {{"273f3329c70b332f6a49a3a95e906bbfe3e9f0a1", 32768, "x1turbo40_kanji3.rom"}}},
        {"x1.kanji4",
         "Sharp X1 kanji4 ROM",
         false,
         {{"d3fd24892bb1948c4697dedf5ff065ff3eaf7562", 32768, "x1turbo40_kanji4.rom"}}},
        {"x1.x1turbo",
         "Sharp X1 turbo model 10 IPL",
         false,
         {{"44620f57a25f0bcac2b57ca2b0f1ebad3bf305d3", 32768, "x1turbo_ipl.x1t"}}},
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<X1>(params); }
  std::map<std::string, std::string> default_bindings() const override { return x1::SubCpu::bindings(); }
};
} // namespace

const emu::CoreFactory& x1_factory() {
  static const X1Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
