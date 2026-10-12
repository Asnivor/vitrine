// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::emu {

// Optional capabilities a core may expose through Core::service<T>(). Hosts and tools must
// degrade gracefully when one is absent (BizHawk's service model).
enum class ServiceId : std::uint32_t {
  MemoryDomains = 1,
  Debuggable = 2,
  MediaBay = 3,
};

// ---- Memory domains ---------------------------------------------------------------------------

enum class Endian { Little, Big };

class MemoryDomain {
public:
  virtual ~MemoryDomain() = default;
  [[nodiscard]] virtual std::string_view name() const = 0;
  [[nodiscard]] virtual std::uint64_t size() const = 0;
  [[nodiscard]] virtual Endian endian() const { return Endian::Little; }
  [[nodiscard]] virtual int word_size() const { return 1; }
  [[nodiscard]] virtual bool writable() const { return true; }
  [[nodiscard]] virtual std::uint8_t peek(std::uint64_t address) const = 0;
  virtual void poke(std::uint64_t address, std::uint8_t value) = 0;
};

// A domain over a byte array the core owns. Addresses wrap at the array size.
class ByteSpanDomain final : public MemoryDomain {
public:
  ByteSpanDomain(std::string name, std::span<std::uint8_t> bytes, bool writable = true)
      : name_(std::move(name)), bytes_(bytes), writable_(writable) {}

  void rebind(std::span<std::uint8_t> bytes) { bytes_ = bytes; }

  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return bytes_.size(); }
  [[nodiscard]] bool writable() const override { return writable_; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override { return bytes_[address % bytes_.size()]; }
  void poke(std::uint64_t address, std::uint8_t value) override {
    if (writable_) {
      bytes_[address % bytes_.size()] = value;
    }
  }

private:
  std::string name_;
  std::span<std::uint8_t> bytes_;
  bool writable_;
};

class MemoryDomains {
public:
  static constexpr ServiceId kId = ServiceId::MemoryDomains;
  virtual ~MemoryDomains() = default;

  [[nodiscard]] virtual std::span<MemoryDomain* const> domains() = 0;
  [[nodiscard]] virtual MemoryDomain* main_memory() = 0;

  [[nodiscard]] MemoryDomain* find(std::string_view name) {
    for (MemoryDomain* d : domains()) {
      if (d->name() == name) {
        return d;
      }
    }
    return nullptr;
  }
};

// ---- Debugging --------------------------------------------------------------------------------

struct RegisterValue {
  std::string name;
  std::uint64_t value = 0;
  std::uint8_t bits = 8;
};

class Debuggable {
public:
  static constexpr ServiceId kId = ServiceId::Debuggable;
  virtual ~Debuggable() = default;

  [[nodiscard]] virtual std::vector<RegisterValue> registers() const = 0;
  // Returns false if the register is unknown or read-only.
  virtual bool set_register(std::string_view name, std::uint64_t value) = 0;
  [[nodiscard]] virtual std::uint64_t total_cycles() const = 0;
};

// ---- Media ------------------------------------------------------------------------------------

// Where media goes in: a tape deck, a disk drive, a cartridge port... Vitrine boots a core with
// no media and inserts it afterwards (plan §7). Inserted media is *not* part of a savestate - the
// state records which image was inserted (by hash) and its position, and refuses to load against
// a different image.
struct MediaSlot {
  std::string id;     // stable identifier, e.g. "tape", "drive_a"
  std::string label;  // shown in the UI
  std::vector<std::string> extensions;  // lower-case, without the dot
};

class MediaBay {
public:
  static constexpr ServiceId kId = ServiceId::MediaBay;
  virtual ~MediaBay() = default;

  [[nodiscard]] virtual std::span<const MediaSlot> slots() const = 0;
  // Throws std::runtime_error if the image is not acceptable for the slot.
  virtual void insert(std::size_t slot, std::vector<std::uint8_t> image, std::string name) = 0;
  virtual void eject(std::size_t slot) = 0;
  // The inserted image's name, if any.
  [[nodiscard]] virtual std::optional<std::string> inserted(std::size_t slot) const = 0;
};

} // namespace vitrine::emu
