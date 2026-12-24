// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z88/blink.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace vitrine::cores::z88 {
namespace {

// INT and STA, port B1; ACK, port B6
constexpr std::uint8_t kKeyWait = 0x80;  // INT: a read of the keyboard snoozes
constexpr std::uint8_t kFlapOpen = 0x80; // STA
constexpr std::uint8_t kFlap = 0x20;
constexpr std::uint8_t kSerial = 0x10;
constexpr std::uint8_t kKey = 0x04;
constexpr std::uint8_t kTimeEnable = 0x02; // INT
constexpr std::uint8_t kGlobal = 0x01;     // INT
constexpr std::uint8_t kTime = 0x01;       // STA
constexpr std::uint8_t kLatched = 0x6C;    // STA's bits an acknowledgement clears

// TSTA, TMK and TACK
constexpr std::uint8_t kMinute = 0x04;
constexpr std::uint8_t kSecond = 0x02;
constexpr std::uint8_t kTick = 0x01;
constexpr std::uint8_t kClockBits = kMinute | kSecond | kTick;

// RXC, port E2
constexpr std::uint8_t kShortWord = 0x80;
constexpr std::uint8_t kLoopback = 0x40;
constexpr std::uint8_t kUartReset = 0x20;
constexpr std::uint8_t kAutoRts = 0x10;
constexpr std::uint8_t kInvertRts = 0x08;
// RXE, port E1
constexpr std::uint8_t kLineHigh = 0x10;
constexpr std::uint8_t kParityBit = 0x02;
// TXC, port E4
constexpr std::uint8_t kCarrierLow = 0x40;
constexpr std::uint8_t kClearLow = 0x20;
constexpr std::uint8_t kAutoTransmit = 0x10;
constexpr std::uint8_t kInvertTx = 0x08;
constexpr std::uint8_t kBaud = 0x07;
// UIT, UMK and UAK
constexpr std::uint8_t kShiftFull = 0x80;
constexpr std::uint8_t kCarrierMoved = 0x40;
constexpr std::uint8_t kClearMoved = 0x20;
constexpr std::uint8_t kTransmitEmpty = 0x10;
constexpr std::uint8_t kReceiveFull = 0x04;
constexpr std::uint8_t kCarrier = 0x02;
constexpr std::uint8_t kClear = 0x01;
constexpr std::uint8_t kSerialInterrupts = kCarrierMoved | kClearMoved | kTransmitEmpty | kReceiveFull;

constexpr std::uint8_t k9600Baud = 0x05;

constexpr std::array<std::uint8_t, Blink::kClockBytes> kCounterLimits{200, 60, 0, 0, 32}; // 0: all 256
constexpr std::uint8_t kMinuteAtSecond = 32; // the minute's interrupt comes from the seconds' sixth bit

constexpr int kFlashHalfPeriod = 100; // of 5 ms: the display's flash is once a second

// 75, 300, 600, 1200, 2400, 9600, 19200 and 38400 baud, as cycles of the crystal.
constexpr std::array<int, 8> kBitCycles{1 << 17, 1 << 15, 1 << 14, 1 << 13, 1 << 12, 1 << 10, 1 << 9, 1 << 8};
constexpr int kCrystalPerCycle = 3;

// EPR's delay (4.88 us, 312.5 us, 2.5 ms, 10 ms) and the porch before and after it, at least 2.4 us.
constexpr std::array<int, 4> kProgramDelays{16, 1024, 8192, 32768};
constexpr int kPorchCycles = 8;
constexpr int kOverprogramFactor = 3;

} // namespace

void Blink::power_on() {
  time_ = {};
  clock_left_ = kCyclesPer5Ms;
  flash_left_ = kFlashHalfPeriod;
  flash_ = false;
  status_ = static_cast<std::uint8_t>(status_ & kFlapOpen);
  serial_status_ = static_cast<std::uint8_t>(serial_status_ & (kCarrier | kClear));
  reset();
}

void Blink::reset() {
  banks_ = {};
  screen_ = {};
  command_ = 0;
  enabled_ = 0;
  status_ = static_cast<std::uint8_t>(status_ & kFlapOpen);
  program_ = 0;
  clock_status_ = 0;
  clock_mask_ = kClockBits;
  power_ = Power::Awake;
  receive_control_ = kShortWord | k9600Baud;
  transmit_control_ = kCarrierLow | kClearLow | k9600Baud;
  serial_mask_ = 0;
  serial_status_ = static_cast<std::uint8_t>((serial_status_ & (kCarrier | kClear)) | kTransmitEmpty);
  received_ = 0;
  received_next_ = 0;
  transmit_full_ = false;
  sending_ = false;
  line_ = true;
  update_speaker();
  update_interrupt();
}

std::uint8_t Blink::read(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port);
  switch (low) {
  case 0xB1: {
    std::uint8_t status = status_;
    if ((enabled_ & kTimeEnable) != 0 && clock_status_ != 0) {
      status |= kTime;
    }
    if ((enabled_ & kSerial) != 0 && (serial_status_ & serial_mask_ & kSerialInterrupts) != 0) {
      status |= kSerial;
    }
    return status;
  }
  case 0xB2: {
    const auto rows = static_cast<std::uint8_t>(port >> 8);
    const std::uint8_t columns = pins_.keys(rows);
    if ((enabled_ & kKeyWait) != 0 && columns == 0xFF && !interrupt_) {
      power_ = Power::Snooze;
      waiting_rows_ = rows;
    }
    return columns;
  }
  case 0xB5:
    return clock_status_;
  case 0xD0:
  case 0xD1:
  case 0xD2:
  case 0xD3:
  case 0xD4:
    return time_[low & 7];
  case 0xE0: {
    const std::uint8_t value = received_;
    if ((serial_status_ & kShiftFull) != 0) {
      received_ = received_next_;
      serial_status_ = static_cast<std::uint8_t>(serial_status_ & ~kShiftFull);
    } else {
      serial_status_ = static_cast<std::uint8_t>(serial_status_ & ~kReceiveFull);
    }
    update_interrupt();
    return value;
  }
  case 0xE1: {
    // A short word's last data bit is also the parity's; a long one's is its first stop bit.
    const bool parity = (receive_control_ & kShortWord) == 0 || (received_ & 0x80) != 0;
    return static_cast<std::uint8_t>(kLineHigh | (parity ? kParityBit : 0));
  }
  case 0xE5:
    return serial_status_;
  default:
    return 0xFF;
  }
}

void Blink::write(std::uint16_t port, std::uint8_t value) {
  const auto low = static_cast<std::uint8_t>(port);
  switch (low) {
  case 0x70:
  case 0x71:
  case 0x72:
  case 0x73:
  case 0x74:
    screen_[low & 7] = static_cast<std::uint16_t>((port & 0xFF00) | value);
    break;
  case 0xB0:
    command_ = value;
    if ((value & kResetClock) != 0) {
      time_ = {};
    }
    update_speaker();
    break;
  case 0xB1:
    enabled_ = value;
    break;
  case 0xB3:
    program_ = value;
    break;
  case 0xB4:
    clock_status_ = static_cast<std::uint8_t>(clock_status_ & ~value);
    break;
  case 0xB5:
    clock_mask_ = static_cast<std::uint8_t>(value & kClockBits);
    break;
  case 0xB6:
    status_ = static_cast<std::uint8_t>(status_ & ~(value & kLatched));
    break;
  case 0xD0:
  case 0xD1:
  case 0xD2:
  case 0xD3:
    banks_[low & 3] = value;
    break;
  case 0xE2:
    receive_control_ = value;
    if ((value & kUartReset) != 0) {
      serial_status_ = static_cast<std::uint8_t>((serial_status_ & (kCarrier | kClear)) | kTransmitEmpty);
      transmit_full_ = false;
      sending_ = false;
    }
    break;
  case 0xE3:
    transmit_data_ = static_cast<std::uint16_t>((port & 0x0700) | value); // the start and stop bits from A8 to A10
    transmit_full_ = true;
    serial_status_ = static_cast<std::uint8_t>(serial_status_ & ~kTransmitEmpty);
    load_transmitter();
    break;
  case 0xE4:
    transmit_control_ = value;
    if (!sending_) {
      set_line(true);
    }
    load_transmitter();
    break;
  case 0xE5:
    serial_mask_ = value;
    break;
  case 0xE6:
    serial_status_ = static_cast<std::uint8_t>(serial_status_ & ~(value & (kCarrierMoved | kClearMoved)));
    break;
  default:
    break;
  }
  update_interrupt();
}

// ---- stopping and waking ----

void Blink::enter_coma(std::uint8_t rows) {
  if (!interrupt_) {
    power_ = Power::Coma;
    waiting_rows_ = rows;
  }
}

void Blink::keys_moved() {
  if (power_ == Power::Awake || pins_.keys(waiting_rows_) == 0xFF) {
    return;
  }
  if (power_ == Power::Coma && (enabled_ & (kKey | kKeyWait)) != (kKey | kKeyWait)) {
    return;
  }
  status_ |= kKey;
  power_ = Power::Awake;
  update_interrupt();
}

void Blink::set_flap(bool open) {
  const bool was_open = (status_ & kFlapOpen) != 0;
  if (open && !was_open) {
    status_ |= kFlapOpen | kFlap;
  } else if (!open) {
    status_ = static_cast<std::uint8_t>(status_ & ~kFlapOpen);
  }
  update_interrupt();
}

void Blink::update_interrupt() {
  bool any = (enabled_ & status_ & kLatched) != 0;
  // An open flap holds the clock's interrupts back: the system only waits for it to close.
  any = any || ((enabled_ & kTimeEnable) != 0 && clock_status_ != 0 && (status_ & kFlapOpen) == 0);
  any = any || ((enabled_ & kSerial) != 0 && (serial_status_ & serial_mask_ & kSerialInterrupts) != 0);
  interrupt_ = any && (enabled_ & kGlobal) != 0;
  if (interrupt_) {
    power_ = Power::Awake;
  }
}

// ---- the real-time clock ----

void Blink::five_milliseconds() {
  if (--flash_left_ <= 0) {
    flash_left_ = kFlashHalfPeriod;
    flash_ = !flash_;
  }
  keys_moved();
  if ((command_ & kResetClock) == 0) {
    advance_clock();
    update_interrupt();
  }
}

void Blink::advance_clock() {
  std::uint8_t happened = 0;
  for (std::size_t counter = 0; counter < time_.size(); ++counter) {
    time_[counter] = static_cast<std::uint8_t>(time_[counter] + 1);
    const bool carries = time_[counter] == kCounterLimits[counter];
    if (carries) {
      time_[counter] = 0;
    }
    if (counter == 0 && (time_[0] & 1) != 0) {
      happened |= kTick;
    } else if (counter == 1) {
      happened |= kSecond;
      if (time_[1] == kMinuteAtSecond) {
        happened |= kMinute;
      }
    }
    if (!carries) {
      break;
    }
  }
  clock_status_ |= static_cast<std::uint8_t>(happened & clock_mask_);
}

// ---- the loudspeaker ----

void Blink::update_speaker() {
  tone_ = (command_ & (kSpeakerRun | kSpeakerBit)) == kSpeakerRun;
  if (!tone_) {
    pins_.speaker((command_ & kSpeakerRun) != 0 ? line_ : (command_ & kSpeakerBit) != 0);
  }
}

// ---- EPROM programming ----

int Blink::program_cycles() const {
  const int delay = kProgramDelays[program_ >> 6];
  return 2 * kPorchCycles + ((command_ & kOverprogram) != 0 ? kOverprogramFactor * delay : delay);
}

// ---- the display's addresses ----

Blink::ScreenFiles Blink::screen_files() const {
  const auto field = [&](std::size_t index, int bits, int shift) {
    return (screen_[index] & ((1u << bits) - 1)) << shift;
  };
  return {field(0, 13, 9), field(1, 10, 12), field(2, 9, 13), field(3, 11, 11), field(4, 11, 11)};
}

// ---- the serial port ----

bool Blink::ready_to_receive() const {
  if (power_ == Power::Coma || (receive_control_ & kUartReset) != 0) {
    return false;
  }
  const bool full = (serial_status_ & kReceiveFull) != 0 && (receive_control_ & kAutoRts) != 0;
  return full != ((receive_control_ & kInvertRts) != 0);
}

void Blink::receive(std::uint8_t value) {
  if (power_ == Power::Coma || (receive_control_ & kUartReset) != 0) {
    return;
  }
  if ((serial_status_ & kReceiveFull) == 0) {
    received_ = value;
    serial_status_ |= kReceiveFull;
  } else {
    received_next_ = value;
    serial_status_ |= kShiftFull;
  }
  update_interrupt();
}

void Blink::set_clear_to_send(bool on) {
  if (on == ((serial_status_ & kClear) != 0)) {
    return;
  }
  serial_status_ ^= kClear;
  if (on == ((transmit_control_ & kClearLow) != 0)) {
    serial_status_ |= kClearMoved;
  }
  load_transmitter();
  update_interrupt();
}

void Blink::set_carrier(bool on) {
  if (on == ((serial_status_ & kCarrier) != 0)) {
    return;
  }
  serial_status_ ^= kCarrier;
  if (on == ((transmit_control_ & kCarrierLow) != 0)) {
    serial_status_ |= kCarrierMoved;
  }
  update_interrupt();
}

void Blink::load_transmitter() {
  if (sending_ || !transmit_full_ || (receive_control_ & kUartReset) != 0) {
    return;
  }
  if ((transmit_control_ & kAutoTransmit) != 0 && (serial_status_ & kClear) == 0) {
    return;
  }
  sending_byte_ = static_cast<std::uint8_t>(transmit_data_);
  const unsigned start = (transmit_data_ >> 8) & 1;
  const unsigned stops = (transmit_data_ >> 9) & 3;
  shift_ = static_cast<std::uint16_t>(start | (static_cast<unsigned>(sending_byte_) << 1) | (stops << 9));
  shift_bits_ = (receive_control_ & kShortWord) != 0 ? 10 : 11;
  bit_left_ = kBitCycles[transmit_control_ & kBaud];
  sending_ = true;
  transmit_full_ = false;
  serial_status_ |= kTransmitEmpty;
  set_line((shift_ & 1) != 0);
}

void Blink::send_step() {
  bit_left_ -= kCrystalPerCycle;
  if (bit_left_ > 0) {
    return;
  }
  bit_left_ += kBitCycles[transmit_control_ & kBaud];
  shift_ = static_cast<std::uint16_t>(shift_ >> 1);
  if (--shift_bits_ > 0) {
    set_line((shift_ & 1) != 0);
    return;
  }
  sending_ = false;
  if ((receive_control_ & kLoopback) != 0) {
    receive(sending_byte_);
  } else {
    pins_.sent(sending_byte_);
  }
  load_transmitter();
  update_interrupt();
}

void Blink::set_line(bool level) {
  line_ = level != ((transmit_control_ & kInvertTx) != 0);
  if ((command_ & (kSpeakerRun | kSpeakerBit)) == (kSpeakerRun | kSpeakerBit)) {
    pins_.speaker(line_);
  }
}

void Blink::sync_state(emu::StateArchive& archive) {
  archive.section("blink", 1, [&] {
    archive.sync("power", power_);
    archive.sync("interrupt", interrupt_);
    archive.sync("waiting_rows", waiting_rows_);
    archive.sync_array("banks", std::span(banks_));
    archive.sync_array("screen", std::span(screen_));
    archive.sync("command", command_);
    archive.sync("enabled", enabled_);
    archive.sync("status", status_);
    archive.sync("program", program_);
    archive.sync_array("time", std::span(time_));
    archive.sync("clock_status", clock_status_);
    archive.sync("clock_mask", clock_mask_);
    archive.sync("clock_left", clock_left_);
    archive.sync("flash_left", flash_left_);
    archive.sync("flash", flash_);
    archive.sync("tone", tone_);
    archive.sync("tone_level", tone_level_);
    archive.sync("tone_left", tone_left_);
    archive.sync("receive_control", receive_control_);
    archive.sync("transmit_control", transmit_control_);
    archive.sync("serial_mask", serial_mask_);
    archive.sync("serial_status", serial_status_);
    archive.sync("received", received_);
    archive.sync("received_next", received_next_);
    archive.sync("transmit_data", transmit_data_);
    archive.sync("transmit_full", transmit_full_);
    archive.sync("sending", sending_);
    archive.sync("shift", shift_);
    archive.sync("shift_bits", shift_bits_);
    archive.sync("bit_left", bit_left_);
    archive.sync("sending_byte", sending_byte_);
    archive.sync("line", line_);
  });
}

} // namespace vitrine::cores::z88
