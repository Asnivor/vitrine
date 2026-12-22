// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x86/tests/moo_reader.h"

#include "common/compress.h"

#include <algorithm>
#include <fstream>
#include <string_view>

namespace vitrine::x86_tests {

const std::array<const char*, kMooRegisters16> kMooNames16 = {"AX", "BX", "CX", "DX", "CS", "SS", "DS",
                                                              "ES", "SP", "BP", "SI", "DI", "IP", "FLAGS"};
const std::array<const char*, kMooRegisters32> kMooNames32 = {
    "CR0", "CR3", "EAX", "EBX", "ECX", "EDX", "ESI", "EDI", "EBP", "ESP",
    "CS",  "DS",  "ES",  "FS",  "GS",  "SS",  "EIP", "EFLAGS", "DR6", "DR7"};

// A bounded view of the file: reading past its end gives zeros.
struct MooFile::Cursor {
  const std::uint8_t* position;
  const std::uint8_t* end;

  [[nodiscard]] std::size_t left() const { return static_cast<std::size_t>(end - position); }
  std::uint8_t u8() { return position < end ? *position++ : std::uint8_t{0}; }
  std::uint16_t u16() {
    const std::uint32_t low = u8();
    return static_cast<std::uint16_t>(low | (static_cast<std::uint32_t>(u8()) << 8));
  }
  std::uint32_t u32() {
    const std::uint32_t low = u16();
    return low | (static_cast<std::uint32_t>(u16()) << 16);
  }
  // A count of items of `size` bytes, no more than there are.
  std::size_t count(std::size_t size) {
    const std::size_t value = u32();
    return std::min(value, left() / size);
  }
  // The next chunk: its four-letter type and its contents.
  std::string_view chunk(Cursor& body) {
    if (left() < 8) {
      position = end;
      return {};
    }
    const std::string_view type(reinterpret_cast<const char*>(position), 4);
    position += 4;
    const std::size_t length = count(1);
    body = {position, position + length};
    position += length;
    return type;
  }
};

bool MooFile::open(const std::filesystem::path& path, std::size_t size) {
  std::ifstream stream(path, std::ios::binary);
  std::error_code error;
  std::uintmax_t length = std::filesystem::file_size(path, error);
  if (error || !stream) {
    return false;
  }
  if (size != 0) {
    length = std::min<std::uintmax_t>(length, size); // the compressed form isn't longer
  }
  data_.resize(static_cast<std::size_t>(length));
  stream.read(reinterpret_cast<char*>(data_.data()), static_cast<std::streamsize>(length));
  if (is_gzip(data_)) {
    auto contents = size != 0 ? gunzip_start(data_, size) : gunzip(data_);
    if (!contents) {
      return false;
    }
    data_ = std::move(*contents);
  }
  masked_ = 0;
  Cursor file{data_.data(), data_.data() + data_.size()};
  Cursor header{};
  if (file.chunk(header) != "MOO ") {
    return false;
  }
  const int major = header.u8();
  version_ = (major << 8) | header.u8();
  (void)header.u16();
  count_ = header.u32();
  cpu_.clear();
  for (int i = 0; i < 4; ++i) {
    cpu_ += static_cast<char>(header.u8());
  }
  position_ = static_cast<std::size_t>(file.position - data_.data());
  return true;
}

void MooFile::read_state(Cursor cursor, MooState& state) {
  state.present = 0;
  state.masked = 0;
  state.ram.clear();
  state.queue.clear();
  const auto read_registers = [](Cursor body, bool wide, std::uint32_t& present,
                                 std::array<std::uint32_t, 32>& values) {
    present = wide ? body.u32() : body.u16();
    for (std::size_t i = 0; i < values.size(); ++i) {
      if (((present >> i) & 1) != 0) {
        values[i] = wide ? body.u32() : body.u16();
      }
    }
  };
  while (cursor.left() != 0) {
    Cursor body{};
    const std::string_view type = cursor.chunk(body);
    if (type == "REGS" || type == "RG32") {
      read_registers(body, type == "RG32", state.present, state.registers);
    } else if (type == "RMSK" || type == "RM32") {
      read_registers(body, type == "RM32", state.masked, state.masks);
    } else if (type == "RAM ") {
      const std::size_t count = body.count(5);
      state.ram.reserve(count);
      for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t address = body.u32();
        state.ram.emplace_back(address, body.u8());
      }
    } else if (type == "QUEU") {
      const std::size_t count = body.count(1);
      state.queue.assign(body.position, body.position + count);
    }
  }
}

void MooFile::read_test(Cursor cursor, MooTest& test) const {
  test.index = cursor.u32();
  test.name.clear();
  test.bytes.clear();
  test.cycles.clear();
  test.has_exception = false;
  test.hash.clear();
  while (cursor.left() != 0) {
    Cursor body{};
    const std::string_view type = cursor.chunk(body);
    if (type == "NAME") {
      const std::size_t length = body.count(1);
      test.name.assign(reinterpret_cast<const char*>(body.position), length);
    } else if (type == "BYTS") {
      const std::size_t length = body.count(1);
      test.bytes.assign(body.position, body.position + length);
    } else if (type == "INIT") {
      read_state(body, test.initial);
    } else if (type == "FINA") {
      read_state(body, test.final);
      if (test.final.masked == 0) {
        test.final.masked = masked_;
        test.final.masks = masks_;
      }
    } else if (type == "EXCP") {
      test.has_exception = true;
      test.exception = body.u8();
      test.exception_flags_address = body.u32();
    } else if (type == "HASH") {
      constexpr char kDigits[] = "0123456789abcdef";
      while (body.left() != 0) {
        const std::uint8_t value = body.u8();
        test.hash += kDigits[value >> 4];
        test.hash += kDigits[value & 15];
      }
    } else if (type == "CYCL") {
      const std::size_t count = body.count(15);
      test.cycles.resize(count);
      for (MooCycle& cycle : test.cycles) {
        const std::uint8_t pins = body.u8();
        cycle.ale = (pins & 0x01) != 0;
        cycle.ready = (pins & 0x04) != 0;
        cycle.lock = (pins & 0x08) != 0;
        cycle.intr = (pins & 0x10) != 0;
        cycle.nmi = (pins & 0x20) != 0;
        cycle.busy = (pins & 0x40) != 0;
        cycle.address = body.u32();
        cycle.segment = body.u8();
        cycle.memory = body.u8();
        cycle.io = body.u8();
        cycle.bhe = (body.u8() & 0x01) != 0;
        cycle.data = body.u16();
        cycle.status = body.u8();
        if (version_ < 0x0102 && (cpu_[0] == '8' || cpu_[0] == 'V')) {
          // The first converter gave the 808X's status codes in another order (the format's own note).
          constexpr std::array<std::uint8_t, 8> kLegacy = {0, 1, 2, 5, 6, 3, 4, 7};
          cycle.status = kLegacy[cycle.status & 7];
        }
        cycle.t_state = body.u8();
        cycle.queue_status = body.u8();
        cycle.queue_byte = body.u8();
      }
    }
  }
}

bool MooFile::next(MooTest& test) {
  Cursor file{data_.data() + position_, data_.data() + data_.size()};
  while (file.left() != 0) {
    Cursor body{};
    if (file.left() < 8) {
      return false;
    }
    const Cursor start = file;
    const std::string_view type = file.chunk(body);
    if (file.position == file.end && Cursor{start.position + 4, start.end}.u32() > start.left() - 8) {
      return false; // a sample's last test is cut short
    }
    position_ = static_cast<std::size_t>(file.position - data_.data());
    if (type == "TEST") {
      read_test(body, test);
      return true;
    }
    if (type == "RMSK" || type == "RM32") {
      const bool wide = type == "RM32";
      masked_ = wide ? body.u32() : body.u16();
      for (std::size_t i = 0; i < masks_.size(); ++i) {
        if (((masked_ >> i) & 1) != 0) {
          masks_[i] = wide ? body.u32() : body.u16();
        }
      }
    }
  }
  return false;
}

std::filesystem::path moo_suite(const char* suite) {
  std::filesystem::path path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/x86" / suite;
  std::error_code error;
  return std::filesystem::is_directory(path, error) ? path : std::filesystem::path{};
}

std::vector<std::filesystem::path> moo_files(const std::filesystem::path& folder) {
  std::vector<std::filesystem::path> files;
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
    const std::string name = entry.path().filename().string();
    if (name.find(".MOO") != std::string::npos) {
      files.push_back(entry.path());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

std::set<std::string> moo_revocations(const std::filesystem::path& file) {
  std::set<std::string> hashes;
  std::ifstream stream(file);
  std::string line;
  while (std::getline(stream, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
      line.pop_back();
    }
    if (line.size() == 40) {
      hashes.insert(line);
    }
  }
  return hashes;
}

} // namespace vitrine::x86_tests
