// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80sio/z80sio.h"

#include <span>

namespace vitrine::devices {

void Z80Sio::reset() {
  for (auto& c : ch_) {
    c = Channel{};
    channel_reset(c);
  }
  in_service_ = false;
}

// WR0's channel reset (UM0081): the receiver and transmitter disabled and back in their reset states, DTR and RTS
// off, the status bits cleared. WR4, WR6 and WR7 (the mode and sync characters) are left for the program to load
// again, which both Quick Disk ROMs do straight after.
void Z80Sio::channel_reset(Channel& c) {
  c.wr[1] = 0;
  c.wr[3] = 0;
  c.wr[5] = 0;
  c.pointer = 0;
  c.hunting = true;
  c.rx_shift = 0;
  c.rx_bits = 0;
  c.rx_count = 0;
  c.rx_overrun = false;
  c.rx_delayed_valid = false;
  c.tx_full = false;
  c.tx_bits_left = 0;
  c.tx_source = TxSource::kSync;
  c.tx_sync_index = 0;
  c.tx_crc_bytes = 0;
  c.tx_underrun = true;
  c.all_sent = true;
  c.rx_interrupt = false;
  c.rx_first = true;
  c.tx_interrupt = false;
}

std::uint16_t Z80Sio::crc_step(std::uint16_t crc, std::uint8_t value, bool crc16) {
  // Both polynomials, shifted least significant bit first as the SIO sends: CRC-16 is x^16 + x^15 + x^2 + 1 (0x8005,
  // reflected 0xA001), CRC-CCITT x^16 + x^12 + x^5 + 1 (0x1021, reflected 0x8408).
  const std::uint16_t polynomial = crc16 ? 0xA001 : 0x8408;
  crc = static_cast<std::uint16_t>(crc ^ value);
  for (int bit = 0; bit < 8; ++bit) {
    if ((crc & 1) != 0) {
      crc = static_cast<std::uint16_t>((crc >> 1) ^ polynomial);
    } else {
      crc = static_cast<std::uint16_t>(crc >> 1);
    }
  }
  return crc;
}

std::uint8_t Z80Sio::rr0(const Channel& c) const {
  std::uint8_t value = 0;
  if (c.rx_count > 0) {
    value |= kRr0RxAvailable;
  }
  if (!c.tx_full) {
    value |= kRr0TxEmpty;
  }
  if (c.dcd) {
    value |= kRr0Dcd;
  }
  if (c.hunting) {
    value |= kRr0SyncHunt;
  }
  if (c.cts) {
    value |= kRr0Cts;
  }
  if (c.tx_underrun) {
    value |= kRr0TxUnderrun;
  }
  return value;
}

std::uint8_t Z80Sio::rr1(const Channel& c) const {
  std::uint8_t value = 0;
  if (c.all_sent) {
    value |= kRr1AllSent;
  }
  if (c.rx_overrun) {
    value |= kRr1RxOverrun;
  }
  // The status kept with the character at the head of the FIFO; with the FIFO empty, the checker's own state.
  if (c.rx_count > 0 ? c.rx_crc_error[0] : c.rx_crc != 0) {
    value |= kRr1CrcError;
  }
  return value;
}

std::uint8_t Z80Sio::peek(int channel, bool control) const {
  const Channel& c = ch_[index(channel)];
  if (!control) {
    return c.rx_count > 0 ? c.rx_fifo[0] : 0xFF;
  }
  switch (c.pointer) {
  case 0:
    return rr0(c);
  case 1:
    return rr1(c);
  case 2:
    // RR2 is channel B's interrupt vector; channel A reads it as well here.
    return vector_peek();
  default:
    return 0xFF;
  }
}

std::uint8_t Z80Sio::read(int channel, bool control) {
  Channel& c = ch_[index(channel)];
  if (!control) {
    if (c.rx_count == 0) {
      return c.rx_fifo[0];
    }
    const std::uint8_t value = c.rx_fifo[0];
    for (int i = 1; i < c.rx_count; ++i) {
      c.rx_fifo[static_cast<std::size_t>(i - 1)] = c.rx_fifo[static_cast<std::size_t>(i)];
      c.rx_crc_error[static_cast<std::size_t>(i - 1)] = c.rx_crc_error[static_cast<std::size_t>(i)];
    }
    --c.rx_count;
    c.rx_interrupt = c.rx_interrupt && c.rx_count > 0;
    return value;
  }
  const std::uint8_t value = peek(channel, true);
  c.pointer = 0;
  return value;
}

void Z80Sio::command(Channel& c, std::uint8_t value) {
  switch (static_cast<Command>((value >> 3) & 7)) {
  case kChannelReset:
    channel_reset(c);
    break;
  case kErrorReset:
    c.rx_overrun = false;
    break;
  case kEnableIntNextRx:
    c.rx_first = true;
    break;
  case kResetTxIntPending:
    c.tx_interrupt = false;
    break;
  case kReturnFromInt:
    reti();
    break;
  case kNullCommand:
  case kSendAbort:
  case kResetExtStatus: // the status bits aren't latched, so there's nothing to release
    break;
  }
  switch (static_cast<CrcReset>(value >> 6)) {
  case kResetRxCrc:
    c.rx_crc = 0;
    break;
  case kResetTxCrc:
    c.tx_crc = 0;
    break;
  case kResetTxUnderrun:
    // From now on an underrun sends the CRC (if the generator is on) before falling back to sync characters.
    c.tx_underrun = false;
    break;
  case kNullCrc:
    break;
  }
}

void Z80Sio::write(int channel, bool control, std::uint8_t value) {
  Channel& c = ch_[index(channel)];
  if (!control) {
    c.tx_buffer = value;
    c.tx_full = true;
    c.tx_interrupt = false;
    c.all_sent = false;
    return;
  }
  if (c.pointer == 0) {
    c.wr[0] = value;
    c.pointer = static_cast<std::uint8_t>(value & 7);
    command(c, value);
    return;
  }
  const auto reg = static_cast<std::size_t>(c.pointer);
  c.wr[reg] = value;
  c.pointer = 0;
  if (reg == 3 && (value & kWr3EnterHunt) != 0) {
    // Enter Hunt Phase: the receiver drops character sync and looks for the sync pattern again.
    c.hunting = true;
    c.rx_bits = 0;
  }
}

void Z80Sio::receive_character(Channel& c, std::uint8_t value) {
  // The checker runs eight bits behind the buffer (UM0081, "Receive CRC"): a character goes through it when the next
  // one arrives, so the program has a character's time after reading one to decide (with WR3's Rx CRC Enable)
  // whether it counts. Both Quick Disk ROMs rely on it: they read the mark byte, then reset or enable the checker,
  // and the mark is still included; and they read one character after a block's two CRC bytes, by when both have
  // gone through.
  // The character's status is the checker's as the character arrives, before the delayed one goes in: so the
  // character after a block's two CRC bytes, and the one after that, both read clear for a good block.
  const bool crc_error = c.rx_crc != 0;
  if (c.rx_delayed_valid && (c.wr[3] & kWr3RxCrcEnable) != 0) {
    c.rx_crc = crc_step(c.rx_crc, c.rx_delayed, (c.wr[5] & kWr5Crc16) != 0);
  }
  c.rx_delayed = value;
  c.rx_delayed_valid = true;
  const auto mode = static_cast<std::uint8_t>(c.wr[1] & kWr1RxInterruptMask);
  if (mode != 0 && (mode != kWr1RxFirstOnly || c.rx_first)) {
    c.rx_interrupt = true;
    c.rx_first = false;
  }
  if (c.rx_count == kRxFifoSize) {
    c.rx_overrun = true;
    c.rx_fifo[static_cast<std::size_t>(kRxFifoSize - 1)] = value;
    c.rx_crc_error[static_cast<std::size_t>(kRxFifoSize - 1)] = crc_error;
    return;
  }
  c.rx_fifo[static_cast<std::size_t>(c.rx_count)] = value;
  c.rx_crc_error[static_cast<std::size_t>(c.rx_count)] = crc_error;
  ++c.rx_count;
}

void Z80Sio::receive_bit(int channel, bool bit) {
  Channel& c = ch_[index(channel)];
  if ((c.wr[3] & kWr3RxEnable) == 0) {
    return;
  }
  // Least significant bit first: the newest bit enters at the top, so after a character it's the high byte.
  c.rx_shift = static_cast<std::uint16_t>((c.rx_shift >> 1) | (bit ? 0x8000 : 0));
  if (c.hunting) {
    const bool found = bisync(c) ? c.rx_shift == ((c.wr[7] << 8) | c.wr[6])  // WR6 then WR7, as sent
                                 : (c.rx_shift >> 8) == c.wr[7];               // monosync matches WR7
    if (found) {
      c.hunting = false;
      c.rx_bits = 0;
    }
    return;
  }
  if (++c.rx_bits < 8) {
    return;
  }
  c.rx_bits = 0;
  const auto value = static_cast<std::uint8_t>(c.rx_shift >> 8);
  if ((c.wr[3] & kWr3SyncLoadInhibit) != 0 && value == c.wr[7]) {
    return;  // a sync character, not loaded into the buffer
  }
  receive_character(c, value);
}

void Z80Sio::load_tx(Channel& c) {
  const bool crc16 = (c.wr[5] & kWr5Crc16) != 0;
  if (c.tx_crc_bytes > 0) {
    // The CRC goes out low byte first, least significant bit first: the remainder as it stands, shifted out.
    c.tx_shift = c.tx_crc_bytes == 2 ? static_cast<std::uint8_t>(c.tx_crc) : static_cast<std::uint8_t>(c.tx_crc >> 8);
    --c.tx_crc_bytes;
    c.tx_source = TxSource::kCrc;
  } else if (c.tx_full) {
    c.tx_shift = c.tx_buffer;
    c.tx_full = false;
    c.tx_interrupt = true;
    if ((c.wr[5] & kWr5TxCrcEnable) != 0) {
      c.tx_crc = crc_step(c.tx_crc, c.tx_shift, crc16);
    }
    c.tx_source = TxSource::kData;
  } else {
    // An underrun: the CRC first if the latch was reset and the generator is on, else sync characters.
    if (c.tx_source == TxSource::kData && !c.tx_underrun && (c.wr[5] & kWr5TxCrcEnable) != 0) {
      c.tx_underrun = true;
      c.tx_crc_bytes = 1;
      c.tx_shift = static_cast<std::uint8_t>(c.tx_crc);
      c.tx_source = TxSource::kCrc;
    } else {
      if (c.tx_source != TxSource::kSync) {
        c.tx_sync_index = 0;  // a run of sync characters starts with WR6 (AQ-DOS checks for &55 after a block's CRC)
      }
      c.tx_underrun = true;
      c.all_sent = true;
      const bool second = bisync(c) && c.tx_sync_index == 1;
      c.tx_shift = second ? c.wr[7] : c.wr[6];
      c.tx_sync_index = bisync(c) ? 1 - c.tx_sync_index : 0;
      c.tx_source = TxSource::kSync;
    }
  }
  c.tx_bits_left = 8;
}

bool Z80Sio::transmit_bit(int channel) {
  Channel& c = ch_[index(channel)];
  if ((c.wr[5] & kWr5TxEnable) == 0) {
    c.tx_bits_left = 0;
    c.tx_sync_index = 0;
    return true;  // the line marks while the transmitter is off
  }
  if ((c.wr[5] & kWr5SendBreak) != 0) {
    // Send Break holds the line at spacing (0) whatever the transmitter has: AQ-DOS's INIT erases the spiral so.
    c.tx_bits_left = 0;
    c.tx_sync_index = 0;
    return false;
  }
  if (c.tx_bits_left == 0) {
    load_tx(c);
  }
  const bool bit = (c.tx_shift & 1) != 0;
  c.tx_shift = static_cast<std::uint8_t>(c.tx_shift >> 1);
  --c.tx_bits_left;
  return bit;
}

// Channel A before channel B, and in each the receiver before the transmitter.
int Z80Sio::highest() const {
  for (std::size_t channel = 0; channel < ch_.size(); ++channel) {
    const Channel& c = ch_[channel];
    const int base = channel == 0 ? 0 : -kChannelB;
    if (c.rx_interrupt && (c.wr[1] & kWr1RxInterruptMask) != 0) {
      return base + (c.rx_overrun ? kRxSpecial : kRxCharacter);
    }
    if (c.tx_interrupt && (c.wr[1] & kWr1TxInterrupt) != 0) {
      return base + kTxEmpty;
    }
  }
  return kNothing;
}

std::uint8_t Z80Sio::vector_peek() const {
  const std::uint8_t vector = ch_[1].wr[2];
  if ((ch_[1].wr[1] & kWr1StatusAffectsVector) == 0) {
    return vector;
  }
  const int source = highest();
  const int code = source == kNothing ? kRxSpecial - kChannelB : source; // nothing reads as B's special condition
  return static_cast<std::uint8_t>((vector & 0xF1) | (code << 1));
}

std::uint8_t Z80Sio::acknowledge() {
  const std::uint8_t vector = vector_peek();
  in_service_ = true;
  return vector;
}

void Z80Sio::sync_state(emu::StateArchive& ar) {
  ar.section("z80sio", 2, [&] {
    const bool interrupts = ar.section_version() >= 2;
    if (interrupts) {
      ar.sync("in_service", in_service_);
    }
    for (std::size_t i = 0; i < ch_.size(); ++i) {
      auto& c = ch_[i];
      ar.section(i == 0 ? "a" : "b", 1, [&] {
        ar.sync_array("wr", std::span(c.wr));
        ar.sync("pointer", c.pointer);
        ar.sync("hunting", c.hunting);
        ar.sync("rx_shift", c.rx_shift);
        ar.sync("rx_bits", c.rx_bits);
        ar.sync_array("rx_fifo", std::span(c.rx_fifo));
        for (std::size_t k = 0; k < c.rx_crc_error.size(); ++k) {
          ar.sync(k == 0 ? "rx_crc_error0" : k == 1 ? "rx_crc_error1" : "rx_crc_error2", c.rx_crc_error[k]);
        }
        ar.sync("rx_count", c.rx_count);
        ar.sync("rx_overrun", c.rx_overrun);
        ar.sync("rx_crc", c.rx_crc);
        ar.sync("rx_delayed", c.rx_delayed);
        ar.sync("rx_delayed_valid", c.rx_delayed_valid);
        ar.sync("tx_buffer", c.tx_buffer);
        ar.sync("tx_full", c.tx_full);
        ar.sync("tx_shift", c.tx_shift);
        ar.sync("tx_bits_left", c.tx_bits_left);
        auto source = static_cast<std::uint8_t>(c.tx_source);
        ar.sync("tx_source", source);
        c.tx_source = static_cast<TxSource>(source);
        ar.sync("tx_sync_index", c.tx_sync_index);
        ar.sync("tx_crc_bytes", c.tx_crc_bytes);
        ar.sync("tx_crc", c.tx_crc);
        ar.sync("tx_underrun", c.tx_underrun);
        ar.sync("all_sent", c.all_sent);
        ar.sync("dcd", c.dcd);
        ar.sync("cts", c.cts);
        if (interrupts) {
          ar.sync("rx_interrupt", c.rx_interrupt);
          ar.sync("rx_first", c.rx_first);
          ar.sync("tx_interrupt", c.tx_interrupt);
        }
      });
    }
  });
}

} // namespace vitrine::devices
