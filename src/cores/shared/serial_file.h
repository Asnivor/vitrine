// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/media_queue.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {

// Another computer on a machine's serial port, which sends a text file: the media slot "serial" and the line behind it.
// It sends when the machine's receiver is on and has room, so nothing is lost, heeds XON and XOFF, and ends with
// control-Z. Times are in whatever the machine counts, such as CPU cycles.
class SerialFile {
public:
  enum class LineEnd : std::uint8_t { Return, ReturnLineFeed };

  explicit SerialFile(LineEnd line_end = LineEnd::ReturnLineFeed) : line_end_(line_end) {}

  [[nodiscard]] static emu::MediaSlot slot() {
    return {"serial", "Serial port (a computer)", {"txt", "asc", "bas", "hex"}};
  }

  // ---- MediaBay, for this slot ----
  // The first file goes in by itself.
  std::size_t add(const std::vector<std::uint8_t>& file, std::string name);
  void select(std::optional<std::size_t> index); // it is sent from its start
  void remove(std::size_t index);
  [[nodiscard]] std::vector<std::string> names() const { return files_.names(); }
  [[nodiscard]] std::optional<std::size_t> current() const { return files_.current(); }
  // A computer is on the cable: the machine's CTS, DSR and DCD are active.
  [[nodiscard]] bool connected() const { return files_.current().has_value(); }

  // ---- the line ----
  void rewind(); // the machine was reset
  // The byte that arrives now, if one does. `open`: the receiver is on; `room`: the machine has read the last byte.
  // A byte takes `byte_time`, and the file starts `settle` after the receiver went on: start-up code clears the
  // receiver once it has set it up.
  [[nodiscard]] std::optional<std::uint8_t> next(std::int64_t time, std::int64_t byte_time, std::int64_t settle,
                                                 bool open, bool room);
  // A byte that the machine sent.
  void heard(std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  const LineEnd line_end_;
  emu::MediaQueue<std::vector<std::uint8_t>> files_; // as they are sent
  std::uint32_t position_ = 0;
  std::int64_t due_ = 0;
  bool open_ = false;
  bool held_ = false; // XOFF
};

} // namespace vitrine::cores
