// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace vitrine::emu {

class StateError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Bidirectional state serialisation: every component implements one sync_state(StateArchive&)
// that both saves and loads, BizHawk's SyncState(Serializer) idiom.
//
// Binary format (writer/reader): little-endian and positional, i.e. names are not stored and
// fields must be synced in the same order on save and load. Data is grouped into tagged, versioned,
// length-prefixed sections:
//
//     u8 tag_len | tag bytes | u16 version | u32 payload_len | payload
//
// so a load fails cleanly, naming the section, instead of silently misreading, and a component can
// migrate an older section by checking section_version().
//
// Text format: a write-only `name value` dump with [section] markers, for diffing states.
//
// Reading throws StateError on any mismatch, overrun or underrun.
class StateArchive {
public:
  enum class Mode { Write, Read, Text };

  [[nodiscard]] static StateArchive writer(std::vector<std::byte>& out) { return StateArchive(Mode::Write, &out, {}, nullptr); }
  [[nodiscard]] static StateArchive reader(std::span<const std::byte> in) { return StateArchive(Mode::Read, nullptr, in, nullptr); }
  [[nodiscard]] static StateArchive text(std::string& out) { return StateArchive(Mode::Text, nullptr, {}, &out); }

  [[nodiscard]] Mode mode() const { return mode_; }
  [[nodiscard]] bool is_reading() const { return mode_ == Mode::Read; }

  // Integers, bools and enums.
  template <class T>
    requires(std::is_integral_v<T> || std::is_enum_v<T>)
  void sync(std::string_view name, T& value);

  void sync(std::string_view name, std::string& value);

  // A fixed-length array. On load the stored length must equal values.size().
  template <class T, std::size_t Extent>
    requires std::is_integral_v<T>
  void sync_array(std::string_view name, std::span<T, Extent> values);

  // A variable-length byte vector; resized on load.
  void sync_vector(std::string_view name, std::vector<std::uint8_t>& values);

  // A tagged, versioned section. `version` is the version this code writes and the newest it can
  // read; while loading, section_version() inside `body` gives the version actually stored.
  template <class F>
  void section(std::string_view tag, std::uint16_t version, F&& body) {
    begin_section(tag, version);
    body();
    end_section();
  }

  [[nodiscard]] std::uint16_t section_version() const;

  // Reader only: throws if any data remains unread.
  void finish() const;

private:
  struct OpenSection {
    std::string tag;
    std::uint16_t version = 0;
    std::size_t start = 0;  // write: offset of the payload-length field; read: payload end offset
  };

  StateArchive(Mode mode, std::vector<std::byte>* out, std::span<const std::byte> in, std::string* text)
      : mode_(mode), out_(out), in_(in), text_(text) {}

  void begin_section(std::string_view tag, std::uint16_t version);
  void end_section();

  void write_uint(std::uint64_t value, std::size_t bytes);
  [[nodiscard]] std::uint64_t read_uint(std::size_t bytes, std::string_view name);
  void require(std::size_t bytes, std::string_view name) const;
  void write_text_line(std::string_view name, std::string_view value);
  [[nodiscard]] std::string context(std::string_view name) const;
  [[noreturn]] void fail(std::string_view name, std::string_view what) const;

  template <class T>
  static std::string to_text(T value) {
    if constexpr (std::is_signed_v<T>) {
      return std::to_string(static_cast<long long>(value));
    } else {
      return std::to_string(static_cast<unsigned long long>(value));
    }
  }

  Mode mode_;
  std::vector<std::byte>* out_;
  std::span<const std::byte> in_;
  std::string* text_;
  std::size_t pos_ = 0;
  std::vector<OpenSection> sections_;
};

template <class T>
  requires(std::is_integral_v<T> || std::is_enum_v<T>)
void StateArchive::sync(std::string_view name, T& value) {
  if constexpr (std::is_same_v<T, bool>) {
    switch (mode_) {
    case Mode::Write: write_uint(value ? 1 : 0, 1); break;
    case Mode::Read: value = read_uint(1, name) != 0; break;
    case Mode::Text: write_text_line(name, value ? "true" : "false"); break;
    }
  } else if constexpr (std::is_enum_v<T>) {
    auto raw = static_cast<std::underlying_type_t<T>>(value);
    sync(name, raw);
    value = static_cast<T>(raw);
  } else {
    using U = std::make_unsigned_t<T>;
    switch (mode_) {
    case Mode::Write: write_uint(static_cast<U>(value), sizeof(T)); break;
    case Mode::Read: value = static_cast<T>(static_cast<U>(read_uint(sizeof(T), name))); break;
    case Mode::Text: write_text_line(name, to_text(value)); break;
    }
  }
}

template <class T, std::size_t Extent>
  requires std::is_integral_v<T>
void StateArchive::sync_array(std::string_view name, std::span<T, Extent> values) {
  if constexpr (std::is_same_v<std::remove_cv_t<T>, bool>) {
    // bools as one byte each
    std::vector<std::uint8_t> bytes(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
      bytes[i] = values[i] ? 1 : 0;
    }
    sync_array(name, std::span(bytes));
    for (std::size_t i = 0; i < values.size(); ++i) {
      values[i] = bytes[i] != 0;
    }
    return;
  } else {
  using U = std::make_unsigned_t<T>;
  switch (mode_) {
  case Mode::Write: {
    // In bulk (a machine's memory is megabytes: rewind captures it every few frames), little-endian like write_uint.
    write_uint(values.size(), 4);
    if constexpr (sizeof(T) == 1 || std::endian::native == std::endian::little) {
      const auto* bytes = reinterpret_cast<const std::byte*>(values.data());
      out_->insert(out_->end(), bytes, bytes + values.size_bytes());
    } else {
      const std::size_t at = out_->size();
      out_->resize(at + values.size() * sizeof(T));
      std::byte* dst = out_->data() + at;
      for (const T v : values) {
        for (std::size_t b = 0; b < sizeof(T); ++b) {
          *dst++ = static_cast<std::byte>((static_cast<U>(v) >> (8 * b)) & 0xFF);
        }
      }
    }
    break;
  }
  case Mode::Read: {
    const auto count = read_uint(4, name);
    if (count != values.size()) {
      fail(name, "array length " + std::to_string(count) + " does not match expected " + std::to_string(values.size()));
    }
    require(values.size() * sizeof(T), name);
    const std::byte* src = in_.data() + pos_;
    if constexpr (sizeof(T) == 1 || std::endian::native == std::endian::little) {
      if (!values.empty()) {
        std::memcpy(values.data(), src, values.size_bytes());
      }
    } else {
      for (T& v : values) {
        U u = 0;
        for (std::size_t b = 0; b < sizeof(T); ++b) {
          u = static_cast<U>(u | (static_cast<U>(std::to_integer<std::uint8_t>(*src++)) << (8 * b)));
        }
        v = static_cast<T>(u);
      }
    }
    pos_ += values.size() * sizeof(T);
    break;
  }
  case Mode::Text: {
    std::string line;
    line.reserve(values.size() * 3);
    for (const T v : values) {
      if (!line.empty()) {
        line += ' ';
      }
      line += to_text(v);
    }
    write_text_line(name, line);
    break;
  }
  }
  }
}

} // namespace vitrine::emu
