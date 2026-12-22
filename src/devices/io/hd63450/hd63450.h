// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Hitachi's HD63450 four-channel DMA controller, the MC68450's equivalent. Written from the register descriptions in
// Inside X68000 (pp. 25-56) and the MC68450's behaviour. Time is the controller's own clock.
//
// The machine asks wants_bus() before each CPU access and then calls transfer() until it says no. A transfer moves one
// operand through the machine's `Bus`, which supplies:
//
//   bool dma_read16(std::uint32_t address, int function_code, std::uint16_t& value);
//   bool dma_read8(std::uint32_t address, int function_code, std::uint8_t& value);
//   bool dma_write16(std::uint32_t address, int function_code, std::uint16_t value);
//   bool dma_write8(std::uint32_t address, int function_code, std::uint8_t value);
//   void dma_done(int channel);   // the DONE output, with a channel's last operand
//
// each access returning false for a bus error. The bus charges the time of its accesses.
class Hd63450 {
public:
  static constexpr int kChannels = 4;

  void reset();

  [[nodiscard]] std::uint8_t read(int address) const;
  void write(int address, std::uint8_t value);

  void set_request(int channel, bool asserted);
  // The PCL pin's level: its falling edge is latched, and can interrupt.
  void set_pcl(int channel, bool high);

  [[nodiscard]] bool active() const { return active_channels_ != 0; }
  [[nodiscard]] bool wants_bus(std::int64_t clock) const { return active_channels_ != 0 && choose(clock) >= 0; }
  template <class Bus>
  void transfer(std::int64_t clock, Bus& bus);

  [[nodiscard]] bool irq() const;
  // The vector of the highest-priority channel interrupting, or -1.
  [[nodiscard]] int acknowledge() const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint8_t csr = 0;
    std::uint8_t cer = 0;
    std::uint8_t dcr = 0;
    std::uint8_t ocr = 0;
    std::uint8_t scr = 0;
    std::uint8_t ccr = 0;
    std::uint16_t mtc = 0;
    std::uint32_t mar = 0;
    std::uint32_t dar = 0;
    std::uint16_t btc = 0;
    std::uint32_t bar = 0;
    std::uint8_t niv = 0x0F;
    std::uint8_t eiv = 0x0F;
    std::uint8_t mfc = 0;
    std::uint8_t cpr = 0;
    std::uint8_t dfc = 0;
    std::uint8_t bfc = 0;
    bool request = false;
    // The first operand of request mode 3 needs no request.
    bool first = false;
    // A chain's next block is still to be read from memory.
    bool load_block = false;
  };

  enum Status : std::uint8_t {
    kComplete = 0x80,
    kBlockComplete = 0x40,
    kDeviceTermination = 0x20,
    kError = 0x10,
    kActive = 0x08,
    kDoneInput = 0x04,
    kPclTransition = 0x02,
    kPclState = 0x01
  };
  enum Control : std::uint8_t { kStart = 0x80, kContinue = 0x40, kHalt = 0x20, kAbort = 0x10, kInterrupt = 0x08 };
  enum ErrorCode : std::uint8_t {
    kConfiguration = 0x01,
    kTiming = 0x02,
    kAddressMemory = 0x05,
    kAddressDevice = 0x06,
    kBusMemory = 0x09,
    kBusDevice = 0x0A,
    kBusBase = 0x0B,
    kCountMemory = 0x0D,
    kCountBase = 0x0F,
    kSoftwareAbort = 0x11
  };

  [[nodiscard]] int choose(std::int64_t clock) const;
  [[nodiscard]] bool ready(const Channel& channel, std::int64_t clock) const;
  [[nodiscard]] static bool interrupting(const Channel& channel);
  void start(Channel& channel);
  void fail(Channel& channel, ErrorCode code);
  void update_active();
  [[nodiscard]] static std::uint32_t step(int control, std::uint32_t amount);

  template <class Bus>
  bool load_block(Channel& channel, Bus& bus);
  template <class Bus>
  int move_operand(Channel& channel, Bus& bus);
  template <class Bus>
  void finish_block(int index, Bus& bus);

  std::array<Channel, kChannels> channels_{};
  std::uint8_t general_ = 0;
  std::uint8_t active_channels_ = 0;
  std::uint8_t last_ = 3;
};

template <class Bus>
void Hd63450::transfer(std::int64_t clock, Bus& bus) {
  const int index = choose(clock);
  if (index < 0) {
    return;
  }
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  last_ = static_cast<std::uint8_t>(index);
  if (channel.load_block && !load_block(channel, bus)) {
    return;
  }
  const int count = move_operand(channel, bus);
  if (count == 0) {
    return;
  }
  channel.first = false;
  channel.mtc = static_cast<std::uint16_t>(channel.mtc - count);
  if (channel.mtc == 0) {
    finish_block(index, bus);
  }
}

// Reads a chain's next address and count through BAR.
template <class Bus>
bool Hd63450::load_block(Channel& channel, Bus& bus) {
  const bool linked = (channel.ocr & 0x0C) == 0x0C;
  std::array<std::uint16_t, 5> words{};
  const int count = linked ? 5 : 3;
  for (int i = 0; i < count; ++i) {
    const std::uint32_t address = channel.bar + static_cast<std::uint32_t>(i) * 2;
    if (!bus.dma_read16(address, channel.bfc & 7, words[static_cast<std::size_t>(i)])) {
      fail(channel, kBusBase);
      return false;
    }
  }
  channel.mar = static_cast<std::uint32_t>(words[0] << 16) | words[1];
  channel.mtc = words[2];
  if (linked) {
    channel.bar = static_cast<std::uint32_t>(words[3] << 16) | words[4];
  } else {
    channel.bar += 6;
    --channel.btc;
  }
  channel.load_block = false;
  if (channel.mtc == 0) {
    fail(channel, kCountMemory);
    return false;
  }
  return true;
}

// Moves one operand and returns how much of the transfer count it used, or 0 after an error.
template <class Bus>
int Hd63450::move_operand(Channel& channel, Bus& bus) {
  const bool to_memory = (channel.ocr & 0x80) != 0;
  const int size = (channel.ocr >> 4) & 3;
  const bool wide_port = (channel.dcr & 0x08) != 0;
  const int memory_code = channel.mfc & 7;
  const int device_code = channel.dfc & 7;
  int bytes = size == 1 ? 2 : size == 2 ? 4 : 1;
  int count = 1;

  // Bytes between two 16-bit ports go a word at a time where both ends allow it.
  if (size == 0 && wide_port && channel.mtc >= 2 && ((channel.mar | channel.dar) & 1) == 0 && (channel.scr & 15) == 5) {
    bytes = 2;
    count = 2;
  }
  if (bytes > 1 && (channel.mar & 1) != 0) {
    fail(channel, kAddressMemory);
    return 0;
  }
  if (bytes > 1 && wide_port && (channel.dar & 1) != 0) {
    fail(channel, kAddressDevice);
    return 0;
  }

  std::array<std::uint8_t, 4> data{};
  const auto memory = [&](bool write) {
    if (bytes == 1) {
      return write ? bus.dma_write8(channel.mar, memory_code, data[0]) : bus.dma_read8(channel.mar, memory_code, data[0]);
    }
    for (int i = 0; i < bytes; i += 2) {
      const auto at = static_cast<std::size_t>(i);
      auto word = static_cast<std::uint16_t>(data[at] << 8 | data[at + 1]);
      const std::uint32_t address = channel.mar + static_cast<std::uint32_t>(i);
      if (!(write ? bus.dma_write16(address, memory_code, word) : bus.dma_read16(address, memory_code, word))) {
        return false;
      }
      data[at] = static_cast<std::uint8_t>(word >> 8);
      data[at + 1] = static_cast<std::uint8_t>(word);
    }
    return true;
  };
  const auto device = [&](bool write) {
    if (wide_port && bytes > 1) {
      for (int i = 0; i < bytes; i += 2) {
        const auto at = static_cast<std::size_t>(i);
        auto word = static_cast<std::uint16_t>(data[at] << 8 | data[at + 1]);
        const std::uint32_t address = channel.dar + static_cast<std::uint32_t>(i);
        if (!(write ? bus.dma_write16(address, device_code, word) : bus.dma_read16(address, device_code, word))) {
          return false;
        }
        data[at] = static_cast<std::uint8_t>(word >> 8);
        data[at + 1] = static_cast<std::uint8_t>(word);
      }
      return true;
    }
    // An 8-bit port sits on one half of the bus, so its bytes are two addresses apart.
    for (int i = 0; i < bytes; ++i) {
      std::uint8_t& value = data[static_cast<std::size_t>(i)];
      const std::uint32_t address = channel.dar + static_cast<std::uint32_t>(i) * 2;
      if (!(write ? bus.dma_write8(address, device_code, value) : bus.dma_read8(address, device_code, value))) {
        return false;
      }
    }
    return true;
  };

  if (to_memory) {
    if (!device(false)) {
      fail(channel, kBusDevice);
      return 0;
    }
    if (!memory(true)) {
      fail(channel, kBusMemory);
      return 0;
    }
  } else {
    if (!memory(false)) {
      fail(channel, kBusMemory);
      return 0;
    }
    if (!device(true)) {
      fail(channel, kBusDevice);
      return 0;
    }
  }
  channel.mar += step((channel.scr >> 2) & 3, static_cast<std::uint32_t>(bytes));
  channel.dar += step(channel.scr & 3, static_cast<std::uint32_t>(wide_port ? bytes : bytes * 2));
  return count;
}

template <class Bus>
void Hd63450::finish_block(int index, Bus& bus) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const int chain = (channel.ocr >> 2) & 3;
  if ((chain == 2 && channel.btc != 0) || (chain == 3 && channel.bar != 0)) {
    channel.load_block = true;
    return;
  }
  if (chain == 0 && (channel.ccr & kContinue) != 0) {
    channel.csr |= kBlockComplete;
    channel.ccr &= static_cast<std::uint8_t>(~kContinue);
    channel.mar = channel.bar;
    channel.mtc = channel.btc;
    channel.mfc = channel.bfc;
    if (channel.mtc == 0) {
      fail(channel, kCountBase);
    }
    return;
  }
  channel.csr = static_cast<std::uint8_t>((channel.csr & ~kActive) | kComplete);
  update_active();
  bus.dma_done(index);
}

} // namespace vitrine::devices
