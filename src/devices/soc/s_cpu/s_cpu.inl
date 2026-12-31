// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/cpu/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// SCpu<Bus>'s implementation (included by s_cpu.h).

namespace vitrine::devices {

template <class Bus>
void SCpu<Bus>::power_on() {
  cpu_.power_on();
  clock_ = 0;
  open_ = 0;
  reset();
}

template <class Bus>
void SCpu<Bus>::reset() {
  constexpr int kSetUp = 12;
  quiet_until_ = 0;
  cpu_.reset();
  cpu_.set_irq(false);
  cpu_.set_nmi(false);
  beam_.reset();
  reset_due_ = true;
  refresh_at_ = 538;
  refreshed_ = refresh_active_ = false;
  set_up_at_ = kSetUp + dma_phase();
  set_up_done_ = false;
  lines_done_ = false;

  nmi_enabled_ = nmi_valid_ = nmi_line_ = nmi_held_ = nmi_due_ = false;
  dot_irq_ = line_irq_ = irq_valid_ = irq_line_ = irq_held_ = irq_due_ = false;
  locked_ = false;
  set_dot_time(0x1FF);
  line_time_ = 0x1FF;

  channels_ = {};
  dma_active_ = dma_pending_ = lines_pending_ = lines_run_ = transferring_ = false;
  dma_clocks_ = 0;

  io_port_ = 0xFF;
  fast_ = false;
  factor_ = 0xFF;
  dividend_ = 0xFFFF;
  quotient_ = product_ = 0;
  shift_ = 0;
  multiply_left_ = divide_left_ = 0;

  read_pads_ = strobe_ = pads_strobe_ = false;
  pads_step_ = kPadsDone;
  pad_bits_ = {};
  pads_ = {};
}

template <class Bus>
void SCpu<Bus>::execute() {
  if (reset_due_) {
    constexpr int kResetTime = 132;
    reset_due_ = false;
    step(kResetTime);
  }
  cpu_.execute();
}

// ---- time ----

// Whether nothing happens in the next clocks but that they pass: no line begins, no interrupt comes, and the pads
// aren't due. A shorter way for most of the processor's cycles.
template <class Bus>
bool SCpu<Bus>::is_quiet(int clocks) const {
  constexpr int kSettled = 10; // from here on the interrupts see this line and not the one before
  if (beam_.clock() < kSettled || clocks >= beam_.clocks_left() || (clock_ ^ (clock_ + clocks)) >= kPadsTime ||
      nmi_held_ || nmi_valid_ != (beam_.line() >= bus_.end_line())) {
    return false;
  }
  if (!line_irq_) {
    return !dot_irq_;
  }
  const bool its_line = beam_.line() == line_time_;
  return its_line ? !dot_irq_ && irq_valid_ : !irq_valid_;
}

// After a quiet step: how long it stays so if nobody writes to a register.
template <class Bus>
int SCpu<Bus>::quiet_clocks() const {
  const int clock = beam_.clock();
  int clocks = std::min(beam_.clocks_left() - 1, kPadsTime - 1 - static_cast<int>(clock_ % kPadsTime));
  const auto before = [&](bool done, int time) {
    if (!done) {
      clocks = std::min(clocks, time - 1 - clock);
    }
  };
  before(refreshed_, refresh_at_);
  before(set_up_done_, set_up_at_);
  before(lines_done_, kLinesAt);
  return clocks;
}

template <class Bus>
void SCpu<Bus>::step(int clocks) {
  locked_ = false;
  bus_.advance(clocks);
  if (clock_ + clocks <= quiet_until_) {
    clock_ += clocks;
    beam_.skip(clocks);
    return;
  }
  int left = clocks;
  if (is_quiet(clocks)) {
    left = 0;
    const bool polled = clocks >= 4 || (beam_.clock() & 2) == 0;
    clock_ += clocks;
    beam_.skip(clocks);
    if (polled) {
      irq_held_ = false;
      irq_valid_ = irq_valid_ && line_irq_;
      irq_due_ = irq_due_ || (line_irq_ && irq_line_);
      quiet_until_ = clock_ + quiet_clocks();
    }
  }
  for (; left > 0; left -= 2) {
    clock_ += 2;
    if (beam_.tick()) {
      begin_line();
    }
    if ((beam_.clock() & 2) != 0) {
      poll_nmi();
      poll_irq();
    }
    if (clock_ % kPadsTime == 0) {
      step_pads();
    }
  }
  if (!refreshed_ && beam_.clock() >= refresh_at_) {
    refresh();
  }
  if (!set_up_done_ && beam_.clock() >= set_up_at_) {
    set_up_done_ = true;
    for (Channel& channel : channels_) {
      channel.finished = channel.transfers = false;
    }
    if (any_on_lines()) {
      lines_pending_ = true;
      lines_run_ = false;
    }
  }
  if (!lines_done_ && beam_.clock() >= kLinesAt) {
    lines_done_ = true;
    for (const Channel& channel : channels_) {
      if (channel.active()) {
        lines_pending_ = true;
        lines_run_ = true;
      }
    }
  }
}

template <class Bus>
void SCpu<Bus>::begin_line() {
  const int line = beam_.line();
  if (line == SnesBeam::kInterlaceLine) {
    beam_.set_interlaced(bus_.interlaced());
  }
  bus_.begin_line(line);
  if (line == 0) {
    set_up_at_ = 12 + dma_phase();
    set_up_done_ = false;
    pads_step_ = kPadsDone;
  }
  refresh_at_ = 538 - dma_phase();
  refreshed_ = false;
  if (line < bus_.end_line()) {
    lines_done_ = false;
  }
}

template <class Bus>
void SCpu<Bus>::refresh() {
  constexpr int kTimes = 5;
  refreshed_ = true;
  for (int time = 0; time < kTimes; ++time) {
    refresh_active_ = true;
    step(6);
    refresh_active_ = false;
    step(2);
    step_arithmetic();
  }
}

template <class Bus>
int SCpu<Bus>::cycle_clocks(std::uint32_t address) const {
  if ((address & 0x408000) != 0) { // the upper halves, and the banks from 40h
    return (address & 0x800000) != 0 && fast_ ? 6 : 8;
  }
  if (((address + 0x6000) & 0x4000) != 0) { // the console's memory, and a cartridge's at 6000h
    return 8;
  }
  return ((address - 0x4000) & 0x7E00) != 0 ? 6 : 12; // the slow ones are the pads' at 4000h
}

template <class Bus>
void SCpu<Bus>::begin_cycle(int clocks) {
  cycle_ = clocks;
  if (dma_active_ || dma_pending_ || lines_pending_) {
    run_dma();
  }
}

// What the processor sees of the interrupts as its next cycle begins.
template <class Bus>
void SCpu<Bus>::end_cycle() {
  if (locked_) {
    return;
  }
  if (nmi_due_) {
    nmi_due_ = false;
    cpu_.set_nmi(true);
    cpu_.set_nmi(false);
  }
  cpu_.set_irq(irq_due_ || bus_.cartridge_interrupt());
}

template <class Bus>
void SCpu<Bus>::internal(std::uint32_t /*address*/) {
  constexpr int kClocks = 6;
  begin_cycle(kClocks);
  step(kClocks);
  step_arithmetic();
  end_cycle();
}

template <class Bus>
std::uint8_t SCpu<Bus>::read(std::uint32_t address, W65816Read /*kind*/) {
  constexpr int kHold = 4; // the value is taken before the cycle's end
  bus_address_ = address;
  const int clocks = cycle_clocks(address);
  begin_cycle(clocks);
  step(clocks - kHold);
  const std::uint8_t value = read_bus(address);
  step(kHold);
  step_arithmetic();
  if ((address & 0x40FC00) != 0x4000) { // its own registers don't reach the bus
    open_ = value;
  }
  end_cycle();
  return value;
}

template <class Bus>
void SCpu<Bus>::write(std::uint32_t address, std::uint8_t value) {
  step_arithmetic();
  bus_address_ = address;
  const int clocks = cycle_clocks(address);
  begin_cycle(clocks);
  step(clocks);
  open_ = value;
  write_bus(address, value);
  end_cycle();
}

// ---- interrupts: looked at every four clocks, and a little behind the beam ----

template <class Bus>
void SCpu<Bus>::poll_nmi() {
  if (nmi_held_) {
    nmi_held_ = false;
    nmi_due_ = nmi_due_ || nmi_enabled_;
  }
  const bool blank = beam_.line_before(2) >= bus_.end_line();
  if (blank != nmi_valid_) {
    nmi_valid_ = nmi_line_ = blank;
    nmi_held_ = nmi_held_ || blank;
  }
}

template <class Bus>
void SCpu<Bus>::poll_irq() {
  constexpr int kDelay = 10;
  irq_held_ = false;
  if (!dot_irq_ && !line_irq_) {
    irq_valid_ = false;
    return;
  }
  if (irq_line_) {
    irq_due_ = true;
  }
  // The first line begins for it a little earlier than the others, and so does the first dot.
  const int line = beam_.line() == 0 && beam_.clock() == 6 ? 0 : beam_.line_before(kDelay);
  const int dot = beam_.clock_before(dot_time_ == 4 ? 6 : kDelay);
  const bool valid = (!line_irq_ || line == line_time_) && (!dot_irq_ || dot == dot_time_);
  if (valid && !irq_valid_) {
    irq_line_ = irq_held_ = true;
  }
  irq_valid_ = valid;
}

template <class Bus>
void SCpu<Bus>::set_dot_time(unsigned dot) {
  dot_time_ = static_cast<std::int32_t>((dot + 1) * 4);
}

template <class Bus>
void SCpu<Bus>::write_enables(std::uint8_t value) {
  dot_irq_ = (value & 0x10) != 0;
  line_irq_ = (value & 0x20) != 0;
  if (line_irq_ && !dot_irq_ && irq_line_) {
    irq_due_ = true;
  } else if (!line_irq_ && !dot_irq_) {
    irq_line_ = irq_due_ = false;
  }
  const bool nmi = (value & 0x80) != 0;
  if (nmi && !nmi_enabled_ && nmi_line_) {
    nmi_due_ = true;
  }
  nmi_enabled_ = nmi;
  locked_ = true;
}

template <class Bus>
bool SCpu<Bus>::read_nmi_flag() {
  const bool flag = nmi_line_;
  if (!nmi_held_) {
    nmi_line_ = false;
  }
  return flag;
}

template <class Bus>
bool SCpu<Bus>::read_irq_flag() {
  const bool flag = irq_line_;
  if (!irq_held_) {
    irq_line_ = irq_due_ = false;
  }
  return flag;
}

// ---- DMA ----

// Between two cycles of the processor. A request waits for a whole cycle, then for the DMA's own clock of eight, and at
// the end the processor's clock has to be found again.
template <class Bus>
void SCpu<Bus>::run_dma() {
  constexpr int kClock = 8;
  if (dma_active_) {
    if (lines_requested()) {
      lines_pending_ = false;
      if (any_on_lines()) {
        const int phase = kClock - dma_phase();
        if (!any_on()) {
          dma_clocks_ = phase;
        }
        step(phase);
        if (lines_run_) {
          run_lines();
        } else {
          set_up_lines();
        }
        if (!any_on()) {
          step(cycle_ - dma_clocks_ % cycle_);
          dma_active_ = false;
        }
      } else if (!any_on()) {
        dma_active_ = false;
      }
    }
    if (dma_pending_) {
      dma_pending_ = false;
      if (any_on()) {
        dma_clocks_ = kClock - dma_phase();
        step(dma_clocks_);
        run_channels();
        step(cycle_ - dma_clocks_ % cycle_);
        dma_active_ = false;
      }
    }
  }
  if (!dma_active_ && (dma_pending_ || lines_requested())) {
    dma_active_ = true;
  }
}

template <class Bus>
bool SCpu<Bus>::lines_requested() const {
  if (!lines_pending_) {
    return false;
  }
  const int age = beam_.clock() - (lines_run_ ? kLinesAt : set_up_at_);
  return transferring_ ? age < 0 || age >= 16 : age != 0;
}

template <class Bus>
bool SCpu<Bus>::any_on() const {
  for (const Channel& channel : channels_) {
    if (channel.on) {
      return true;
    }
  }
  return false;
}
template <class Bus>
bool SCpu<Bus>::any_on_lines() const {
  for (const Channel& channel : channels_) {
    if (channel.on_lines) {
      return true;
    }
  }
  return false;
}

template <class Bus>
void SCpu<Bus>::step_dma(int clocks) {
  dma_clocks_ += clocks;
  step(clocks);
}

template <class Bus>
void SCpu<Bus>::run_channels() {
  step_dma(8);
  run_dma();
  transferring_ = true;
  for (Channel& channel : channels_) {
    if (!channel.on) {
      continue;
    }
    step_dma(8);
    run_dma();
    unsigned index = 0;
    do {
      transfer(channel, static_cast<std::uint32_t>(channel.source_bank) << 16 | channel.source, index++ & 3);
      if (!channel.fixed) {
        channel.source = static_cast<std::uint16_t>(channel.source + (channel.down ? -1 : 1));
      }
      run_dma();
    } while (channel.on && --channel.size != 0);
    channel.on = false;
  }
  transferring_ = false;
  locked_ = true;
}

template <class Bus>
void SCpu<Bus>::set_up_lines() {
  step_dma(8);
  for (std::size_t number = 0; number < channels_.size(); ++number) {
    Channel& channel = channels_[number];
    channel.transfers = true;
    if (!channel.on_lines) {
      continue;
    }
    channel.on = false; // whatever it was doing ends
    channel.table = channel.source;
    channel.lines = 0;
    bool last = true;
    for (std::size_t later = number + 1; later < channels_.size(); ++later) {
      last = last && !channels_[later].active();
    }
    reload(channel, last);
  }
  locked_ = true;
}

template <class Bus>
void SCpu<Bus>::run_lines() {
  constexpr std::array<unsigned, 8> kLengths = {1, 2, 2, 4, 4, 4, 2, 4};
  step_dma(8);
  for (Channel& channel : channels_) {
    if (!channel.active()) {
      continue;
    }
    channel.on = false;
    if (!channel.transfers) {
      continue;
    }
    for (unsigned index = 0; index < kLengths[channel.mode]; ++index) {
      const std::uint32_t address = channel.indirect
                                        ? static_cast<std::uint32_t>(channel.indirect_bank) << 16 | channel.size++
                                        : static_cast<std::uint32_t>(channel.source_bank) << 16 | channel.table++;
      transfer(channel, address, index);
    }
  }
  for (std::size_t number = 0; number < channels_.size(); ++number) {
    Channel& channel = channels_[number];
    if (!channel.active()) {
      continue;
    }
    --channel.lines;
    channel.transfers = (channel.lines & 0x80) != 0;
    bool last = true;
    for (std::size_t later = number + 1; later < channels_.size(); ++later) {
      last = last && !channels_[later].active();
    }
    reload(channel, last);
  }
  locked_ = true;
}

// The table's next entry: for how many lines, and with the indirect ones where their values are.
template <class Bus>
void SCpu<Bus>::reload(Channel& channel, bool last) {
  const std::uint32_t bank = static_cast<std::uint32_t>(channel.source_bank) << 16;
  const std::uint8_t lines = read_for_dma(bank | channel.table);
  if ((channel.lines & 0x7F) != 0) {
    return;
  }
  channel.lines = lines;
  ++channel.table;
  channel.finished = lines == 0;
  channel.transfers = !channel.finished;
  if (channel.indirect) {
    channel.size = static_cast<std::uint16_t>(read_for_dma(bank | channel.table++) << 8);
    if (channel.finished && last) {
      return;
    }
    channel.size = static_cast<std::uint16_t>(read_for_dma(bank | channel.table++) << 8 | channel.size >> 8);
  }
}

template <class Bus>
void SCpu<Bus>::transfer(Channel& channel, std::uint32_t address, unsigned index) {
  constexpr std::uint32_t kRegisters = 0x2100;
  constexpr std::uint8_t kMemoryPort = 0x80;
  unsigned offset = 0;
  switch (channel.mode) {
  case 1:
  case 5:
    offset = index & 1;
    break;
  case 3:
  case 7:
    offset = index >> 1;
    break;
  case 4:
    offset = index;
    break;
  default:
    break;
  }
  const auto target = static_cast<std::uint8_t>(channel.target + offset);
  // The console's memory can't be read and written at once.
  const bool possible = target != kMemoryPort || ((address & 0xFE0000) != 0x7E0000 && (address & 0x40E000) != 0x000000);
  if (!channel.to_memory) {
    const std::uint8_t value = read_for_dma(address);
    if (possible) {
      write_bus(kRegisters | target, value);
    }
    return;
  }
  step_dma(4);
  open_ = possible ? read_bus(kRegisters | target) : std::uint8_t{0};
  step_dma(4);
  write_for_dma(address, open_);
}

// The memory's side of a transfer reaches neither the registers beside it nor the chip's own.
template <class Bus>
bool SCpu<Bus>::is_own(std::uint32_t address) {
  return (address & 0x40FF00) == 0x2100 || (address & 0x40FE00) == 0x4000 || (address & 0x40FFE0) == 0x4200 ||
         (address & 0x40FF80) == 0x4300;
}
template <class Bus>
std::uint8_t SCpu<Bus>::read_for_dma(std::uint32_t address) {
  bus_address_ = address;
  step_dma(4);
  open_ = is_own(address) ? std::uint8_t{0} : read_bus(address);
  step_dma(4);
  return open_;
}
template <class Bus>
void SCpu<Bus>::write_for_dma(std::uint32_t address, std::uint8_t value) {
  bus_address_ = address;
  if (!is_own(address)) {
    write_bus(address, value);
  }
}

// ---- the registers ----

template <class Bus>
std::uint8_t SCpu<Bus>::read_bus(std::uint32_t address) {
  const std::uint32_t place = address & 0x40FFFF;
  if (place >= 0x4000 && place < 0x4400) {
    return place >= 0x4300 && place < 0x4380 ? read_channel(place) : read_register(place);
  }
  return bus_.read(address, open_);
}
template <class Bus>
void SCpu<Bus>::write_bus(std::uint32_t address, std::uint8_t value) {
  const std::uint32_t place = address & 0x40FFFF;
  if (place >= 0x2000 && place < 0x4400) {
    quiet_until_ = 0;
  }
  if (place >= 0x4000 && place < 0x4400) {
    if (place >= 0x4300 && place < 0x4380) {
      write_channel(place, value);
      if constexpr (requires { bus_.watch_dma(place, value); }) {
        bus_.watch_dma(place & 0x7F, value);
      }
    } else {
      write_register(place, value);
    }
    return;
  }
  bus_.write(address, value);
}

template <class Bus>
std::uint8_t SCpu<Bus>::read_register(std::uint32_t address) {
  quiet_until_ = 0;
  constexpr std::uint8_t kVersion = 2;
  constexpr int kBlankFrom = 1096;
  constexpr std::uint32_t kFirstPad = 0x4218;
  const auto with = [this](unsigned mask, unsigned value) {
    return static_cast<std::uint8_t>((open_ & ~mask) | value);
  };
  switch (address) {
  case 0x4016:
    return with(0x03, bus_.read_pad(0));
  case 0x4017:
    return with(0x1F, 0x1CU | bus_.read_pad(1));
  case 0x4210:
    return with(0x8F, kVersion | (read_nmi_flag() ? 0x80U : 0U));
  case 0x4211:
    return with(0x80, read_irq_flag() ? 0x80U : 0U);
  case 0x4212: {
    const bool dots_blank = beam_.clock() <= 2 || beam_.clock() >= kBlankFrom;
    const bool lines_blank = beam_.line() >= bus_.end_line();
    const bool busy = read_pads_ && pads_step_ < kPadsDone;
    return with(0xC1, (busy ? 0x01U : 0U) | (dots_blank ? 0x40U : 0U) | (lines_blank ? 0x80U : 0U));
  }
  case 0x4213:
    return io_port_;
  case 0x4214:
    return static_cast<std::uint8_t>(quotient_);
  case 0x4215:
    return static_cast<std::uint8_t>(quotient_ >> 8);
  case 0x4216:
    return static_cast<std::uint8_t>(product_);
  case 0x4217:
    return static_cast<std::uint8_t>(product_ >> 8);
  case 0x4218:
  case 0x4219:
  case 0x421A:
  case 0x421B:
  case 0x421C:
  case 0x421D:
  case 0x421E:
  case 0x421F:
    return static_cast<std::uint8_t>(pads_[(address - kFirstPad) / 2] >> (address & 1) * 8);
  default:
    return open_;
  }
}

template <class Bus>
void SCpu<Bus>::write_register(std::uint32_t address, std::uint8_t value) {
  switch (address) {
  case 0x4016:
    strobe_ = (value & 1) != 0;
    latch_pads();
    break;
  case 0x4200:
    read_pads_ = (value & 1) != 0;
    if (pads_step_ == 0) {
      pads_strobe_ = read_pads_;
      latch_pads();
    } else if (!read_pads_ && pads_step_ >= 2) {
      pads_step_ = kPadsDone;
    }
    write_enables(value);
    break;
  case 0x4201: {
    const std::uint8_t before = io_port_;
    io_port_ = value;
    bus_.set_io_port(before, value);
    break;
  }
  case 0x4202:
    factor_ = value;
    break;
  case 0x4203:
    product_ = 0;
    if (multiply_left_ == 0 && divide_left_ == 0) {
      quotient_ = static_cast<std::uint16_t>(value << 8 | factor_);
      multiply_left_ = 8;
      shift_ = value;
    }
    break;
  case 0x4204:
    dividend_ = static_cast<std::uint16_t>((dividend_ & 0xFF00) | value);
    break;
  case 0x4205:
    dividend_ = static_cast<std::uint16_t>((dividend_ & 0x00FF) | value << 8);
    break;
  case 0x4206:
    product_ = dividend_;
    if (multiply_left_ == 0 && divide_left_ == 0) {
      divide_left_ = 16;
      shift_ = std::uint32_t{value} << 16;
    }
    break;
  case 0x4207:
  case 0x4208: {
    const auto dot = static_cast<unsigned>(dot_time_ / 4 - 1);
    set_dot_time(address == 0x4207 ? (dot & 0x100U) | value : (dot & 0xFFU) | (value & 1U) << 8);
    poll_irq();
    break;
  }
  case 0x4209:
    line_time_ = (line_time_ & 0x100) | value;
    poll_irq();
    break;
  case 0x420A:
    line_time_ = (line_time_ & 0xFF) | (value & 1) << 8;
    poll_irq();
    break;
  case 0x420B:
    for (std::size_t number = 0; number < channels_.size(); ++number) {
      channels_[number].on = (value >> number & 1) != 0;
    }
    dma_pending_ = dma_pending_ || value != 0;
    break;
  case 0x420C:
    for (std::size_t number = 0; number < channels_.size(); ++number) {
      channels_[number].on_lines = (value >> number & 1) != 0;
    }
    break;
  case 0x420D:
    fast_ = (value & 1) != 0;
    break;
  default:
    break;
  }
}

template <class Bus>
std::uint8_t SCpu<Bus>::read_channel(std::uint32_t address) const {
  const Channel& channel = channels_[address >> 4 & 7];
  switch (address & 0x0F) {
  case 0x0:
    return static_cast<std::uint8_t>(channel.mode | (channel.fixed ? 0x08 : 0) | (channel.down ? 0x10 : 0) |
                                     (channel.unused ? 0x20 : 0) | (channel.indirect ? 0x40 : 0) |
                                     (channel.to_memory ? 0x80 : 0));
  case 0x1:
    return channel.target;
  case 0x2:
    return static_cast<std::uint8_t>(channel.source);
  case 0x3:
    return static_cast<std::uint8_t>(channel.source >> 8);
  case 0x4:
    return channel.source_bank;
  case 0x5:
    return static_cast<std::uint8_t>(channel.size);
  case 0x6:
    return static_cast<std::uint8_t>(channel.size >> 8);
  case 0x7:
    return channel.indirect_bank;
  case 0x8:
    return static_cast<std::uint8_t>(channel.table);
  case 0x9:
    return static_cast<std::uint8_t>(channel.table >> 8);
  case 0xA:
    return channel.lines;
  case 0xB:
  case 0xF:
    return channel.unknown;
  default:
    return open_;
  }
}

template <class Bus>
void SCpu<Bus>::write_channel(std::uint32_t address, std::uint8_t value) {
  Channel& channel = channels_[address >> 4 & 7];
  const auto put = [value](std::uint16_t& word, bool high) {
    word = static_cast<std::uint16_t>(high ? (word & 0x00FF) | value << 8 : (word & 0xFF00) | value);
  };
  switch (address & 0x0F) {
  case 0x0:
    channel.mode = value & 7;
    channel.fixed = (value & 0x08) != 0;
    channel.down = (value & 0x10) != 0;
    channel.unused = (value & 0x20) != 0;
    channel.indirect = (value & 0x40) != 0;
    channel.to_memory = (value & 0x80) != 0;
    break;
  case 0x1:
    channel.target = value;
    break;
  case 0x2:
  case 0x3:
    put(channel.source, (address & 1) != 0);
    break;
  case 0x4:
    channel.source_bank = value;
    break;
  case 0x5:
  case 0x6:
    put(channel.size, (address & 1) == 0);
    break;
  case 0x7:
    channel.indirect_bank = value;
    break;
  case 0x8:
  case 0x9:
    put(channel.table, (address & 1) != 0);
    break;
  case 0xA:
    channel.lines = value;
    break;
  case 0xB:
  case 0xF:
    channel.unknown = value;
    break;
  default:
    break;
  }
}

// One bit of a product or a quotient for each cycle of the processor.
template <class Bus>
void SCpu<Bus>::step_arithmetic() {
  if (multiply_left_ != 0) {
    --multiply_left_;
    if ((quotient_ & 1) != 0) {
      product_ = static_cast<std::uint16_t>(product_ + shift_);
    }
    quotient_ >>= 1;
    shift_ <<= 1;
  }
  if (divide_left_ != 0) {
    --divide_left_;
    quotient_ = static_cast<std::uint16_t>(quotient_ << 1);
    shift_ >>= 1;
    if (product_ >= shift_) {
      product_ = static_cast<std::uint16_t>(product_ - shift_);
      quotient_ |= 1;
    }
  }
}

// ---- the controllers ----

template <class Bus>
void SCpu<Bus>::latch_pads() {
  bus_.latch_pads(strobe_ || pads_strobe_);
}

// Every 128 clocks. After the picture it can read all four shift registers by itself, a bit in 256 clocks.
template <class Bus>
void SCpu<Bus>::step_pads() {
  constexpr int kEarliest = 130;
  constexpr int kLatest = 384;
  if (beam_.line() == bus_.end_line() && clock_ % 256 == 0 && beam_.clock() >= kEarliest && beam_.clock() <= kLatest) {
    pads_step_ = 0;
  } else if (pads_step_ >= kPadsDone) {
    return;
  } else {
    ++pads_step_;
  }
  if (pads_step_ == 0) {
    pads_strobe_ = read_pads_;
    latch_pads();
    if (read_pads_) {
      pads_ = {};
    }
  } else if (pads_step_ == 1) {
    pads_strobe_ = false;
    latch_pads();
  }
  if (pads_step_ != 1 && !read_pads_) {
    pads_step_ = kPadsDone;
    return;
  }
  if (pads_step_ < 2) {
    return;
  }
  if (pads_step_ % 2 == 0) {
    pad_bits_ = {static_cast<std::uint8_t>(bus_.read_pad(0)), static_cast<std::uint8_t>(bus_.read_pad(1))};
    return;
  }
  for (std::size_t pad = 0; pad < pads_.size(); ++pad) {
    pads_[pad] = static_cast<std::uint16_t>(pads_[pad] << 1 | (pad_bits_[pad & 1] >> (pad >> 1) & 1));
  }
}

template <class Bus>
void SCpu<Bus>::sync_state(emu::StateArchive& archive) {
  quiet_until_ = 0;
  archive.section("s_cpu", 1, [&] {
    cpu_.sync_state(archive);
    beam_.sync_state(archive);
    archive.sync("clock", clock_);
    archive.sync("open", open_);
    archive.sync("bus_address", bus_address_);
    archive.sync("reset_due", reset_due_);
    archive.sync("refresh_at", refresh_at_);
    archive.sync("refreshed", refreshed_);
    archive.sync("set_up_at", set_up_at_);
    archive.sync("set_up_done", set_up_done_);
    archive.sync("lines_done", lines_done_);
    archive.sync("nmi_enabled", nmi_enabled_);
    archive.sync("nmi_valid", nmi_valid_);
    archive.sync("nmi_line", nmi_line_);
    archive.sync("nmi_held", nmi_held_);
    archive.sync("nmi_due", nmi_due_);
    archive.sync("dot_irq", dot_irq_);
    archive.sync("line_irq", line_irq_);
    archive.sync("irq_valid", irq_valid_);
    archive.sync("irq_line", irq_line_);
    archive.sync("irq_held", irq_held_);
    archive.sync("irq_due", irq_due_);
    archive.sync("locked", locked_);
    archive.sync("dot_time", dot_time_);
    archive.sync("line_time", line_time_);
    for (Channel& channel : channels_) {
      archive.sync("on", channel.on);
      archive.sync("on_lines", channel.on_lines);
      archive.sync("mode", channel.mode);
      archive.sync("fixed", channel.fixed);
      archive.sync("down", channel.down);
      archive.sync("unused", channel.unused);
      archive.sync("indirect", channel.indirect);
      archive.sync("to_memory", channel.to_memory);
      archive.sync("target", channel.target);
      archive.sync("source", channel.source);
      archive.sync("source_bank", channel.source_bank);
      archive.sync("size", channel.size);
      archive.sync("indirect_bank", channel.indirect_bank);
      archive.sync("table", channel.table);
      archive.sync("lines", channel.lines);
      archive.sync("unknown", channel.unknown);
      archive.sync("finished", channel.finished);
      archive.sync("transfers", channel.transfers);
      channel.mode &= 7;
    }
    archive.sync("dma_active", dma_active_);
    archive.sync("dma_pending", dma_pending_);
    archive.sync("lines_pending", lines_pending_);
    archive.sync("lines_run", lines_run_);
    archive.sync("dma_clocks", dma_clocks_);
    archive.sync("io_port", io_port_);
    archive.sync("fast", fast_);
    archive.sync("factor", factor_);
    archive.sync("dividend", dividend_);
    archive.sync("quotient", quotient_);
    archive.sync("product", product_);
    archive.sync("shift", shift_);
    archive.sync("multiply_left", multiply_left_);
    archive.sync("divide_left", divide_left_);
    archive.sync("read_pads", read_pads_);
    archive.sync("strobe", strobe_);
    archive.sync("pads_strobe", pads_strobe_);
    archive.sync("pads_step", pads_step_);
    archive.sync_array("pad_bits", std::span(pad_bits_));
    archive.sync_array("pads", std::span(pads_));
  });
}

} // namespace vitrine::devices
