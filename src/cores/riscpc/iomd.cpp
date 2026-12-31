// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/iomd.h"

#include <algorithm>
#include <span>

#include "common/least.h"

namespace vitrine::cores::riscpc {
namespace {

// The registers, as offsets from &03200000 (Functional Specification, chapter 5).
constexpr std::uint32_t kPort = 0x00;
constexpr std::uint32_t kKeyboardData = 0x04;
constexpr std::uint32_t kKeyboardControl = 0x08;
constexpr std::uint32_t kLines = 0x0C;
constexpr std::uint32_t kStatusA = 0x10;
constexpr std::uint32_t kRequestA = 0x14;
constexpr std::uint32_t kMaskA = 0x18;
constexpr std::uint32_t kSuspend = 0x1C;
constexpr std::uint32_t kStatusB = 0x20;
constexpr std::uint32_t kRequestB = 0x24;
constexpr std::uint32_t kMaskB = 0x28;
constexpr std::uint32_t kStop = 0x2C;
constexpr std::uint32_t kStatusFiq = 0x30;
constexpr std::uint32_t kRequestFiq = 0x34;
constexpr std::uint32_t kMaskFiq = 0x38;
constexpr std::uint32_t kClockControl = 0x3C;
constexpr std::uint32_t kTimer0Low = 0x40;
constexpr std::uint32_t kTimer1Low = 0x50;
constexpr std::uint32_t kStatusC = 0x60;
constexpr std::uint32_t kRequestC = 0x64;
constexpr std::uint32_t kMaskC = 0x68;
constexpr std::uint32_t kStatusD = 0x70;
constexpr std::uint32_t kRequestD = 0x74;
constexpr std::uint32_t kMaskD = 0x78;
constexpr std::uint32_t kRomControl0 = 0x80;
constexpr std::uint32_t kRomControl1 = 0x84;
constexpr std::uint32_t kDramControl = 0x88;
constexpr std::uint32_t kRefresh = 0x8C;
constexpr std::uint32_t kIdLow = 0x94;
constexpr std::uint32_t kIdHigh = 0x98;
constexpr std::uint32_t kVersion = 0x9C;
constexpr std::uint32_t kMouseX = 0xA0;
constexpr std::uint32_t kMouseY = 0xA4;
constexpr std::uint32_t kMouseData = 0xA8;
constexpr std::uint32_t kMouseControl = 0xAC;
constexpr std::uint32_t kSoundFirst = 0x180;
constexpr std::uint32_t kSoundControl = 0x190;
constexpr std::uint32_t kSoundStatus = 0x194;
constexpr std::uint32_t kCursorCurrent = 0x1C0;
constexpr std::uint32_t kCursorInit = 0x1C4;
constexpr std::uint32_t kVideoCurrent = 0x1D0;
constexpr std::uint32_t kVideoEnd = 0x1D4;
constexpr std::uint32_t kVideoStart = 0x1D8;
constexpr std::uint32_t kVideoInit = 0x1DC;
constexpr std::uint32_t kVideoControl = 0x1E0;
constexpr std::uint32_t kDmaStatus = 0x1F0;
constexpr std::uint32_t kDmaRequest = 0x1F4;
constexpr std::uint32_t kDmaMask = 0x1F8;

constexpr std::uint8_t kEdgesOfA = 0x7F; // those that a write to the request register forgets
constexpr std::uint8_t kSoundDma = 0x10;
constexpr std::uint8_t kOverrun = 4;
constexpr std::uint8_t kInterrupt = 2;
constexpr std::uint8_t kBufferB = 1;

} // namespace

// ---- The keyboard's port --------------------------------------------------------------------------------------------

std::uint8_t SerialPort::read_data() {
  full_ = false;
  return received_;
}

void SerialPort::write_data(std::uint8_t value, std::int64_t time) {
  if (enabled()) {
    sending_ = value;
    departure_ = time + kByteTime;
  }
}

std::uint8_t SerialPort::status() const {
  // Transmitter empty and busy, receiver full and busy, enabled, parity, and the two lines.
  int parity = received_;
  parity ^= parity >> 4;
  parity ^= parity >> 2;
  parity ^= parity >> 1;
  const bool sending = departure_ != kNever;
  return static_cast<std::uint8_t>((sending ? 0x40 : 0x80) | (full_ ? 0x20 : 0) | (receiving_ ? 0x10 : 0) |
                                   (control_ & 0x08) | ((parity & 1) == 0 ? 0x04 : 0) |
                                   ((control_ & 0x02) == 0 ? 0x02 : 0) | ((control_ & 0x01) == 0 ? 0x01 : 0));
}

void SerialPort::write_control(std::uint8_t value) {
  control_ = value & 0x0B;
  if (!enabled()) {
    receiving_ = false;
    full_ = false;
    arrival_ = kNever;
    departure_ = kNever;
  }
}

void SerialPort::receive(std::uint8_t value, std::int64_t time) {
  receiving_ = true;
  arriving_ = value;
  arrival_ = time + kByteTime;
}

std::optional<std::uint8_t> SerialPort::take_sent() {
  if (!sent_) {
    return std::nullopt;
  }
  sent_ = false;
  return sending_;
}

void SerialPort::run_to(std::int64_t time) {
  if (arrival_ <= time) {
    received_ = arriving_;
    full_ = true;
    receiving_ = false;
    arrival_ = kNever;
  }
  if (departure_ <= time) {
    sent_ = true;
    departure_ = kNever;
  }
}

void SerialPort::sync_state(emu::StateArchive& archive) {
  archive.sync("Control", control_);
  archive.sync("Received", received_);
  archive.sync("Arriving", arriving_);
  archive.sync("Sending", sending_);
  archive.sync("Receiving", receiving_);
  archive.sync("Full", full_);
  archive.sync("Sent", sent_);
  archive.sync("Arrival", arrival_);
  archive.sync("Departure", departure_);
}

// ---- Interrupts, timers and the rest --------------------------------------------------------------------------------

void Iomd::reset(std::int64_t time) {
  const Kind kind = kind_;
  *this = Iomd();
  kind_ = kind;
  status_a_ = kPowerOn;
  rom_control_.fill(kind_ == Kind::kIomd ? 0x00 : 0x40);
  for (Timer& timer : timers_) {
    timer.zero = time + 0x10000 * kTimerTick;
  }
}

bool Iomd::irq() const {
  const std::uint8_t dma = (sound_status_ & kInterrupt) != 0 ? kSoundDma : 0;
  return ((status_a_ | kAlways) & mask_a_) != 0 || (status_b_ & mask_b_) != 0 || (status_d_ & mask_d_) != 0 ||
         (dma & dma_mask_) != 0;
}

void Iomd::update_serial() {
  set_level_b(kKeyboardReceived, keyboard_.receive_interrupt());
  set_level_b(kKeyboardSent, keyboard_.transmit_interrupt());
  if (kind_ != Kind::kIomd) {
    status_d_ = static_cast<std::uint8_t>((status_d_ & ~3) | (mouse_.receive_interrupt() ? 1 : 0) |
                                          (mouse_.transmit_interrupt() ? 2 : 0));
  }
}

void Iomd::set_flyback(bool on) {
  if (on && !flyback_) {
    trigger_a(kFlyback);
    video_current_ = video_init_;
    cursor_current_ = cursor_init_;
  }
  flyback_ = on;
}

std::int64_t Iomd::next_event() const {
  return least(timers_[0].zero, timers_[1].zero, keyboard_.next_event(), mouse_.next_event());
}

void Iomd::run_to(std::int64_t time) {
  for (std::size_t i = 0; i < timers_.size(); ++i) {
    Timer& timer = timers_[i];
    while (timer.zero <= time) {
      timer.period = timer.reload;
      timer.zero += (std::int64_t{timer.period} + 1) * kTimerTick;
      trigger_a(i == 0 ? kTimer0 : kTimer1);
    }
  }
  if (keyboard_.next_event() <= time || mouse_.next_event() <= time) {
    keyboard_.run_to(time);
    mouse_.run_to(time);
    update_serial();
  }
}

std::uint32_t Iomd::read_timer(const Timer& timer, std::uint32_t reg) const {
  return reg == 0 ? timer.latched & 0xFFu : reg == 4 ? timer.latched >> 8 : 0u;
}

void Iomd::write_timer(Timer& timer, std::uint32_t reg, std::uint8_t value, std::int64_t time) {
  switch (reg) {
  case 0x0:
    timer.reload = static_cast<std::uint16_t>((timer.reload & 0xFF00) | value);
    break;
  case 0x4:
    timer.reload = static_cast<std::uint16_t>((timer.reload & 0x00FF) | value << 8);
    break;
  case 0x8: // GO
    timer.period = timer.reload;
    timer.zero = time + (std::int64_t{timer.period} + 1) * kTimerTick;
    break;
  default: // LATCH
    timer.latched = static_cast<std::uint16_t>((timer.zero - time) / kTimerTick);
    break;
  }
}

std::uint32_t Iomd::read(std::uint32_t offset, std::int64_t time) {
  run_to(time);
  offset &= 0x1FC;
  if (offset >= kTimer0Low && offset < kStatusC) {
    return read_timer(timers_[offset >> 4 & 1], offset & 0xC);
  }
  switch (offset) {
  case kPort:
    return (flyback_ ? 0x80u : 0u) | (index_ ? 0u : 0x40u) | 0x34u | (port_ & 0x08u) | (port_ & 0x02u) |
           (i2c_data_ && (port_ & 1) != 0 ? 1u : 0u);
  case kKeyboardData: {
    polled_ = true;
    const std::uint8_t value = keyboard_.read_data();
    update_serial();
    return value;
  }
  case kKeyboardControl:
    return keyboard_.status();
  case kLines:
    return kind_ == Kind::kIomd ? 0xFF : lines_;
  case kStatusA:
    return status_a_ | kAlways;
  case kRequestA:
    return (status_a_ | kAlways) & mask_a_;
  case kMaskA:
    return mask_a_;
  case kStatusB:
    return status_b_;
  case kRequestB:
    return status_b_ & mask_b_;
  case kMaskB:
    return mask_b_;
  case kStatusFiq:
    return status_fiq_ | kAlways;
  case kRequestFiq:
    return (status_fiq_ | kAlways) & mask_fiq_;
  case kMaskFiq:
    return mask_fiq_;
  case kClockControl:
    return clock_control_;
  case kStatusC:
  case kRequestC:
    return 0;
  case kMaskC:
    return mask_c_;
  case kStatusD:
    return status_d_ | 0x18u;
  case kRequestD:
    return status_d_ & mask_d_;
  case kMaskD:
    return mask_d_;
  case kRomControl0:
    return rom_control_[0];
  case kRomControl1:
    return rom_control_[1];
  case kDramControl:
    return dram_control_;
  case kRefresh:
    return refresh_;
  case kIdLow:
    return kind_ == Kind::kIomd ? 0xE7 : kind_ == Kind::kArm7500 ? 0x98 : 0x7C;
  case kIdHigh:
    return kind_ == Kind::kIomd ? 0xD4 : kind_ == Kind::kArm7500 ? 0x5B : 0xAA;
  case kVersion:
    return kind_ == Kind::kIomd ? 1 : 0;
  case kMouseX:
    polled_ = true;
    return mouse_x_;
  case kMouseY:
    return mouse_y_;
  case kMouseData: {
    const std::uint8_t value = mouse_.read_data();
    update_serial();
    return value;
  }
  case kMouseControl:
    return mouse_.status();
  case kSoundControl:
    return sound_control_;
  case kSoundStatus:
    return sound_status_;
  case kCursorCurrent:
    return cursor_current_;
  case kCursorInit:
    return cursor_init_;
  case kVideoCurrent:
    return video_current_ | video_current_low_;
  case kVideoEnd:
    return video_end_;
  case kVideoStart:
    return video_start_ | video_start_low_;
  case kVideoInit:
    return video_init_;
  case kVideoControl:
    return video_control_ | 0x40u;
  case kDmaStatus:
    return (sound_status_ & kInterrupt) != 0 ? kSoundDma : 0u;
  case kDmaRequest:
    return ((sound_status_ & kInterrupt) != 0 ? kSoundDma : 0u) & dma_mask_;
  case kDmaMask:
    return dma_mask_;
  default:
    if (offset >= kSoundFirst && offset < kSoundControl) {
      const Buffer& buffer = sound_[offset >> 3 & 1];
      return (offset & 4) == 0 ? buffer.current : buffer.end | (buffer.stop ? 0x80000000u : 0u);
    }
    return others_[offset >> 2];
  }
}

void Iomd::write(std::uint32_t offset, std::uint32_t value, std::int64_t time) {
  run_to(time);
  offset &= 0x1FC;
  const auto byte = static_cast<std::uint8_t>(value);
  if (offset >= kTimer0Low && offset < kStatusC) {
    write_timer(timers_[offset >> 4 & 1], offset & 0xC, byte, time);
    return;
  }
  switch (offset) {
  case kPort:
    port_ = byte;
    break;
  case kKeyboardData:
    keyboard_.write_data(byte, time);
    update_serial();
    break;
  case kKeyboardControl:
    keyboard_.write_control(byte);
    update_serial();
    break;
  case kLines:
    lines_ = byte;
    break;
  case kRequestA:
    status_a_ = static_cast<std::uint8_t>(status_a_ & ~(byte & kEdgesOfA));
    break;
  case kMaskA:
    mask_a_ = byte;
    break;
  case kMaskB:
    mask_b_ = byte;
    break;
  case kMaskFiq:
    mask_fiq_ = byte;
    break;
  case kClockControl:
    clock_control_ = byte & 7;
    break;
  case kMaskC:
    mask_c_ = byte;
    break;
  case kRequestD:
    status_d_ = static_cast<std::uint8_t>(status_d_ & ~(byte & 0x18));
    break;
  case kMaskD:
    mask_d_ = byte;
    break;
  case kRomControl0:
    rom_control_[0] = byte;
    break;
  case kRomControl1:
    rom_control_[1] = byte;
    break;
  case kDramControl:
    dram_control_ = byte;
    break;
  case kRefresh:
    refresh_ = byte;
    break;
  case kMouseX:
    mouse_x_ = static_cast<std::uint16_t>(value);
    break;
  case kMouseY:
    mouse_y_ = static_cast<std::uint16_t>(value);
    break;
  case kMouseData:
    mouse_.write_data(byte, time);
    update_serial();
    break;
  case kMouseControl:
    mouse_.write_control(byte);
    update_serial();
    break;
  case kSoundControl:
    sound_control_ = byte & 0x7F;
    if ((byte & 0x80) != 0) {
      sound_status_ = kOverrun | kInterrupt;
    }
    break;
  case kCursorCurrent:
    cursor_current_ = value & kPhysical;
    break;
  case kCursorInit:
    cursor_init_ = value & kPhysical;
    break;
  case kVideoCurrent:
    video_current_ = value & kPhysical;
    video_current_low_ = value & 0xF;
    break;
  case kVideoEnd:
    video_end_ = value & 0x00FFFFF0;
    break;
  case kVideoStart:
    video_start_ = value & kPhysical;
    video_start_low_ = value & 0xF;
    break;
  case kVideoInit:
    video_init_ = value & kPhysical;
    break;
  case kVideoControl:
    video_control_ = byte;
    break;
  case kDmaMask:
    dma_mask_ = byte;
    break;
  case kSuspend: // stops the processor until an interrupt: here it runs on
  case kStop:
    break;
  default:
    if (offset >= kSoundFirst && offset < kSoundControl) {
      write_sound(offset, value);
    } else {
      others_[offset >> 2] = byte;
    }
    break;
  }
}

// ---- DMA ------------------------------------------------------------------------------------------------------------

std::uint32_t Iomd::video_run() const {
  // The end is the last transfer's address, of which only these bits are compared.
  const std::uint32_t unit = video_from_dram() ? 16 : std::max(video_control_ & 0x1Fu, 1u) * 256;
  const std::uint32_t end = (video_end_ & ~(unit - 1)) + unit;
  return ((end - video_current_ - 1) & 0x00FFFFFF) + 1;
}

void Iomd::video_advance(std::uint32_t bytes) {
  if (bytes >= video_run()) {
    video_current_ = video_start_;
  } else {
    video_current_ += bytes;
  }
}

// Figure 4.8a: the write to a buffer's end is what moves the state on.
void Iomd::write_sound(std::uint32_t offset, std::uint32_t value) {
  const std::uint8_t which = offset >> 3 & 1;
  Buffer& buffer = sound_[which];
  if ((offset & 4) == 0) {
    buffer.current = value & kPhysical;
    return;
  }
  buffer.end = value & 0xFF0;
  buffer.stop = (value & 0x80000000) != 0;
  const std::uint8_t active = sound_status_ & kBufferB;
  if ((sound_status_ & kOverrun) != 0) {
    if (which == active) {
      sound_status_ = kInterrupt | active;
    }
  } else if (which != active) {
    sound_status_ = active;
  }
}

std::optional<std::uint32_t> Iomd::sound_fetch() {
  if ((sound_control_ & 0x20) == 0 || (sound_status_ & kOverrun) != 0) {
    return std::nullopt;
  }
  const std::uint8_t active = sound_status_ & kBufferB;
  Buffer& buffer = sound_[active];
  const std::uint32_t address = buffer.current;
  const std::uint32_t offset = address & 0xFF0;
  buffer.current = (address & ~0xFFFu) | ((offset + 16) & 0xFF0);
  if (offset == buffer.end) {
    const std::uint8_t other = active ^ kBufferB;
    const bool ready = (sound_status_ & kInterrupt) == 0 && !buffer.stop;
    sound_status_ = static_cast<std::uint8_t>(kInterrupt | other | (ready ? 0 : kOverrun));
  }
  return address;
}

void Iomd::sync_state(emu::StateArchive& archive) {
  archive.section("IOMD", 1, [&] {
    archive.sync("Port", port_);
    archive.sync("Lines", lines_);
    archive.sync("StatusA", status_a_);
    archive.sync("MaskA", mask_a_);
    archive.sync("StatusB", status_b_);
    archive.sync("MaskB", mask_b_);
    archive.sync("StatusFiq", status_fiq_);
    archive.sync("MaskFiq", mask_fiq_);
    archive.sync("MaskC", mask_c_);
    archive.sync("StatusD", status_d_);
    archive.sync("MaskD", mask_d_);
    archive.sync("DmaMask", dma_mask_);
    for (Timer& timer : timers_) {
      archive.sync("Reload", timer.reload);
      archive.sync("Period", timer.period);
      archive.sync("Latched", timer.latched);
      archive.sync("Zero", timer.zero);
    }
    keyboard_.sync_state(archive);
    mouse_.sync_state(archive);
    archive.sync("Flyback", flyback_);
    archive.sync("Index", index_);
    archive.sync("I2cData", i2c_data_);
    archive.sync("Polled", polled_);
    archive.sync("MouseX", mouse_x_);
    archive.sync("MouseY", mouse_y_);
    archive.sync_array("RomControl", std::span(rom_control_));
    archive.sync("DramControl", dram_control_);
    archive.sync("Refresh", refresh_);
    archive.sync("ClockControl", clock_control_);
    archive.sync_array("Others", std::span(others_));
    archive.sync("CursorInit", cursor_init_);
    archive.sync("CursorCurrent", cursor_current_);
    archive.sync("VideoCurrent", video_current_);
    archive.sync("VideoEnd", video_end_);
    archive.sync("VideoStart", video_start_);
    archive.sync("VideoCurrentLow", video_current_low_);
    archive.sync("VideoStartLow", video_start_low_);
    archive.sync("VideoInit", video_init_);
    archive.sync("VideoControl", video_control_);
    for (Buffer& buffer : sound_) {
      archive.sync("Current", buffer.current);
      archive.sync("End", buffer.end);
      archive.sync("Stop", buffer.stop);
    }
    archive.sync("SoundControl", sound_control_);
    archive.sync("SoundStatus", sound_status_);
  });
}

} // namespace vitrine::cores::riscpc
