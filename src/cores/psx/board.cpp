// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/board.h"
#include "common/least.h"
#include "cores/psx/ports.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace vitrine::cores::psx {
namespace {

constexpr unsigned kPhysical = 0x1fffffff, kRamMask = 0x1fffff;
constexpr unsigned kScratch = 0x1f800000, kIo = 0x1f801000, kBios = 0x1fc00000;
constexpr unsigned kStatus = 0x70, kMask = 0x74, kDma = 0x80, kTimers = 0x100;
constexpr unsigned kCd = 0x800, kGp0 = 0x810, kGp1 = 0x814, kMdecStatus = 0x824;
constexpr unsigned kSpu = 0xc00;
constexpr unsigned kPost = 0x1f802041;

constexpr unsigned kSampleClocks = 768; // of the CPU to one sample at 44100 Hz

} // namespace

Board::Board(std::span<const std::byte> rom, bool pal, bool early)
    : gpu_(early), oscillator_(pal ? 53'203'425 : 53'693'175) {
  std::memcpy(rom_.data(), rom.data(), std::min(rom.size(), sizeof(rom_)));
  if constexpr (std::endian::native == std::endian::big) {
    for (auto& word : rom_) {
      word = (word >> 24) | ((word >> 8) & 0xff00) | ((word << 8) & 0xff0000) | (word << 24);
    }
  }
  for (unsigned i = 2; i < 8; ++i) {
    io_[i] = 0xff; // Slowest DEV timings until the ROM initialises the bus.
  }
  picture_.fill(0xff000000);
}

emu::VideoView::Area Board::drawn() const {
  constexpr int kAperture = 2800, kLeast = 2520; // the GPU's clocks
  const int left = std::clamp(static_cast<int>(gpu_.horizontal() & 4095) - 488, 0, kAperture);
  const int right = std::clamp(static_cast<int>(gpu_.horizontal() >> 12) - 488, left, kAperture);
  const int across = std::max(right - left, kLeast);
  const int start = std::clamp(left + (right - left - across) / 2, 0, kAperture - across);
  const int from = start * width_ / kAperture;
  // to the end of the last dot
  return {from, 0, ((start + across) * width_ + kAperture - 1) / kAperture - from, height_};
}

emu::VideoView::Area Board::in_sight() const {
  emu::VideoView::Area area = drawn();
  const bool pal = (gpu_.mode() & 8) != 0;
  const int lines = pal ? 288 : 240, above = pal ? 20 : 16;
  const int first = std::clamp(static_cast<int>(gpu_.vertical() & 1023) - above, 0, lines);
  const int last = std::clamp(static_cast<int>(gpu_.vertical() >> 10) - above, first, lines);
  const int down = lines * area.w / std::max(width_, 1);
  const int top = std::clamp(first + (last - first - down) / 2, 0, lines - down);
  const int rows = height_ / lines; // two where both fields are shown
  area.y = top * rows;
  area.h = down * rows;
  return area;
}

void Board::scan_line() {
  const bool pal = (gpu_.mode() & 8) != 0;
  const bool weave = (gpu_.mode() & 0x24) == 0x24;
  const int divisor = static_cast<int>(gpu_.dot_divisor());
  const int width = 2800 / divisor;
  const int height = (pal ? 288 : 240) * (weave ? 2 : 1);
  if (width != width_ || height != height_) {
    picture_.fill(0xff000000);
    width_ = width;
    height_ = height;
  }

  // Retain the previous field's alternate lines. The aperture is fixed
  // in video clocks, with one sample per dot at the current resolution.
  const unsigned top = pal ? 20 : 16;
  const unsigned parity = weave ? fields_ & 1 : 0;
  const unsigned step = weave ? 2 : 1;
  if (line_ < top || line_ >= top + (pal ? 288 : 240)) {
    return;
  }
  const unsigned y = (line_ - top) * step + parity;
  auto* row = picture_.data() + y * static_cast<unsigned>(width);
  std::fill_n(row, width, 0xff000000u);
  const unsigned first = gpu_.vertical() & 1023;
  if (line_ < first || line_ >= (gpu_.vertical() >> 10)) {
    return;
  }
  const int left = (static_cast<int>(gpu_.horizontal() & 4095) - 488) / divisor;
  const int right = (static_cast<int>(gpu_.horizontal() >> 12) - 488) / divisor;
  const int from = std::max(0, left), to = std::min(width, right);
  if (from < to) {
    gpu_.read_line(static_cast<unsigned>(from - left), (line_ - first) * step + parity,
                   {row + from, static_cast<std::size_t>(to - from)});
  }
}

void Board::video(unsigned cycles) {
  const auto mode = gpu_.mode();
  const bool pal = (mode & 8) != 0;
  const unsigned length = pal ? 3406 : 3413;
  const auto divisor = gpu_.dot_divisor();
  const auto start = std::min(gpu_.horizontal() & 4095, length);
  const auto end = std::min(gpu_.horizontal() >> 12, length);
  for (;;) {
    // The video clocks in the CPU clocks left, and of those the ones up to the next edge of the line.
    const auto left = static_cast<unsigned>((phase_ + static_cast<std::uint64_t>(cycles) * oscillator_) / kClock);
    if (left == 0) {
      break;
    }
    const unsigned boundary = horizontal_ < start ? start : horizontal_ < end ? end : length;
    const unsigned span = horizontal_ < boundary ? std::min(left, boundary - horizontal_) : 0;
    const unsigned elapsed = span == left ? cycles : cpu_clocks(span);
    phase_ += static_cast<std::uint64_t>(elapsed) * oscillator_ - static_cast<std::uint64_t>(span) * kClock;
    dots_ += span;
    timers_.advance(elapsed, dots_ / divisor, irq_);
    dots_ %= divisor;
    horizontal_ += span;
    if (ports_) {
      for (unsigned port = 0; port < 2; ++port) {
        const auto& gun = ports_->pads[port];
        if (gun.light && gun.x > 1 && line_ - gun.y < 5) {
          const unsigned beam = gun.x * (oscillator_ / 1000) / 8000;
          if (horizontal_ - span < beam && horizontal_ >= beam) {
            irq_.pulse(Interrupts::kLightpen);
          }
        }
      }
    }
    cycles -= elapsed;
    if (horizontal_ == start) {
      timers_.hblank(false, irq_);
    }
    if (horizontal_ == end) {
      timers_.hblank(true, irq_);
    }
    if (horizontal_ >= length) {
      scan_line();
      horizontal_ = 0;
      ++line_;
      const auto lines = (pal ? 314u : 263u) - ((mode & 32) != 0 ? fields_ & 1 : 0);
      if (line_ >= lines) {
        line_ = 0;
        ++fields_;
      }
      const auto range = gpu_.vertical();
      timers_.vblank(line_ < (range & 1023) || line_ >= (range >> 10), irq_);
      gpu_.scan(line_, fields_);
    }
  }
  phase_ += static_cast<std::uint64_t>(cycles) * oscillator_;
}

void Board::decode() {
  mdec_.advance(static_cast<unsigned>(clock_ - decoded_));
  decoded_ = clock_;
}

void Board::draw() {
  const auto product = gpu_phase_ + (clock_ - drawn_) * oscillator_;
  gpu_.advance(static_cast<unsigned>(product / kClock));
  gpu_phase_ = product % kClock;
  drawn_ = clock_;
  irq_.line(Interrupts::kGpu, gpu_.irq());
}

unsigned Board::cpu_clocks(unsigned video_clocks) const {
  const auto needed = static_cast<std::uint64_t>(video_clocks) * kClock;
  return needed <= phase_ ? 0 : static_cast<unsigned>((needed - phase_ + oscillator_ - 1) / oscillator_);
}

void Board::sound(unsigned clocks) {
  // Five subclocks per CPU tick give integral periods at both 44100 Hz
  // and Vitrine's 48000 Hz. Interpolate the last two completed samples.
  constexpr unsigned kNative = kSampleClocks, kOutput = 3528;
  while (clocks != 0) {
    const auto span = std::min(clocks, kNative - sound_clock_);
    spu_.advance(span);
    drive_.advance(span);
    clocks -= span;
    sound_clock_ += span;
    output_clock_ += span * 5;
    while (output_clock_ >= kOutput) {
      output_clock_ -= kOutput;
      const int position = static_cast<int>(sound_clock_ * 5 - output_clock_);
      for (unsigned side = 0; side < 2; ++side) {
        const int delta = current_[side] - previous_[side];
        if (samples_ < audio_.size()) {
          audio_[samples_++] = static_cast<std::int16_t>(previous_[side] + delta * position / 3840);
        }
      }
    }
    if (sound_clock_ == kNative) {
      sound_clock_ = 0;
      previous_ = current_;
      current_ = spu_.sample(drive_.sample());
    }
  }
  irq_.line(Interrupts::kSpu, spu_.irq());
  irq_.line(Interrupts::kCdrom, drive_.irq());
}

void Board::advance(std::uint64_t clock) {
  if ((!active_dma_ || clock < dma_ready_) && queued_ == 0 && clock_ >= available_ && clock > clock_) {
    clock_ = available_ = clock;
    if (clock_ >= wake_) {
      settle();
    }
    return;
  }
  while (clock_ < clock) {
    if (clock_ >= available_) {
      unsigned cost = 0;
      if (active_dma_ && clock_ >= dma_ready_) {
        cost = transfer();
      }
      if (cost == 0 && queued_ != 0) {
        // Estimate seven clocks for DRAM and one for bus turnaround.
        // dma/chain-looping issues its next load three clocks after SW.
        cost = queue_[head_].address < dma_limit() ? 8 : 1;
        if (queue_[head_].address >= dma_limit()) {
          settle();
        }
        if (queue_[head_].address != kIo + kGp0 || !gpu_.write_blocked()) {
          commit(queue_[head_]);
          queued_ports_ -= queue_[head_].address < dma_limit() ? 0 : 1;
          head_ = (head_ + 1) & 3;
          --queued_;
        }
      }
      available_ = cost == 0 ? clock : clock_ + cost;
    }
    clock_ = std::min(clock, available_);
    if (clock_ >= wake_) {
      settle();
    }
  }
}

unsigned Board::transfer() {
  // A drawing list and a film leave the other devices alone, so only the GPU and the MDEC have to be where the clock is.
  const bool drawing = dma_.draws_or_decodes();
  if (drawing) {
    decode();
    draw();
  } else {
    settle();
  }
  const unsigned cost = dma_.step(*this, clock_, irq_);
  active_dma_ = dma_.active();
  if (!drawing) {
    if (cost == 0 && active_dma_ && dma_.leaves_drive_alone()) {
      // It waits for the sound chip to put away what it has. Nothing has changed, and until then nothing will.
      const auto asks = dma_.sounds() ? clock_ + spu_.until_request() : ~std::uint64_t{0};
      const auto ready = clock_ + std::min(drawing_clocks(gpu_.busy()), mdec_.quiet());
      dma_ready_ = std::min(least(wake_, ready, dma_.next(clock_)), asks);
    } else {
      touched(); // it may have changed any of them
    }
  } else {
    wake_ = std::min(wake_, clock_ + drawing_clocks(gpu_.next_command()));
    // Nothing to do until the GPU has drawn what it has, the MDEC is further, or the time between two nodes is over.
    const auto ready = clock_ + std::min(drawing_clocks(gpu_.busy()), mdec_.quiet());
    dma_ready_ = cost == 0 ? least(wake_, ready, dma_.next(clock_)) : clock_;
  }
  return cost;
}

void Board::settle() {
  if (const auto clocks = static_cast<unsigned>(clock_ - settled_); clocks != 0) {
    decode();
    pads_.advance(clocks, irq_);
    sound(clocks);
    draw();
    video(clocks);
    settled_ = clock_;
  }
  wake_ = clock_ + quiet();
}

unsigned Board::quiet() const {
  const unsigned length = (gpu_.mode() & 8) != 0 ? 3406 : 3413;
  unsigned edge = length;
  for (const unsigned at : {gpu_.horizontal() & 4095, gpu_.horizontal() >> 12}) {
    if (at > horizontal_) {
      edge = std::min(edge, at);
    }
  }
  unsigned clocks = std::min(kSampleClocks - sound_clock_, cpu_clocks(edge > horizontal_ ? edge - horizontal_ : 1));
  clocks = std::min(clocks, drawing_clocks(gpu_.next_command()));
  clocks = std::min(clocks, drive_.quiet());
  clocks = std::min(clocks, spu_.quiet());
  clocks = std::min(clocks, pads_.quiet());
  clocks = std::min(clocks, timers_.quiet());
  if (ports_ && (ports_->pads[0].light || ports_->pads[1].light)) {
    clocks = std::min(clocks, 1u); // the gun waits for the beam
  }
  return clocks;
}

unsigned Board::drawing_clocks(std::uint64_t drawing) const {
  return drawing == 0 ? ~0u
                      : static_cast<unsigned>((drawing * kClock - gpu_phase_ + oscillator_ - 1) / oscillator_);
}

void Board::drain(std::uint64_t& clock) {
  advance(clock);
  for (;;) {
    if (queued_ != 0 || available_ > clock) {
      clock = std::max(clock + 1, available_);
      advance(clock);
      continue;
    }
    // A cache hit can execute during a transfer, but a CPU bus read must
    // wait until the DMA master relinquishes the bus (dma/otc-test).
    if (!active_dma_) {
      return;
    }
    const unsigned cost = clock_ >= dma_ready_ ? transfer() : 0;
    if (cost == 0) {
      return;
    }
    available_ = clock + cost;
  }
}

void Board::program(const Program* program, bool restored) {
  program_ = program;
  if (!restored) {
    pending_program_ = program != nullptr;
  }
}

bool Board::needs_bus() const {
  const auto* instruction = cpu_.cached_instruction();
  if (!instruction) {
    return true;
  }
  const auto op = *instruction >> 26;
  if (op < 0x20) {
    return false;
  }
  const auto address = cpu_.reg((*instruction >> 21) & 31) + static_cast<std::int16_t>(*instruction);
  if (address >= 0xa0000000) {
    return true;
  }
  if ((address & kPhysical) - kScratch < 1024 && (cpu_.cache_control() & 0x88) == 0x88) {
    return false;
  }
  return (op & 8) == 0 || queued_ == queue_.size();
}

void Board::step() {
  if (cpu_.clock() >= wake_ || queued_ != 0 || (active_dma_ && cpu_.clock() >= dma_ready_)) {
    advance(cpu_.clock());
  }
  // A 65536-word CD burst spans several fields. Wait at instruction
  // boundaries so that run_field can return while the bus is occupied.
  if (active_dma_ && dma_.cd_burst(drive_.request()) && needs_bus()) {
    cpu_.stall(static_cast<unsigned>(std::max(clock_ + 1, available_) - clock_));
    advance(cpu_.clock());
    return;
  }
  cpu_.interrupt(irq_.pending());
  if (pending_program_ && cpu_.pc() == Program::kShell && program_ != nullptr) {
    program_->install(*this);
    pending_program_ = false;
  }
  if (debug_ != nullptr && debug_->watching()) {
    debug_->instruction(cpu_.pc(), cpu_.pc() == 0x80000080 && (cpu_.control(cpu_.kCause) & 124) == 0);
  }
  if (recompiler_ != nullptr && !pending_program_ && (debug_ == nullptr || !debug_->watching())) {
    recompiler_->run();
  } else {
    cpu_.step(*this, gte_);
  }
}

void Board::use_recompiler(bool on) {
  if (!on) {
    recompiler_.reset();
  } else if (recompiler_ == nullptr) {
    auto made = std::make_unique<devices::R3000Recompiler<Board, devices::PsxGte>>(cpu_, *this, gte_);
    if (made->available()) {
      recompiler_ = std::move(made);
    }
  }
}

unsigned Board::run_field() {
  samples_ = 0;
  const auto start = cpu_.clock();
  field_ = fields_;
  while (field_ == fields_) {
    step();
  }
  settle();
  return static_cast<unsigned>(cpu_.clock() - start);
}

unsigned Board::wait(unsigned address, unsigned width) const {
  if (address < dma_limit()) {
    return 4; // The instruction itself contributes the fifth clock (cpu/access-time).
  }
  // DEV read strobe and bus width from psx-spx Memory Control. One CPU
  // issue clock is already counted before the bus sees the access.
  unsigned port = 0;
  if (address >= kBios) {
    port = 4;
  } else if (address >= kIo + kSpu && address < kIo + 0x1000) {
    port = 5;
  } else if (address >= kIo + kCd && address < kIo + kCd + 4) {
    port = 6;
  } else if (address >= kIo + 0x1000) {
    port = 7;
  } else if (address < kScratch) {
    port = 2;
  } else {
    return 2;
  }
  const auto config = io_[port];
  const unsigned strobes = (config & 0x1000) != 0 ? (width + 1) / 2 : width;
  const auto common = io_[8];
  const int recovery = (config & 0x100) != 0 ? static_cast<int>(common & 15) - 1 : 0;
  const int release = (config & 0x400) != 0 ? static_cast<int>((common >> 8) & 15) : 0;
  const int minimum = (config & 0x800) != 0 ? static_cast<int>((common >> 12) & 15) : 0;
  const int delay = recovery + release + static_cast<int>((config >> 4) & 15) + 2;
  const int first = std::max(minimum + 6, delay + (recovery + release < 6 ? 1 : 0));
  const int sequential = std::max(minimum + 2, delay);
  return static_cast<unsigned>(first - 1) + (strobes - 1) * static_cast<unsigned>(sequential);
}

std::uint32_t Board::fetch(unsigned address, bool burst, std::uint64_t& clock) {
  const auto physical = address & kPhysical;
  if (physical < dma_limit()) {
    drain(clock);
    clock += burst ? 1 : 5;
    return dma_load(physical);
  }
  return read(address, 4, clock);
}

unsigned Board::peek(unsigned address) const {
  const auto physical = address & kPhysical;
  switch (physical & ~3u) {
  case kIo + kGp1:
    return gpu_.status();
  case kIo + kStatus:
    return irq_.status();
  case kIo + kMask:
    return irq_.mask();
  default:
    break;
  }
  if (physical < dma_limit()) {
    return dma_load(physical);
  }
  if (physical - kScratch < 1024) {
    return scratch_[(physical - kScratch) / 4];
  }
  if (physical - kBios < kRomBytes) {
    return rom_[(physical - kBios) / 4];
  }
  if (physical - (kIo + kSpu) < 1024) {
    const unsigned port = (physical - kIo - kSpu) & ~3u;
    return spu_.read(port) | (spu_.read(port + 2) << 16);
  }
  if (physical - kIo < 4096) {
    return io_[(physical - kIo) / 4];
  }
  return 0xffffffff;
}

void Board::poke(unsigned address, std::uint8_t value) {
  const auto physical = address & kPhysical;
  const auto shift = (physical & 3) * 8;
  const auto word = (peek(address) & ~(255u << shift)) | (static_cast<unsigned>(value) << shift);
  if (physical < dma_limit()) {
    dma_store(physical, word);
  } else if (physical - kScratch < 1024) {
    scratch_[(physical - kScratch) / 4] = word;
  }
}

std::uint32_t Board::read(unsigned address, unsigned width, std::uint64_t& clock) {
  const auto physical = address & kPhysical;
  if (debug_ != nullptr && physical < dma_limit()) {
    debug_->ram_access(address, false);
  }
  unsigned value = 0xffffffff;
  if (physical - kScratch < 1024 && address < 0xa0000000 && (cpu_.cache_control() & 0x88) == 0x88) {
    value = scratch_[(physical - kScratch) / 4];
  } else {
    drain(clock);
    const auto delay = wait(physical, width);
    clock += delay;
    if (physical < dma_limit()) {
      value = dma_load(physical);
    } else if (physical - kBios < kRomBytes) {
      value = rom_[(physical - kBios) / 4];
    } else if (physical - kIo < 4096) {
      const unsigned port = (physical - kIo) & ~3u;
      // Timer values are sampled when the read begins, before turnaround.
      advance(port >= kTimers && port < kTimers + 0x30 ? clock - delay : clock);
      settle();
      touched(); // reading a register may change its device
      if (port == kCd) {
        const unsigned byte = drive_.read(physical & 3);
        return byte * (width == 4 ? 0x01010101u : width == 2 ? 0x101u : 1u);
      } else if (port >= 0x40 && port < 0x60) {
        value = (port < 0x50 ? pads_ : link_).read(port & 15, width);
      } else {
        value = io_read(port);
      }
    }
  }
  return (value >> ((physical & 3) * 8)) & (0xffffffffu >> (32 - width * 8));
}

void Board::write(unsigned address, unsigned value, unsigned mask, std::uint64_t& clock) {
  const auto physical = address & kPhysical;
  if (debug_ != nullptr && physical < dma_limit()) {
    debug_->ram_access(address + static_cast<unsigned>(std::countr_zero(mask)) / 8, true);
  }
  if (physical - kScratch < 1024 && address < 0xa0000000 && (cpu_.cache_control() & 0x88) == 0x88) {
    auto& word = scratch_[(physical - kScratch) / 4];
    word = (word & ~mask) | (value & mask);
    return;
  }
  // KSEG1 forces earlier writes out and issues directly on the bus.
  if (address >= 0xa0000000 && address < 0xc0000000) {
    drain(clock);
    settle();
    if (physical == kIo + kGp0) {
      while (gpu_.write_blocked()) {
        advance(++clock);
        settle();
      }
    }
    commit({physical, value, mask});
    clock += physical < dma_limit() ? 7 : 1;
    return;
  }
  advance(clock);
  while (queued_ == queue_.size()) {
    clock = std::max(clock + 1, available_);
    advance(clock);
  }
  queue_[(head_ + queued_) & 3] = {physical, value, mask};
  queued_ports_ += physical < dma_limit() ? 0 : 1;
  ++queued_;
}

unsigned Board::io_read(unsigned address) {
  if (address >= kSpu) {
    return peek(kIo + address);
  }
  if (address >= kDma && address < kTimers) {
    return dma_.read(address - kDma);
  }
  if (address >= kTimers && address < kTimers + 0x30) {
    return timers_.read((address - kTimers) / 16, static_cast<Timers::Port>(address & 15));
  }
  switch (address) {
  case kStatus:
    return irq_.status();
  case kMask:
    return irq_.mask();
  case kGp0:
    return gpu_.read();
  case kGp1:
    return gpu_.status();
  case kMdecStatus - 4:
    return mdec_.read();
  case kMdecStatus:
    return mdec_.status();
  default:
    return io_[address / 4];
  }
}

void Board::commit(const Store& store) {
  const auto [physical, value, mask] = store;
  if (physical < dma_limit()) {
    dma_store(physical, (dma_load(physical) & ~mask) | (value & mask));
    return;
  }
  touched(); // the write may bring a device's next event forward
  if (physical == (kPost & ~3u) && (mask & 0xff00) != 0) {
    post_ = (value >> 8) & 255;
  }
  if (physical - kIo >= 4096) {
    return;
  }
  const auto address = physical - kIo;
  if (address == kCd) {
    for (unsigned lane = 0; lane < 4; ++lane) {
      if ((mask & (255u << (8 * lane))) != 0) {
        drive_.write(lane, value >> (8 * lane));
      }
    }
    irq_.line(Interrupts::kCdrom, drive_.irq());
    return;
  }
  if (address >= 0x40 && address < 0x60) {
    (address < 0x50 ? pads_ : link_).write(address & 15, value, mask, irq_);
    return;
  }
  if (address >= kDma && address < kTimers) {
    // DMA ignores byte enables. SB and SH present the whole register on
    // the data bus (psx-spx CPU Load/Store Opcodes, cpu/io-access-bitwidth).
    dma_.write(address - kDma, value, 0xffffffff, irq_);
    active_dma_ = dma_.active();
    return;
  }
  if (address >= kTimers && address < kTimers + 0x30) {
    timers_.write((address - kTimers) / 16, static_cast<Timers::Port>(address & 15), value);
    return;
  }
  if (address >= kSpu) {
    // The SPU samples sixteen data lines on each low byte strobe.
    if ((mask & 0xff) != 0) {
      spu_.write(address - kSpu, value & 0xffff);
    }
    if ((mask & 0xff0000) != 0) {
      spu_.write(address - kSpu + 2, value >> 16);
    }
    irq_.line(Interrupts::kSpu, spu_.irq());
    return;
  }
  auto& word = io_[address / 4];
  word = (word & ~mask) | (value & mask);
  switch (address) {
  case kStatus:
    irq_.acknowledge(value | ~mask);
    break;
  case kMask:
    irq_.set_mask(value);
    break;
  case kGp0:
    gpu_.gp0(value);
    break;
  case kGp1:
    gpu_.gp1(value);
    break;
  case kMdecStatus - 4:
    mdec_.write(value);
    break;
  case kMdecStatus:
    mdec_.control(value);
    break;
  }
}

bool Board::dma_request(unsigned index, bool output) const {
  if (index == Dma::kMdecIn) {
    return output && mdec_.wants_input();
  }
  if (index == Dma::kMdecOut) {
    return !output && mdec_.has_output();
  }
  if (index == Dma::kCdrom) {
    return !output && drive_.request();
  }
  if (index == Dma::kGpu) {
    return (gpu_.status() & (output ? 0x10000000u : 0x08000000u)) != 0;
  }
  return index == Dma::kSpu && spu_.request(output);
}

unsigned Board::dma_cycles(unsigned index, bool first) const {
  constexpr unsigned kCosts[] = {1, 1, 1, 24, 4, 20, 1};
  // The difference between one- and two-word blocks in dma/chopping is
  // 10311 clocks for 1024 extra starts. Model ten clocks of setup per slice.
  return kCosts[index] + (index == Dma::kGpu && first ? 10u : 0u);
}

std::uint32_t Board::dma_load(unsigned address) const {
  return ram_[(address & kRamMask) >> 2];
}

void Board::dma_store(unsigned address, unsigned value) {
  ram_[(address & kRamMask) >> 2] = value;
}

void Board::dma_send(unsigned index, unsigned value) {
  if (index == Dma::kMdecIn) {
    mdec_.write(value);
  } else if (index == Dma::kGpu) {
    gpu_.gp0(value);
  } else if (index == Dma::kSpu) {
    spu_.dma_write(value);
  }
}

unsigned Board::dma_receive(unsigned index) {
  if (index == Dma::kMdecOut) {
    return mdec_.read();
  }
  if (index == Dma::kCdrom) {
    return drive_.dma_read();
  }
  if (index == Dma::kSpu) {
    return spu_.dma_read();
  }
  return index == Dma::kGpu ? gpu_.read() : 0;
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("Board", 4, [&] {
    archive.sync_array("previous", std::span(previous_));
    archive.sync_array("current", std::span(current_));
    archive.sync("sound_clock", sound_clock_);
    archive.sync("output_clock", output_clock_);
    archive.sync_array("picture", std::span(picture_));
    archive.sync("width", width_);
    archive.sync("height", height_);
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("scratch", std::span(scratch_));
    archive.sync_array("io", std::span(io_));
    archive.sync("head", head_);
    archive.sync("queued", queued_);
    archive.sync("clock", clock_);
    archive.sync("available", available_);
    archive.sync("phase", phase_);
    archive.sync("gpu_phase", gpu_phase_);
    archive.sync("line", line_);
    archive.sync("horizontal", horizontal_);
    archive.sync("dots", dots_);
    archive.sync("fields", fields_);
    archive.sync("post", post_);
    archive.sync("active_dma", active_dma_);
    archive.sync("pending_program", pending_program_);
    for (auto& store : queue_) {
      archive.sync("address", store.address);
      archive.sync("value", store.value);
      archive.sync("mask", store.mask);
    }
    cpu_.sync_state(archive);
    gte_.sync_state(archive);
    gpu_.sync_state(archive);
    spu_.sync_state(archive);
    drive_.sync_state(archive);
    mdec_.sync_state(archive);
    dma_.sync_state(archive);
    timers_.sync_state(archive);
    irq_.sync_state(archive);
    pads_.sync_state(archive);
    link_.sync_state(archive);
  });
  if (archive.is_reading()) {
    settled_ = drawn_ = decoded_ = clock_;
    queued_ports_ = 0;
    for (unsigned index = 0; index < queued_; ++index) {
      queued_ports_ += queue_[(head_ + index) & 3].address < dma_limit() ? 0 : 1;
    }
    touched();
  }
}

} // namespace vitrine::cores::psx
