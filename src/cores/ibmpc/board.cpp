// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/board.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::uint32_t kRomStart = 0xC0000;
constexpr std::uint32_t kMonochromeMemory = 0xB0000;
constexpr std::uint32_t kColorMemory = 0xB8000;
constexpr std::uint32_t kVideoEnd = 0xC0000;
constexpr std::uint32_t kPageBytes = 1U << Board::kPageBits;
constexpr std::uint8_t kOpenBus = 0xFF;

// The BIOS's key buffer pointers (0040:001A), which everything that asks it for a key reads.
constexpr std::uint32_t kKeyBufferPointers = 0x41A;

constexpr std::int64_t kMicrosecond = kTicksPerSecond / 1'000'000;
constexpr std::int64_t kProcessorTicks = 3 * kDotTicks;
constexpr std::int64_t kColorLine = 912 * kDotTicks;
constexpr std::int64_t kMonochromeLine = 882 * kMonochromeDotTicks;

// The serial port's crystal, 1.8432 MHz, in lowest terms against the master clock.
constexpr std::int64_t kSerialNumerator = 8;
constexpr std::int64_t kSerialDenominator = 109'375;
static_assert(kTicksPerSecond / kSerialDenominator * kSerialNumerator == 1'843'200);

constexpr int kTimerHz = 1'193'182;
constexpr int kSpeakerLevel = 9000;

// Interrupt requests.
enum Request { kTimer = 0, kKeyboard = 1, kSerial = 4, kFixedDisk = 5, kDiskette = 6, kPrinter = 7 };
// DMA channels.
enum Channel { kRefresh = 0, kDisketteChannel = 2, kFixedDiskChannel = 3 };

// The 8255's port B.
constexpr int kSpeakerGate = 0x01;
constexpr int kSpeakerData = 0x02;
constexpr int kMemorySwitches = 0x04; // the PC's port C: the low four of the second block of switches
constexpr int kCassetteMotorOff = 0x08;
constexpr int kHighSwitches = 0x08; // the XT's port C: the high four switches
constexpr int kKeyboardClock = 0x40;
constexpr int kKeyboardClear = 0x80; // on the PC, also puts the first switches on port A

// The printer port.
constexpr std::uint8_t kPrinterReady = 0xDF;
constexpr int kStrobe = 0x01;
constexpr int kPrinterInterrupt = 0x10;
constexpr std::int64_t kAcknowledgeTime = 10 * kMicrosecond;
constexpr std::size_t kMostPrinted = 8192;

// The drives the hard disk adapter's ROM knows, in the order its switches number them (its table at 38h).
struct DriveShape {
  int cylinders;
  int heads;
};
constexpr std::array<DriveShape, 4> kKnownDrives{{{612, 4}, {615, 6}, {977, 5}, {615, 4}}};
constexpr std::uint8_t kSwitchesOpen = 0xFC; // but for the first drive's

// The switches for a disk: its own type, or the largest that fits on it with its number of heads (the last if none).
std::uint8_t drive_switches(devices::DiskShape shape) {
  std::size_t best = kKnownDrives.size() - 1;
  int most = 0;
  for (std::size_t i = 0; i < kKnownDrives.size(); ++i) {
    const DriveShape& known = kKnownDrives[i];
    if (known.heads == shape.heads && known.cylinders <= shape.cylinders && known.cylinders > most) {
      best = i;
      most = known.cylinders;
    }
  }
  return static_cast<std::uint8_t>(kSwitchesOpen | best);
}

} // namespace

Board::Board(const BoardConfig& config, RomSet roms, emu::ControllerDefinition& controller)
    : config_(config), ram_(config.ram_bytes), rom_(kAddressSpace - kRomStart, kOpenBus), keyboard_(controller),
      game_port_(controller, config.joysticks),
      disks_(config.drives, config.fixed_disk ? 1 : 0, config.model == Model::kPc5150 ? &controller : nullptr) {
  if (config.mouse) {
    mouse_.emplace(controller);
  }
  if (config.fixed_disk) {
    fixed_disk_.emplace();
  }
  if (config.coprocessor) {
    x87_.emplace(devices::X87Model::k8087);
  }
  if (config.monochrome) {
    monochrome_.emplace(config.hercules, roms.characters);
  } else {
    color_.emplace(config.cga_output, roms.characters);
  }
  printed_.reserve(kMostPrinted);
  synth_.set_rates(kTimerHz, emu::kAudioSampleRate);
  map_memory(roms);
  reset(0);
}

void Board::map_memory(const RomSet& roms) {
  for (const RomImage& image : roms.images) {
    std::copy(image.bytes.begin(), image.bytes.end(),
              rom_.begin() + static_cast<std::ptrdiff_t>(image.address - kRomStart));
  }
  for (std::size_t page = 0; page < kPages; ++page) {
    const auto address = static_cast<std::uint32_t>(page) << kPageBits;
    if (address < ram_.size()) {
      // The first page holds the BIOS's data, whose reads are watched.
      read_pages_[page] = page == 0 ? nullptr : &ram_[address];
      write_pages_[page] = &ram_[address];
    } else if (address >= kRomStart) {
      read_pages_[page] = &rom_[address - kRomStart];
    }
  }
}

void Board::set_display(Mda::Phosphor phosphor, bool text_color) {
  if (color_) {
    color_->set_text_burst(text_color);
  } else {
    monochrome_->set_phosphor(phosphor);
  }
}

void Board::clear_memory() {
  std::ranges::fill(ram_, std::uint8_t{0});
  std::ranges::fill(video_memory(), std::uint8_t{0});
}

void Board::reset(std::int64_t time) {
  now_ = time;
  timer_event_ = time;
  timer_output_event_ = kNever;
  refresh_clock_ = false;
  video_event_ = time;
  coprocessor_event_ = kNever;
  printer_event_ = kNever;
  coprocessor_busy_ = false;
  pages_.fill(0);
  nmi_mask_ = 0;
  port_b_ = 0;
  scan_code_ = 0;
  printer_data_ = 0;
  printer_control_ = 0;
  dma_.reset();
  for (int channel = 0; channel < 4; ++channel) {
    dma_.set_dreq(channel, false);
  }
  dma_.set_hlda(false);
  timer_.reset();
  timer_.gate(0, true);
  timer_.gate(1, true);
  timer_.gate(2, false);
  pic_.reset();
  for (int line = 0; line < 8; ++line) {
    pic_.set_request(line, false);
  }
  ppi_.reset();
  serial_.reset();
  serial_clocks_ = time * kSerialNumerator / kSerialDenominator;
  if (mouse_) {
    mouse_->set_power(false, time);
  }
  if (x87_) {
    x87_->initialize();
  }
  if (color_) {
    color_->reset();
  } else {
    monochrome_->reset();
  }
  keyboard_.reset(time);
  keyboard_.set_ready(true, time);
  disks_.reset(time);
  if (fixed_disk_) {
    fixed_disk_->reset();
  }
  attach_fixed_disks();
  update_speaker();
  update_serial_lines();
  schedule();
}

void Board::update_input(const emu::InputFrame& input) {
  keyboard_.update(input);
  game_port_.update(input);
  if (Cassette* cassette = disks_.cassette(); cassette != nullptr) {
    cassette->update(input);
  }
  if (mouse_) {
    mouse_->update(input);
  }
  schedule();
}

// ---- time ----

void Board::schedule() {
  next_event_ = std::min({timer_event_, timer_output_event_, video_event_, disks_.next_event(), keyboard_.next_event(),
                          serial_event_, coprocessor_event_, printer_event_});
  if (fixed_disk_ && fixed_disk_->next_event() != devices::XtFixedDisk::kNever) {
    next_event_ = std::min(next_event_, fixed_disk_->next_event() * kMicrosecond);
  }
  if (mouse_) {
    next_event_ = std::min(next_event_, mouse_->next_event());
  }
}

void Board::run_events(std::int64_t time) {
  now_ = time;
  // Nearly every event is the timer's alone.
  if (timer_event_ <= time) {
    run_timer();
  }
  if (timer_output_event_ <= time) {
    pass_timer_outputs();
  }
  if (video_event_ <= time) {
    run_video();
  }
  if (disks_.next_event() <= time) {
    run_disks();
  }
  if (keyboard_.next_event() <= time) {
    run_keyboard();
  }
  if (serial_event_ <= time || (mouse_ && mouse_->next_event() <= time)) {
    run_serial();
  }
  if (coprocessor_event_ <= time) {
    coprocessor_event_ = kNever;
    coprocessor_busy_ = false;
  }
  if (printer_event_ <= time) {
    printer_event_ = kNever;
    pic_.set_request(kPrinter, false);
  }
  if (fixed_disk_) {
    run_fixed_disk();
  }
  schedule();
}

void Board::run_timer() {
  while (timer_event_ <= now_) {
    timer_event_ += kTimerTicks;
    ++timer_ticks_;
    const bool interrupts = timer_.output(0);
    const bool refreshes = timer_.output(1);
    (void)timer_.clock(0);
    (void)timer_.clock(1);
    (void)timer_.clock(2);
    if (timer_.output(0) != interrupts || timer_.output(1) != refreshes) {
      timer_output_event_ = now_ + kTimerOutputDelay;
    }
    update_speaker();
    if (Cassette* cassette = disks_.cassette(); cassette != nullptr && cassette->motor()) {
      cassette->output(timer_.output(2), now_);
    }
  }
}

// Counter 0 asks for the timer interrupt; counter 1 clocks the flip-flop that asks for a refresh.
void Board::pass_timer_outputs() {
  timer_output_event_ = kNever;
  pic_.set_request(kTimer, timer_.output(0));
  if (timer_.output(1) && !refresh_clock_) {
    dma_.set_dreq(kRefresh, true);
  }
  refresh_clock_ = timer_.output(1);
}

void Board::update_speaker() {
  const bool level = timer_.output(2) && (port_b_ & kSpeakerData) != 0;
  if (level != speaker_) {
    speaker_ = level;
    const int step = level ? kSpeakerLevel : -kSpeakerLevel;
    synth_.add_delta(static_cast<std::uint32_t>(timer_ticks_), step, step);
  }
}

void Board::run_video() {
  if (color_) {
    color_->run_to(now_);
    video_event_ = now_ + kColorLine;
  } else {
    monochrome_->run_to(now_);
    video_event_ = now_ + kMonochromeLine;
  }
}

void Board::run_disks() {
  disks_.run_to(now_);
  dma_.set_dreq(kDisketteChannel, disks_.data_request());
  pic_.set_request(kDiskette, disks_.interrupt());
  if (disks_.take_hard_disk_change()) {
    attach_fixed_disks();
  }
}

void Board::attach_fixed_disks() {
  if (fixed_disk_) {
    devices::DiskImage* disk = disks_.hard_disk(0);
    fixed_disk_->attach(0, disk);
    if (disk != nullptr) {
      fixed_disk_->set_switches(drive_switches(disk->shape()));
    }
    fixed_disk_->attach(1, nullptr);
  }
}

void Board::run_fixed_disk() {
  fixed_disk_->run_to(now_ / kMicrosecond);
  update_fixed_disk_lines();
}

void Board::update_fixed_disk_lines() {
  dma_.set_dreq(kFixedDiskChannel, fixed_disk_->data_request());
  pic_.set_request(kFixedDisk, fixed_disk_->interrupt());
  disks_.set_hard_disk_activity(fixed_disk_->busy(), fixed_disk_->steps_taken());
}

void Board::run_keyboard() {
  if (const int code = keyboard_.receive(now_); code >= 0) {
    scan_code_ = static_cast<std::uint8_t>(code);
    pic_.set_request(kKeyboard, true);
  }
}

void Board::run_serial() {
  const std::int64_t clocks = now_ * kSerialNumerator / kSerialDenominator;
  if (clocks > serial_clocks_) {
    serial_.clock(clocks - serial_clocks_);
    serial_clocks_ = clocks;
  }
  std::uint8_t sent = 0;
  while (serial_.take_sent(sent)) {
    // Nothing listens: the mouse has no receiver.
  }
  if (mouse_ && mouse_->next_event() <= now_) {
    if (const int value = mouse_->send(now_); value >= 0) {
      const bool matched = serial_.divisor() == SerialMouse::kDivisor;
      serial_.receive(static_cast<std::uint8_t>(value), matched ? std::uint8_t{0} : devices::Ins8250::kFramingError);
    }
  }
  update_serial_lines();
}

void Board::update_serial_lines() {
  pic_.set_request(kSerial, serial_.interrupt() && serial_.out2());
  if (mouse_) {
    mouse_->set_power(serial_.request_to_send() && serial_.data_terminal_ready(), now_);
  }
  const std::int64_t clocks = serial_.next_event();
  constexpr std::int64_t kFar = kNever / kSerialDenominator / 2;
  serial_event_ = clocks >= kFar ? kNever : (serial_clocks_ + clocks) * kSerialDenominator / kSerialNumerator + 1;
}

// ---- the coprocessor ----

void Board::escape(std::uint8_t opcode, std::uint8_t modrm, std::uint32_t address, std::uint32_t instruction,
                   std::int64_t time) {
  if (!x87_) {
    return;
  }
  x87_->execute_on_bus(
      opcode, modrm, address, instruction, [&](std::uint32_t at) { return peek(at); },
      [&](std::uint32_t at, std::uint8_t value) { write_memory(at, value, time); });
  coprocessor_busy_ = true;
  coprocessor_event_ = time + x87_->clocks() * kProcessorTicks;
  schedule();
}

// ---- memory ----

std::uint8_t Board::read_memory(std::uint32_t address, std::int64_t time) {
  if (address < ram_.size()) {
    if (address - kKeyBufferPointers < 4) {
      polled_ = true;
    }
    return ram_[address];
  }
  if (address >= kColorMemory && address < kVideoEnd && color_) {
    return color_->read_memory(address, time);
  }
  if (address >= kMonochromeMemory && address < kVideoEnd && monochrome_ && monochrome_->answers(address)) {
    return monochrome_->read_memory(address);
  }
  return address >= kRomStart ? rom_[address - kRomStart] : kOpenBus;
}

void Board::write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  if (address < ram_.size()) {
    ram_[address] = value;
  } else if (address >= kColorMemory && address < kVideoEnd && color_) {
    color_->write_memory(address, value, time);
  } else if (address >= kMonochromeMemory && address < kVideoEnd && monochrome_ && monochrome_->answers(address)) {
    monochrome_->write_memory(address, value, time);
  }
}

std::uint8_t Board::peek(std::uint32_t address) const {
  address &= kAddressSpace - 1;
  if (address < ram_.size()) {
    return ram_[address];
  }
  if (address >= kRomStart) {
    return rom_[address - kRomStart];
  }
  if (color_) {
    return address >= kColorMemory ? color_->peek_memory(address) : kOpenBus;
  }
  return address >= kMonochromeMemory && monochrome_->answers(address) ? monochrome_->read_memory(address) : kOpenBus;
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  write_memory(address & (kAddressSpace - 1), value, now_);
}

int Board::video_wait(std::uint32_t address, std::int64_t cycle_start, std::int64_t cpu_ticks) const {
  std::int64_t ticks = 0;
  if (color_) {
    if (address < kColorMemory) {
      return 0;
    }
    ticks = Cga::wait_dots(cycle_start) * kDotTicks;
  } else if (monochrome_->answers(address)) {
    ticks = Mda::wait_ticks(cycle_start);
  }
  return static_cast<int>((ticks + cpu_ticks - 1) / cpu_ticks);
}

// ---- DMA ----

void Board::after_dma_clock() {
  if (dma_.dack() == kRefresh) {
    dma_.set_dreq(kRefresh, false);
  }
}

std::uint8_t Board::dma_memory_read(int channel, std::uint16_t address) {
  return channel == kRefresh ? kOpenBus : peek(dma_address(channel, address));
}

void Board::dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
  write_memory(dma_address(channel, address), value, now_);
}

std::uint8_t Board::dma_device_read(int channel) {
  std::uint8_t value = kOpenBus;
  if (channel == kDisketteChannel) {
    value = disks_.dma_read();
    dma_.set_dreq(kDisketteChannel, disks_.data_request());
  } else if (channel == kFixedDiskChannel && fixed_disk_) {
    value = fixed_disk_->dma_read(now_ / kMicrosecond);
    update_fixed_disk_lines();
    schedule();
  }
  return value;
}

void Board::dma_device_write(int channel, std::uint8_t value) {
  if (channel == kDisketteChannel) {
    disks_.dma_write(value);
    dma_.set_dreq(kDisketteChannel, disks_.data_request());
  } else if (channel == kFixedDiskChannel && fixed_disk_) {
    fixed_disk_->dma_write(value, now_ / kMicrosecond);
    update_fixed_disk_lines();
    schedule();
  }
}

// The diskette controller drops its request at DACK, whether or not the byte is taken from it.
void Board::dma_verify(int channel) {
  if (channel == kDisketteChannel || channel == kFixedDiskChannel) {
    static_cast<void>(dma_device_read(channel));
  }
}

void Board::dma_end(int channel) {
  if (channel == kDisketteChannel) {
    disks_.terminal_count();
  }
}

// ---- the 8255 ----

// The first block of switches, on as 0: diskettes, the coprocessor, all the system board's memory, the display and how
// many diskette drives.
int Board::switches() const {
  constexpr int kAlwaysBoot = 0x01;
  constexpr int kCoprocessor = 0x02;
  constexpr int kBoardMemory = 0x0C;
  constexpr int kColor80 = 0x20;
  constexpr int kMonochrome = 0x30;
  return kAlwaysBoot | (config_.coprocessor ? kCoprocessor : 0) | kBoardMemory |
         (config_.monochrome ? kMonochrome : kColor80) | (disks_.floppy_drives() - 1) << 6;
}

int Board::ppi_port_a_input() {
  if (config_.model == Model::kPc5150 && (port_b_ & kKeyboardClear) != 0) {
    return switches();
  }
  polled_ = true;
  return scan_code_;
}

void Board::ppi_port_b_output(int value) {
  port_b_ = static_cast<std::uint8_t>(value);
  timer_.gate(2, (value & kSpeakerGate) != 0);
  update_speaker();
  if (Cassette* cassette = disks_.cassette(); cassette != nullptr) {
    cassette->set_motor((value & kCassetteMotorOff) == 0, now_);
  }
  keyboard_.set_clock((value & kKeyboardClock) != 0, now_);
  if ((value & kKeyboardClear) != 0) {
    scan_code_ = 0;
    pic_.set_request(kKeyboard, false);
    keyboard_.set_ready(false, now_);
  } else if (scan_code_ == 0) {
    keyboard_.set_ready(true, now_);
  }
}

int Board::ppi_port_c_pins() {
  const bool timer = timer_.output(2);
  int value = timer ? 0x20 : 0;
  if (config_.model == Model::kPc5150) {
    // With its motor off the cassette's output comes back in.
    Cassette& cassette = *disks_.cassette();
    value |= (cassette.motor() ? cassette.input(now_) : timer) ? 0x10 : 0;
    // The second block of switches: memory on cards, in 32 KB pieces above the system board's 64 KB.
    const int pieces = static_cast<int>(ram_.size() >> 15) - 2;
    value |= (port_b_ & kMemorySwitches) != 0 ? pieces & 15 : pieces >> 4 & 1;
  } else {
    value |= (port_b_ & kHighSwitches) != 0 ? switches() >> 4 : switches() & 15;
  }
  return value;
}

// ---- ports ----

std::uint8_t Board::read_parallel(int port) const {
  switch (port) {
  case 0:
    return printer_data_;
  case 1:
    return kPrinterReady;
  case 2:
    return static_cast<std::uint8_t>(printer_control_ | 0xE0);
  default:
    return kOpenBus;
  }
}

void Board::write_parallel(int port, std::uint8_t value) {
  if (port == 0) {
    printer_data_ = value;
    return;
  }
  if (port != 2) {
    return;
  }
  const bool strobed = (value & kStrobe) != 0 && (printer_control_ & kStrobe) == 0;
  printer_control_ = value & 0x1F;
  if (strobed) {
    if (printed_.size() < kMostPrinted) {
      printed_.push_back(printer_data_);
    }
    if ((value & kPrinterInterrupt) != 0) {
      pic_.set_request(kPrinter, true);
      printer_event_ = now_ + kAcknowledgeTime;
    }
  }
}

// The cards and the system board look at ten lines of the address.
std::uint8_t Board::read_port(std::uint16_t port, std::int64_t time) {
  now_ = time;
  port &= 0x3FF;
  std::uint8_t value = kOpenBus;
  if (port < 0x20) {
    value = dma_.read(port & 15);
  } else if (port < 0x40) {
    value = pic_.read(port & 1);
  } else if (port < 0x60) {
    value = timer_.read(port & 3);
  } else if (port < 0x80) {
    value = static_cast<std::uint8_t>(ppi_.read(port & 3));
  } else if (port >= 0x200 && port < 0x210) {
    polled_ = true;
    value = game_port_.read(time);
  } else if (fixed_disk_ && port >= 0x320 && port < 0x324) {
    run_fixed_disk();
    value = fixed_disk_->read(port & 3, time / kMicrosecond);
    update_fixed_disk_lines();
  } else if (port >= 0x378 && port < 0x37C && color_) {
    value = read_parallel(port & 3);
  } else if (port >= 0x3B0 && port < 0x3C0 && monochrome_) {
    if (port >= 0x3BC) {
      value = read_parallel(port & 3);
    } else {
      monochrome_->run_to(time);
      value = monochrome_->read_port(port & 15);
    }
  } else if (port >= 0x3D0 && port < 0x3E0 && color_) {
    color_->run_to(time);
    value = color_->read_port(port & 15);
  } else if (port >= 0x3F0 && port < 0x3F8) {
    value = disks_.read_port(port & 7, time);
    run_disks();
  } else if (port >= 0x3F8) {
    run_serial();
    value = serial_.read(port & 7);
    update_serial_lines();
  } else {
    return value;
  }
  schedule();
  return value;
}

void Board::write_port(std::uint16_t port, std::uint8_t value, std::int64_t time) {
  now_ = time;
  port &= 0x3FF;
  if (port < 0x20) {
    dma_.write(port & 15, value);
  } else if (port < 0x40) {
    pic_.write(port & 1, value);
  } else if (port < 0x60) {
    // The write ends too close to the timer's clock for its next edge to load the count; on a real machine it always
    // comes one edge late (MartyPC's finding, and Area 5150's last part needs it).
    timer_.write(port & 3, value, true);
    timer_output_event_ = std::min(timer_output_event_, now_ + kTimerOutputDelay);
    update_speaker();
  } else if (port < 0x80) {
    ppi_.write(port & 3, value);
  } else if (port < 0xA0) {
    // 81h is channel 2's, 82h channel 3's, and 83h serves channels 0 and 1.
    constexpr std::array<std::size_t, 4> kChannels{0, 2, 3, 1};
    const std::size_t channel = kChannels[port & 3];
    pages_[channel] = value & 15;
  } else if (port < 0xC0) {
    nmi_mask_ = value;
  } else if (port >= 0x200 && port < 0x210) {
    game_port_.trigger(time);
  } else if (fixed_disk_ && port >= 0x320 && port < 0x324) {
    run_fixed_disk();
    fixed_disk_->write(port & 3, value, time / kMicrosecond);
    update_fixed_disk_lines();
  } else if (port >= 0x378 && port < 0x37C && color_) {
    write_parallel(port & 3, value);
  } else if (port >= 0x3B0 && port < 0x3C0 && monochrome_) {
    if (port >= 0x3BC && port < 0x3BF) {
      write_parallel(port & 3, value);
    } else {
      monochrome_->run_to(time);
      monochrome_->write_port(port & 15, value);
    }
  } else if (port >= 0x3D0 && port < 0x3E0 && color_) {
    color_->run_to(time);
    color_->write_port(port & 15, value);
  } else if (port >= 0x3F0 && port < 0x3F8) {
    disks_.write_port(port & 7, value, time);
    run_disks();
  } else if (port >= 0x3F8) {
    run_serial();
    serial_.write(port & 7, value);
    update_serial_lines();
  } else {
    return;
  }
  schedule();
}

// ---- the frame ----

void Board::begin_frame() {
  polled_ = false;
  printed_.clear();
}

void Board::end_frame(std::int64_t time) {
  now_ = time;
  samples_ = synth_.end_frame(static_cast<std::uint32_t>(timer_ticks_));
  timer_ticks_ = 0;
}

Rational Board::refresh_rate() const {
  if (monochrome_) {
    return {16'257'000, 882 * 370};
  }
  return {157'500'000, 11 * 912 * 262};
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("board", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("now", now_);
    archive.sync("timer_event", timer_event_);
    archive.sync("timer_output_event", timer_output_event_);
    archive.sync("refresh_clock", refresh_clock_);
    archive.sync("video_event", video_event_);
    archive.sync("serial_event", serial_event_);
    archive.sync("serial_clocks", serial_clocks_);
    archive.sync("coprocessor_event", coprocessor_event_);
    archive.sync("printer_event", printer_event_);
    archive.sync("coprocessor_busy", coprocessor_busy_);
    archive.sync_array("pages", std::span(pages_));
    archive.sync("nmi_mask", nmi_mask_);
    archive.sync("port_b", port_b_);
    archive.sync("scan_code", scan_code_);
    archive.sync("printer_data", printer_data_);
    archive.sync("printer_control", printer_control_);
    archive.sync("timer_ticks", timer_ticks_);
    archive.sync("speaker", speaker_);
    dma_.sync_state(archive);
    timer_.sync_state(archive);
    pic_.sync_state(archive);
    ppi_.sync_state(archive);
    serial_.sync_state(archive);
    if (x87_) {
      x87_->sync_state(archive);
    }
    keyboard_.sync_state(archive);
    game_port_.sync_state(archive);
    if (mouse_) {
      mouse_->sync_state(archive);
    }
    disks_.sync_state(archive);
    if (fixed_disk_) {
      fixed_disk_->sync_state(archive);
    }
    if (color_) {
      color_->sync_state(archive);
    } else {
      monochrome_->sync_state(archive);
    }
    synth_.sync_state(archive);
  });
  if (archive.is_reading()) {
    (void)disks_.take_hard_disk_change();
    attach_fixed_disks();
    schedule();
  }
}

} // namespace vitrine::cores::ibmpc
