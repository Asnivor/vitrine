// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// One watched value (BizHawk's RAM Watch): an address in a memory domain, read as a byte, a 16-bit word or a
// 32-bit double word, shown in one of several notations. A separator is a blank row with a note.
struct Watch {
  enum class Size { Separator, Byte, Word, DWord };
  enum class Display { Unsigned, Signed, Hex, Binary, Fixed12_4, Fixed20_12, Fixed16_16, Float };

  Size size = Size::Byte;
  Display display = Display::Unsigned;
  bool big_endian = false;
  std::string domain = {}; // "" = the core's main memory
  std::uint64_t address = 0;
  std::string notes;
  bool frozen = false;          // written back with freeze_value before every frame (a cheat)
  std::uint32_t freeze_value = 0;

  // updated by RamWatch::update()
  std::uint32_t value = 0;
  std::uint32_t previous = 0;  // as RamWatch::previous_mode says
  std::uint32_t changes = 0;   // how often the value has changed since the count was cleared
  bool valid = false;          // the domain exists and the address is inside it

  [[nodiscard]] int bytes() const { return size == Size::DWord ? 4 : size == Size::Word ? 2 : size == Size::Byte ? 1 : 0; }
  [[nodiscard]] bool is_separator() const { return size == Size::Separator; }
};

// Formats a raw value as the watch shows it ("255", "-1", "FF", "1111 1111", "15.9375"...).
[[nodiscard]] std::string format_watch_value(const Watch& w, std::uint32_t raw);
// Parses text in the watch's notation; nullopt when it doesn't read as one.
[[nodiscard]] std::optional<std::uint32_t> parse_watch_value(const Watch& w, std::string_view text);

// A list of watches over a core's memory domains, kept up to date once a frame. BizHawk's .wch files load
// and save (tab-separated: address, size b/w/d/S, display u/s/h/b/1/2/3/f, big-endian 0/1, domain, notes,
// after a "SystemID" line), so lists move between the two.
class RamWatch {
public:
  enum class PreviousMode { LastFrame, LastChange, Original };

  [[nodiscard]] std::vector<Watch>& watches() { return watches_; }
  [[nodiscard]] const std::vector<Watch>& watches() const { return watches_; }
  void add(Watch w);
  void remove(std::size_t index);
  void move(std::size_t from, std::size_t to);
  void clear() { watches_.clear(); }

  void set_previous_mode(PreviousMode mode) { previous_mode_ = mode; }
  [[nodiscard]] PreviousMode previous_mode() const { return previous_mode_; }

  // Reads every watch from the core (once a frame, after it; also after a state load).
  void update(emu::MemoryDomains* domains);
  // Writes the frozen watches' values (before a frame).
  // True if any value was frozen, and so written.
  bool apply_freezes(emu::MemoryDomains* domains) const;
  // Writes a value (in the watch's size and byte order).
  bool write(emu::MemoryDomains* domains, std::size_t index, std::uint32_t value) const;
  void clear_change_counts();

  // BizHawk's .wch text.
  [[nodiscard]] std::string to_wch(std::string_view system_id) const;
  // Replaces (or with append, extends) the list. Lines that don't parse are skipped; returns how many loaded.
  std::size_t from_wch(std::string_view text, bool append = false);
  void save(const std::filesystem::path& path, std::string_view system_id) const;  // throws on failure
  std::size_t load(const std::filesystem::path& path, bool append = false);         // throws when unreadable

private:
  [[nodiscard]] static emu::MemoryDomain* find(emu::MemoryDomains* domains, const std::string& name);
  [[nodiscard]] static std::optional<std::uint32_t> read(emu::MemoryDomain& d, const Watch& w);

  std::vector<Watch> watches_;
  PreviousMode previous_mode_ = PreviousMode::LastFrame;
};

} // namespace vitrine::host
