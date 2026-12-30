// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Carl
// Derived from: MAME @ db241df3f0
//               src/devices/machine/i8257.cpp and i8257.h (the Intel 8257 DMA controller's registers,
//   channels, states, priority, auto-load and terminal count)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A Vitrine device whose host is called through an interface, cycled by the machine with clock()
//   instead of MAME's execute interface and scheduler.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Intel 8257 programmable DMA controller of the Radio-86RK family: four channels (address and
// 14-bit count each, read/write/verify), the mode/status register, rotating priority, auto-load on
// channel 2 and terminal count. The 8275's DRQ is wired to channel 2 with the controller's
// read/write swapped (MAME's set_reverse_rw_mode), so mode 01 transfers memory to the CRT controller.
//
// The controller runs on the CPU's clock. The machine calls clock() once per CPU cycle while active()
// is true; HRQ freezes the CPU through dma_hrq() and the CPU's HLDA output comes back through
// set_hlda(). Host provides the bus:
//
//   void dma_memory_read(std::uint16_t address) -> byte (dma_memory_read)
//   void dma_memory_write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t dma_io_read(int channel, std::uint16_t address);   // verify/write transfers
//   void dma_io_write(int channel, std::uint16_t address, std::uint8_t value); // read transfers
//   void dma_verify(int channel, std::uint16_t address);
//   void dma_hrq(bool asserted);
//   void dma_tc(bool asserted);
//   void dma_dack(int channel, bool selected);
class I8257Host {
public:
  virtual ~I8257Host() = default;
  virtual std::uint8_t dma_memory_read(std::uint16_t address) = 0;
  virtual void dma_memory_write(std::uint16_t address, std::uint8_t value) = 0;
  virtual std::uint8_t dma_io_read(int channel, std::uint16_t address) = 0;
  virtual void dma_io_write(int channel, std::uint16_t address, std::uint8_t value) = 0;
  virtual void dma_verify(int channel, std::uint16_t address) = 0;
  virtual void dma_hrq(bool asserted) = 0;
  virtual void dma_tc(bool asserted) = 0;
  virtual void dma_dack(int channel, bool selected) = 0;
};

class I8257 {
public:
  enum class State : std::uint8_t { Si, S0, S1, S2, S3, Sw, S4 };

  explicit I8257(I8257Host& host) : host_(host) { reset(); }

  // This is set for systems that map the DMAC registers into memory rather than I/O (the Radio-86RK):
  // read and write transfer modes are swapped as MAME's reverse-rw mode does.
  void set_reverse_rw_mode(bool flag) { reverse_rw_ = flag; }

  void reset();

  // The registers, at an offset in the controller's memory-mapped window (the low four address bits).
  std::uint8_t read(std::uint16_t offset);
  void write(std::uint16_t offset, std::uint8_t data);

  // ---- the lines ----
  void set_dreq(int channel, bool state);
  void set_hlda(bool state) { hack_ = state; }
  void set_ready(bool state) { ready_ = state; }

  // True while the controller has something to do (a request, or a transfer in progress).
  [[nodiscard]] bool active() const { return state_ != State::Si || has_request(); }
  [[nodiscard]] bool has_request() const { return (request_ & transfer_mode_ & 0x0F) != 0; }
  [[nodiscard]] bool hrq() const { return hreq_; }
  [[nodiscard]] bool tc() const { return tc_; }
  [[nodiscard]] State state() const { return state_; }
  [[nodiscard]] int current_channel() const { return current_channel_; }

  // One 8257 clock (one CPU cycle): runs one state of MAME's state machine.
  void clock();

  // For tests and the debugger: a channel's registers.
  [[nodiscard]] std::uint16_t channel_address(int channel) const { return channels_[static_cast<std::size_t>(channel & 3)].address; }
  [[nodiscard]] std::uint16_t channel_count(int channel) const { return channels_[static_cast<std::size_t>(channel & 3)].count; }
  [[nodiscard]] std::uint8_t channel_mode(int channel) const { return channels_[static_cast<std::size_t>(channel & 3)].mode; }
  [[nodiscard]] std::uint8_t transfer_mode() const { return transfer_mode_; }
  [[nodiscard]] std::uint8_t status() const { return status_; }

  void sync_state(emu::StateArchive& ar);

private:
  enum : int {
    kRegisterAddress = 0,
    kRegisterWordCount = 1,
    kRegisterStatus = 8,
    kRegisterMode = 8
  };
  enum TransferMode : int {
    kModeVerify = 0,
    kModeWrite = 1,
    kModeRead = 2
  };

  struct Channel {
    std::uint16_t address = 0;
    std::uint16_t count = 0;
    std::uint8_t mode = 0;
  };

  [[nodiscard]] bool mode_chan_enable(int channel) const { return (transfer_mode_ & (1 << channel)) != 0; }
  [[nodiscard]] bool mode_rotating_priority() const { return (transfer_mode_ & 0x10) != 0; }
  [[nodiscard]] bool mode_extended_write() const { return (transfer_mode_ & 0x20) != 0; }
  [[nodiscard]] bool mode_tc_stop() const { return (transfer_mode_ & 0x40) != 0; }
  [[nodiscard]] bool mode_autoload() const { return (transfer_mode_ & 0x80) != 0; }
  [[nodiscard]] std::uint8_t transfer_mask() const { return channels_[static_cast<std::size_t>(current_channel_ & 3)].mode; }
  [[nodiscard]] bool is_request_active(int channel) const {
    return ((request_ >> channel) & 1) != 0 && mode_chan_enable(channel);
  }
  bool next_channel();
  void set_hreq(bool state);
  void set_tc(bool state);
  void set_dack();
  void dma_read();
  void dma_write();
  void advance();

  I8257Host& host_;
  bool reverse_rw_ = false;
  bool tc_ = false;
  bool msb_ = false;
  bool hreq_ = false;
  bool hack_ = false;
  bool ready_ = true;
  State state_ = State::Si;
  int current_channel_ = -1;
  int last_channel_ = 3;
  std::uint8_t transfer_mode_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t request_ = 0;
  std::uint8_t temp_ = 0;
  std::array<Channel, 4> channels_{};
};

} // namespace vitrine::devices
