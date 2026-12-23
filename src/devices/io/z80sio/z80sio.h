// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Zilog Z80 SIO's synchronous modes: two channels, A and B, each shifting characters in and out one bit at a
// time, least significant bit first, on its receive and transmit clocks. Written from Zilog's Z80 SIO user manual
// (UM0081, "Synchronous Modes") and checked against the two Quick Disk interfaces that use it, Sharp's MZ-1E14 (Bernd
// Krueger-Knauber's commented disassembly) and the Aquarius Quick Disk's AQ-DOS. The asynchronous modes are the
// Z80 DART's (`devices/io/z80dart`); this part covers what a synchronous link needs:
//
//   - monosync (WR4 = 8-bit sync, matching WR7), bisync (16-bit sync, WR6 then WR7) and external sync;
//   - the hunt phase (WR3 bit 4, RR0's Sync/Hunt bit set while hunting, cleared when the sync pattern goes by), sync
//     character load inhibit (WR3 bit 1: received characters equal to the sync character are discarded);
//   - the receive CRC checker (WR3 bit 3) and transmit CRC generator (WR5 bit 0), CRC-16 (x^16 + x^15 + x^2 + 1,
//     WR5 bit 2 set) or CRC-CCITT, both shifted least significant bit first from a preset of zero; RR1's CRC error
//     bit is kept with each character in the FIFO, as the checker stood when that character arrived (before the
//     delayed one went in), and shows the checker itself with the FIFO empty: for a good block it reads clear from
//     the character after the second CRC byte on, whichever moment the program looks (AQ-DOS looks about a
//     character after it, right as the next one arrives);
//   - the transmitter sending sync characters while idle, and on an underrun its CRC (when the Tx underrun/EOM latch
//     was reset with WR0's code 11 and the generator is on) then sync characters, setting RR0's Tx underrun/EOM bit;
//   - Send Break (WR5 bit 4) holding the transmit line at spacing (0);
//   - the modem lines: DTR and RTS outputs (WR5 bits 7 and 1) the machine reads, DCD and CTS inputs it sets.
//
// The receive and transmit interrupts are there with their vectors, for a Z80 daisy chain (the ABC 800's cassette
// interrupts for each character). External/status interrupts aren't: RR0's bits follow the inputs directly.
class Z80Sio {
public:
  Z80Sio() { reset(); }

  void reset();

  // The CPU's I/O: channel 0 is A, 1 is B; `control` the control port (else the data port).
  [[nodiscard]] std::uint8_t read(int channel, bool control);
  void write(int channel, bool control, std::uint8_t value);
  // What a read would return, without its side effects (for debuggers).
  [[nodiscard]] std::uint8_t peek(int channel, bool control) const;

  // One bit on a channel's receive data line, sampled on a receive clock edge.
  void receive_bit(int channel, bool bit);
  // The bit a channel's transmit data line carries for the next transmit clock period.
  [[nodiscard]] bool transmit_bit(int channel);

  // The modem inputs (true: the line is active, which RR0 reads as a 1).
  void set_dcd(int channel, bool active) { ch_[index(channel)].dcd = active; }
  void set_cts(int channel, bool active) { ch_[index(channel)].cts = active; }
  // The modem outputs.
  [[nodiscard]] bool dtr(int channel) const { return (ch_[index(channel)].wr[5] & kWr5Dtr) != 0; }
  [[nodiscard]] bool rts(int channel) const { return (ch_[index(channel)].wr[5] & kWr5Rts) != 0; }

  // ---- the interrupts and the daisy chain ----
  [[nodiscard]] bool interrupt_request() const { return !in_service_ && highest() != kNothing; }
  [[nodiscard]] bool ieo(bool iei) const { return iei && !in_service_; }
  std::uint8_t acknowledge();
  void reti() { in_service_ = false; }
  [[nodiscard]] std::uint8_t vector_peek() const;

  // For debuggers and tests.
  [[nodiscard]] std::uint8_t wr(int channel, int reg) const { return ch_[index(channel)].wr[static_cast<std::size_t>(reg & 7)]; }
  [[nodiscard]] bool hunting(int channel) const { return ch_[index(channel)].hunting; }

  void sync_state(emu::StateArchive& archive);

  // WR1: the interrupts.
  static constexpr std::uint8_t kWr1TxInterrupt = 0x02;
  static constexpr std::uint8_t kWr1StatusAffectsVector = 0x04; // channel B's
  static constexpr std::uint8_t kWr1RxInterruptMask = 0x18;     // 00 none, 01 the first character, else every one
  static constexpr std::uint8_t kWr1RxFirstOnly = 0x08;
  // WR3: the receiver.
  static constexpr std::uint8_t kWr3RxEnable = 0x01;
  static constexpr std::uint8_t kWr3SyncLoadInhibit = 0x02;
  static constexpr std::uint8_t kWr3RxCrcEnable = 0x08;
  static constexpr std::uint8_t kWr3EnterHunt = 0x10;
  // WR4: the mode.
  static constexpr std::uint8_t kWr4StopBitsMask = 0x0C;  // 00: the synchronous modes
  static constexpr std::uint8_t kWr4SyncModeMask = 0x30;  // 00 monosync, 01 bisync, 10 SDLC, 11 external sync
  static constexpr std::uint8_t kWr4Bisync = 0x10;
  static constexpr std::uint8_t kWr4ExternalSync = 0x30;
  // WR5: the transmitter and the modem outputs.
  static constexpr std::uint8_t kWr5TxCrcEnable = 0x01;
  static constexpr std::uint8_t kWr5Rts = 0x02;
  static constexpr std::uint8_t kWr5Crc16 = 0x04;  // else CRC-CCITT
  static constexpr std::uint8_t kWr5TxEnable = 0x08;
  static constexpr std::uint8_t kWr5SendBreak = 0x10;
  static constexpr std::uint8_t kWr5Dtr = 0x80;
  // RR0.
  static constexpr std::uint8_t kRr0RxAvailable = 0x01;
  static constexpr std::uint8_t kRr0TxEmpty = 0x04;
  static constexpr std::uint8_t kRr0Dcd = 0x08;
  static constexpr std::uint8_t kRr0SyncHunt = 0x10;
  static constexpr std::uint8_t kRr0Cts = 0x20;
  static constexpr std::uint8_t kRr0TxUnderrun = 0x40;
  // RR1.
  static constexpr std::uint8_t kRr1AllSent = 0x01;
  static constexpr std::uint8_t kRr1RxOverrun = 0x20;
  static constexpr std::uint8_t kRr1CrcError = 0x40;

private:
  // WR0's commands (bits 5-3) and CRC reset codes (bits 7-6).
  enum Command : std::uint8_t {
    kNullCommand = 0,
    kSendAbort = 1,
    kResetExtStatus = 2,
    kChannelReset = 3,
    kEnableIntNextRx = 4,
    kResetTxIntPending = 5,
    kErrorReset = 6,
    kReturnFromInt = 7,
  };
  enum CrcReset : std::uint8_t { kNullCrc = 0, kResetRxCrc = 1, kResetTxCrc = 2, kResetTxUnderrun = 3 };

  // What the transmitter is sending, character by character.
  enum class TxSource : std::uint8_t { kSync, kData, kCrc };

  static constexpr int kRxFifoSize = 3;

  // What interrupts, as the codes channel A's vector carries in bits 3 to 1; channel B's are 4 less.
  static constexpr int kNothing = -1;
  static constexpr int kTxEmpty = 4;
  static constexpr int kRxCharacter = 6;
  static constexpr int kRxSpecial = 7;
  static constexpr int kChannelB = 4;

  struct Channel {
    std::array<std::uint8_t, 8> wr{};
    std::uint8_t pointer = 0;  // the register the next control write or read goes to
    // receive
    bool hunting = true;
    std::uint16_t rx_shift = 0;  // the last 16 bits received, newest in bit 15
    int rx_bits = 0;             // bits into the current character since sync
    std::array<std::uint8_t, kRxFifoSize> rx_fifo{};
    // RR1's CRC error bit as it stood when each character arrived (before the delayed one went through the
    // checker): the SIO keeps the error bits with the character in its FIFO, so RR1 describes the character at the
    // head; with the FIFO empty it shows the checker's own state.
    std::array<bool, kRxFifoSize> rx_crc_error{};
    int rx_count = 0;
    bool rx_overrun = false;
    std::uint16_t rx_crc = 0;
    std::uint8_t rx_delayed = 0;    // the last character received, not yet through the CRC checker (8-bit delay)
    bool rx_delayed_valid = false;
    // transmit
    std::uint8_t tx_buffer = 0;
    bool tx_full = false;
    std::uint8_t tx_shift = 0;
    int tx_bits_left = 0;
    TxSource tx_source = TxSource::kSync;
    int tx_sync_index = 0;   // which sync character (0: WR6, 1: WR7) goes next
    int tx_crc_bytes = 0;    // CRC bytes still to send
    std::uint16_t tx_crc = 0;
    bool tx_underrun = true;  // RR0 bit 6: set at reset and on an underrun; WR0's code 11 clears it
    bool all_sent = true;
    // interrupts asked for
    bool rx_interrupt = false;
    bool rx_first = true; // the next character interrupts in the first-character mode
    bool tx_interrupt = false;
    // modem inputs
    bool dcd = false;
    bool cts = false;
  };

  static std::size_t index(int channel) { return static_cast<std::size_t>(channel & 1); }
  [[nodiscard]] std::uint8_t rr0(const Channel& c) const;
  [[nodiscard]] std::uint8_t rr1(const Channel& c) const;
  void command(Channel& c, std::uint8_t value);
  void channel_reset(Channel& c);
  void receive_character(Channel& c, std::uint8_t value);
  void load_tx(Channel& c);
  [[nodiscard]] int highest() const;
  [[nodiscard]] static std::uint16_t crc_step(std::uint16_t crc, std::uint8_t value, bool crc16);
  [[nodiscard]] static bool bisync(const Channel& c) { return (c.wr[4] & kWr4SyncModeMask) == kWr4Bisync; }

  std::array<Channel, 2> ch_{};
  bool in_service_ = false;
};

} // namespace vitrine::devices
