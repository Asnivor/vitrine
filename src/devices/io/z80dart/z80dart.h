// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Zilog Z80 DART (Z8470): two asynchronous serial channels, A and B, with the Z80 SIO's asynchronous
// registers and interrupt structure, for a Z80 daisy chain. Written from Zilog's Z80 DART product specification
// and the Z80 SIO/DART user manual (UM0081). See README.md.
//
// The machine wires each channel's transmit and receive clocks (TxC/RxC: on the MTX's RS128, CTC channels 1
// and 2's ZC/TO pulses) to clock(): a character goes out after (start + data + parity + stop bits) x the clock
// mode's divisor (x1, x16, x32, x64) pulses. What a channel transmits goes to a listener (a function pointer); a
// character can be received through receive(). The modem inputs (CTS, DCD, RI) are levels the machine sets: with
// nothing plugged in, CTS and DCD read active so software can send.
class Z80Dart {
public:
  using TransmitFn = void (*)(void* context, int channel, std::uint8_t byte);

  Z80Dart() { reset(); }

  void reset();
  void set_transmit_listener(TransmitFn fn, void* context) {
    tx_fn_ = fn;
    tx_context_ = context;
  }

  // Each channel keeps three received characters, as the chip does, and not one. Off by default: the MTX was written
  // against one.
  void set_receive_fifo(bool on) { receive_fifo_ = on; }
  // NEC's uPD7201 (Intel's 8274), which says what interrupts in other bits of the vector: 0 to 2 for an 8086, 2 to 4
  // for an 8085, by channel A's register 2.
  void set_upd7201(bool on) { upd7201_ = on; }
  // "Auto enables" (register 3's bit 5) hold a character back until CTS is active, as the chip does. Off by default:
  // the machines that were written without it leave CTS as it comes.
  void set_auto_enables(bool on) { auto_enables_ = on; }

  // The CPU's I/O: channel 0 is A, 1 is B; `control` the control port (else data).
  [[nodiscard]] std::uint8_t read(int channel, bool control);
  void write(int channel, bool control, std::uint8_t value);

  // One pulse of a channel's transmit/receive clock.
  void clock(int channel);
  // A character arriving on a channel (lost, with an overrun, if the receive buffer is full).
  void receive(int channel, std::uint8_t byte);
  // The receiver is on, and has no character that the program hasn't read.
  [[nodiscard]] bool receiver_on(int channel) const { return (ch_[ch(channel)].wr[3] & 0x01) != 0; }
  [[nodiscard]] bool receiver_empty(int channel) const { return !ch_[ch(channel)].rx_full; }
  // The pulses of its clock that a character takes, as the program set it up.
  [[nodiscard]] int character_clocks(int channel) const { return char_pulses(ch_[ch(channel)]); }
  // The modem inputs (true: active).
  void set_cts(int channel, bool active);
  void set_dcd(int channel, bool active);
  void set_ri(int channel, bool active);

  // ---- the daisy chain (after the CTC on the MTX) ----
  [[nodiscard]] bool interrupt_request() const;
  [[nodiscard]] bool ieo(bool iei) const { return iei && !in_service_; }
  std::uint8_t acknowledge();
  void reti();
  [[nodiscard]] std::uint8_t vector_peek() const { return vector_now(); }

  // The WAIT/READY output as a request to a DMA controller (register 1's bits 5 to 7): the transmitter's buffer is
  // empty, or a character has been received.
  [[nodiscard]] bool ready(int channel) const {
    const auto& c = ch_[ch(channel)];
    return (c.wr[1] & 0xC0) == 0xC0 && ((c.wr[1] & 0x20) != 0 ? c.rx_full : !c.tx_full);
  }

  // for debuggers and tests
  [[nodiscard]] std::uint8_t wr(int channel, int r) const { return ch_[ch(channel)].wr[static_cast<std::size_t>(r & 7)]; }
  [[nodiscard]] bool tx_busy(int channel) const { return ch_[ch(channel)].tx_shifting; }

  // The transmit line's bit now, for a channel in a synchronous mode with a character going out.
  [[nodiscard]] bool synchronous_bit(int channel) const;

  void sync_state(emu::StateArchive& ar);

private:
  // the sources of an interrupt, highest priority first (A's receive, transmit, status; then B's)
  enum Source : std::uint8_t { kRx = 0, kTx = 1, kExt = 2, kSpecial = 3 };

  struct Channel {
    std::array<std::uint8_t, 8> wr{};
    std::uint8_t pointer = 0;
    // receive
    std::uint8_t rx_data = 0;
    bool rx_full = false, rx_overrun = false;
    std::array<std::uint8_t, 2> rx_behind{};  // those that wait behind rx_data (set_receive_fifo)
    std::uint8_t rx_behind_count = 0;
    bool rx_first = true;  // (Rx interrupt on the first character only: armed)
    // transmit
    std::uint8_t tx_data = 0;
    bool tx_full = false, tx_shifting = false;
    std::uint8_t tx_shift = 0;
    int tx_count = 0;  // clock pulses left for the character being sent
    bool all_sent = true;
    // the modem lines and the external/status latch
    bool cts = true, dcd = true, ri = false;
    bool tx_underrun = true;       // the uPD7201's transmit underrun/end of message latch, set by a reset
    std::uint8_t ext_latched = 0;  // RR0's status bits as latched when a change interrupted
    bool ext_pending = false;
    // interrupts asked for
    bool rx_int = false, tx_int = false;
  };

  static std::size_t ch(int c) { return static_cast<std::size_t>(c & 1); }
  [[nodiscard]] std::uint8_t rr0(const Channel& c) const;
  [[nodiscard]] int char_pulses(const Channel& c) const;
  void start_tx(Channel& c);
  [[nodiscard]] bool may_send(const Channel& c) const {
    return (c.wr[5] & 0x08) != 0 && (!auto_enables_ || (c.wr[3] & 0x20) == 0 || c.cts);
  }
  void ext_change(int channel);
  [[nodiscard]] bool asking(int channel, Source s) const;
  // the highest-priority source asking: channel * 4 + source, or -1
  [[nodiscard]] int highest() const;
  [[nodiscard]] std::uint8_t vector_now() const;

  std::array<Channel, 2> ch_{};
  bool in_service_ = false;
  int serving_ = -1;
  TransmitFn tx_fn_ = nullptr;
  void* tx_context_ = nullptr;
  bool receive_fifo_ = false;  // set_receive_fifo (configuration, not state)
  bool pending_seen_ = false;  // the uPD7201's "interrupt pending" bit, which stays as it was when RR2 was read last
  bool upd7201_ = false;       // set_upd7201 (the same)
  bool auto_enables_ = false;  // set_auto_enables (the same)
};

} // namespace vitrine::devices
