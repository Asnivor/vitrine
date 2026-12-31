// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include "cores/psx/cdrom.h"
#include "cores/psx/dma.h"
#include "cores/psx/mdec.h"
#include "cores/psx/program.h"
#include "cores/psx/serial.h"
#include "cores/shared/cpu_debug.h"
#include "devices/cpu/psx_gte/psx_gte.h"
#include "devices/cpu/r3000/r3000.h"
#include "devices/cpu/r3000/r3000_recompiler.h"
#include "devices/sound/psx_spu/psx_spu.h"
#include "devices/video/psx_gpu/psx_gpu.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::psx {

// PlayStation motherboard. CPU clocks are the time base. GPU clocks retain
// their fractional phase between CPU bursts. RAM, scratchpad and ROM are
// stored in native words with explicit little-endian byte lanes on the bus.
class Board {
public:
  void sync_state(emu::StateArchive& archive);
  static constexpr unsigned kClock = 33'868'800;
  static constexpr unsigned kRomBytes = 512 * 1024;
  explicit Board(std::span<const std::byte> rom, bool pal = false, bool early = false);
  Board(std::span<const std::byte> rom, const Model& model, Modchip chip = Modchip::None)
      : Board(rom, model.pal(), model.early_gpu) {
    drive_.configure(model, chip);
  }
  void step();
  unsigned run_field();
  void program(const Program* program, bool restored);
  // Programs are translated into the host's instructions. The machine does the same with it and without.
  void use_recompiler(bool on);

  // For the recompiler: the clock from which on an instruction needs step() first, 0 if that is due.
  std::uint64_t limit() const {
    const bool pending = (cpu_.control(devices::R3000::kCause) & 0x400) != 0;
    if (queued_ports_ != 0 || fields_ != field_ || irq_.pending() != pending) {
      return 0;
    }
    if (!active_dma_) {
      return wake_;
    }
    return dma_.cd_burst(drive_.request()) ? 0 : std::min(wake_, dma_ready_);
  }
  std::uint64_t memory_free() const { return queued_ == 0 && !active_dma_ ? available_ : ~std::uint64_t{0}; }
  devices::R3000Memory memory() { return {.ram = ram_.data(), .mask = 0x1fffff, .scratchpad = scratch_.data()}; }
  static bool has_code(unsigned address) {
    const unsigned physical = address & 0x1fffffff;
    return physical < 0x800000 || physical - 0x1fc00000 < kRomBytes;
  }
  std::uint32_t fetch(unsigned address, bool burst, std::uint64_t& clock);
  static bool fetch_error(unsigned address) {
    // The instruction port cannot reach scratchpad, IRQ or MDEC. The DMA
    // register file and SPU registers are executable (cpu/code-in-io).
    constexpr unsigned kScratchpad = 0x1f800000, kInterrupts = 0x1f801070, kDecoder = 0x1f801820;
    const unsigned physical = address & 0x1fffffff;
    return physical - kScratchpad < 0x1000 || physical - kInterrupts < 8 || physical - kDecoder < 8;
  }
  std::uint32_t read(unsigned address, unsigned width, std::uint64_t& clock);
  void write(unsigned address, unsigned value, unsigned mask, std::uint64_t& clock);
  bool dma_request(unsigned index, bool output) const;
  bool gpu_fifo_space() const { return gpu_.fifo_space(); }
  unsigned dma_cycles(unsigned index, bool first) const;
  unsigned dma_limit() const { return 0x800000; }
  std::uint32_t dma_load(unsigned address) const;
  void dma_store(unsigned address, unsigned value);
  void dma_send(unsigned index, unsigned value);
  unsigned dma_receive(unsigned index);
  unsigned mdec_destination(unsigned address) const { return mdec_.destination(address); }
  const devices::R3000& cpu() const { return cpu_; }
  devices::R3000& cpu() { return cpu_; }
  void attach(CpuDebug& debug) { debug_ = &debug; }
  void attach(Ports& ports) {
    pads_.attach(ports);
    ports_ = &ports;
  }
  unsigned peek(unsigned address) const;
  void poke(unsigned address, std::uint8_t value);
  devices::PsxGpu& gpu() { return gpu_; }
  devices::PsxSpu& spu() { return spu_; }
  Cdrom& drive() { return drive_; }
  std::span<const std::int16_t> audio() const { return {audio_.data(), samples_}; }
  unsigned post() const { return post_; }
  unsigned line() const { return line_; }
  const std::uint32_t* picture() const { return picture_.data(); }
  int width() const { return width_; }
  int height() const { return height_; }
  // The width that the console draws in, over all lines: the picture without the black strips at its sides.
  emu::VideoView::Area drawn() const;
  // As much of the picture as a television's frame left in sight: that width, and the same share of the height. It is
  // never less than nine tenths, and all of it where a game draws that wide.
  emu::VideoView::Area in_sight() const;

private:
  struct Store {
    unsigned address = 0, value = 0, mask = 0;
  };

  // Moves the bus on to that clock: the DMA and the CPU's queued writes. The other devices follow when they have
  // something to do (wake_) or something looks at them (settle).
  void advance(std::uint64_t clock);
  void settle();
  // The GPU alone, which has a clock of its own so that a drawing list needn't bring everything along.
  void decode();
  void draw();
  // The CPU clocks until the GPU has drawn for that many video clocks; the most there are if it isn't drawing.
  unsigned drawing_clocks(std::uint64_t drawing) const;
  unsigned transfer();             // a step of the DMA, in clocks; 0 when it has to wait (until dma_ready_)
  // Something may have changed what any of the devices does next.
  void touched() { wake_ = dma_ready_ = clock_; }
  // The most CPU clocks for which no device can raise an interrupt, end a line or finish a sample.
  unsigned quiet() const;
  void video(unsigned cycles);
  void scan_line();
  // The CPU clocks until so many video clocks have passed.
  unsigned cpu_clocks(unsigned video_clocks) const;
  void sound(unsigned clocks);
  void drain(std::uint64_t& clock);
  bool needs_bus() const;
  unsigned io_read(unsigned address);
  void commit(const Store& store);
  unsigned wait(unsigned address, unsigned width) const;

  devices::R3000 cpu_;
  CpuDebug* debug_ = nullptr;
  const Program* program_ = nullptr;
  bool pending_program_ = false;
  devices::PsxGte gte_;
  devices::PsxGpu gpu_;
  devices::PsxSpu spu_;
  Cdrom drive_;
  Mdec mdec_;
  std::array<std::int16_t, 2048> audio_{};
  devices::PsxSpu::Stereo previous_{}, current_{};
  unsigned samples_ = 0, sound_clock_ = 0, output_clock_ = 0;
  std::array<std::uint32_t, 700 * 576> picture_{};
  int width_ = 280, height_ = 240;
  Dma dma_;
  Timers timers_;
  Interrupts irq_;
  Serial pads_, link_{true};
  Ports* ports_ = nullptr;
  std::array<std::uint32_t, 512 * 1024> ram_{};
  std::array<std::uint32_t, kRomBytes / 4> rom_{};
  std::array<std::uint32_t, 256> scratch_{};
  std::array<std::uint32_t, 1024> io_{};
  std::array<Store, 4> queue_{};
  unsigned head_ = 0, queued_ = 0;
  std::uint64_t clock_ = 0, available_ = 0, phase_ = 0;
  std::uint64_t gpu_phase_ = 0, drawn_ = 0; // the GPU's, as phase_ and settled_
  std::uint64_t dma_ready_ = 0;             // a transfer that waits needn't be looked at before
  std::uint64_t decoded_ = 0;             // the MDEC's
  std::uint64_t settled_ = 0, wake_ = 0; // where the devices are, and when they must move on
  unsigned oscillator_ = 0, line_ = 0, horizontal_ = 0, dots_ = 0, fields_ = 0;
  unsigned post_ = 0;
  bool active_dma_ = false;
  unsigned queued_ports_ = 0; // of the queue, what isn't for main memory
  unsigned field_ = ~0u;      // that run_field waits for the end of
  // It belongs to one board: a copy begins without.
  struct Recompiler : std::unique_ptr<devices::R3000Recompiler<Board, devices::PsxGte>> {
    Recompiler() = default;
    Recompiler(const Recompiler&) : unique_ptr() {}
    Recompiler& operator=(const Recompiler&) = delete;
    using unique_ptr::operator=;
  };
  Recompiler recompiler_;
};

} // namespace vitrine::cores::psx
