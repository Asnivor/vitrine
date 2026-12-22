// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SingleStepTests 65816 set (github.com/SingleStepTests/65816, MIT): 10,000 random cases for each opcode in native
// mode and in emulation mode, each with the state before and after, and every cycle's address, data and status pins.
// The whole set is local (2.6 GB): tests/data/local/w65816/v1/<op>.{e,n}.json. Two cases of each file are committed in
// tests/data/w65816/ under the set's licence, so that the processor is checked everywhere.
//
// The quick run takes the first 60 cases of each local file; [.w65816-full] runs them all.

#include "devices/cpu/w65816/w65816.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::W65816;
using vitrine::devices::W65816Read;

constexpr int kNoValue = -1; // the set's null: no access, so nothing on the data bus

struct Cycle {
  int address = 0;
  int value = kNoValue;
  std::string pins; // "dpvremxl", with a dash for a pin that is off
  bool operator==(const Cycle&) const = default;
};

struct TestBus {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x1000000);
  std::vector<Cycle> cycles;
  W65816<TestBus>* cpu = nullptr;

  [[nodiscard]] std::string pins(const char* access) const {
    std::string text(access);
    text += cpu->e ? 'e' : '-';
    text += (cpu->p & 0x20) != 0 ? 'm' : '-';
    text += (cpu->p & 0x10) != 0 ? 'x' : '-';
    text += cpu->memory_lock() ? 'l' : '-';
    return text;
  }
  std::uint8_t read(std::uint32_t address, W65816Read kind) {
    const std::uint8_t value = memory[address];
    const char* access = "d--r";
    switch (kind) {
    case W65816Read::Opcode:
      access = "dp-r";
      break;
    case W65816Read::Program:
      access = "-p-r";
      break;
    case W65816Read::Data:
      break;
    case W65816Read::Vector:
      access = "d-vr";
      break;
    }
    cycles.push_back({static_cast<int>(address), value, pins(access)});
    return value;
  }
  void write(std::uint32_t address, std::uint8_t value) {
    memory[address] = value;
    cycles.push_back({static_cast<int>(address), value, pins("d--w")});
  }
  void internal(std::uint32_t address) { cycles.push_back({static_cast<int>(address), kNoValue, pins("---r")}); }
};

struct State {
  int pc = 0, s = 0, p = 0, a = 0, x = 0, y = 0, dbr = 0, d = 0, pbr = 0, e = 0;
  std::vector<std::pair<int, int>> ram;
};

struct Case {
  std::string name;
  State before, after;
  std::vector<Cycle> cycles;
};

// A small reader for the files' fixed shape, far quicker than a general JSON library over gigabytes.
class Reader {
public:
  explicit Reader(std::string text) : text_(std::move(text)) {}

  bool next_case(Case& test) {
    if (!accept('{')) {
      return false;
    }
    test = Case{};
    while (!accept('}')) {
      const std::string key = string();
      if (key == "name") {
        test.name = string();
      } else if (key == "initial") {
        state(test.before);
      } else if (key == "final") {
        state(test.after);
      } else {
        expect('[');
        while (!accept(']')) {
          Cycle cycle;
          expect('[');
          cycle.address = number();
          cycle.value = number();
          cycle.pins = string();
          expect(']');
          test.cycles.push_back(std::move(cycle));
        }
      }
    }
    return true;
  }

private:
  // Separators carry no information in this format; the outer array's brackets are skipped with them.
  char peek() {
    while (pos_ < text_.size() && (std::isspace(static_cast<unsigned char>(text_[pos_])) != 0 || text_[pos_] == ',' ||
                                   text_[pos_] == ':' || (pos_ == 0 && text_[pos_] == '['))) {
      ++pos_;
    }
    return pos_ < text_.size() ? text_[pos_] : '\0';
  }
  bool accept(char wanted) {
    if (peek() != wanted) {
      return false;
    }
    ++pos_;
    return true;
  }
  void expect(char wanted) {
    if (!accept(wanted)) {
      throw std::runtime_error(std::string("expected ") + wanted);
    }
  }
  std::string string() {
    expect('"');
    const auto end = text_.find('"', pos_);
    std::string result = text_.substr(pos_, end - pos_);
    pos_ = end + 1;
    return result;
  }
  int number() {
    if (peek() == 'n') { // null
      pos_ += 4;
      return kNoValue;
    }
    int value = 0;
    while (std::isdigit(static_cast<unsigned char>(text_[pos_])) != 0) {
      value = value * 10 + (text_[pos_++] - '0');
    }
    return value;
  }
  void state(State& out) {
    expect('{');
    while (!accept('}')) {
      const std::string key = string();
      if (key == "ram") {
        expect('[');
        while (!accept(']')) {
          expect('[');
          const int address = number();
          const int value = number();
          expect(']');
          out.ram.emplace_back(address, value);
        }
        continue;
      }
      const int value = number();
      const std::pair<const char*, int State::*> fields[] = {
          {"pc", &State::pc}, {"s", &State::s},     {"p", &State::p}, {"a", &State::a},     {"x", &State::x},
          {"y", &State::y},   {"dbr", &State::dbr}, {"d", &State::d}, {"pbr", &State::pbr}, {"e", &State::e}};
      for (const auto& [name, field] : fields) {
        if (key == name) {
          out.*field = value;
        }
      }
    }
  }

  std::string text_;
  std::size_t pos_ = 0;
};

std::string describe(const State& state) {
  std::ostringstream out;
  out << std::hex << "pc " << state.pbr << ":" << state.pc << " a " << state.a << " x " << state.x << " y " << state.y
      << " s " << state.s << " d " << state.d << " dbr " << state.dbr << " p " << state.p << " e " << state.e;
  return out.str();
}

std::string describe(const std::vector<Cycle>& cycles) {
  std::ostringstream out;
  out << std::hex;
  for (std::size_t i = 0; i < cycles.size() && i < 16; ++i) {
    out << " " << cycles[i].address << "=" << cycles[i].value << cycles[i].pins;
  }
  return out.str();
}

// Runs one case; returns what went wrong, or an empty string.
std::string run_case(TestBus& bus, W65816<TestBus>& cpu, const Case& test) {
  for (const auto& [address, value] : test.before.ram) {
    bus.memory[static_cast<std::size_t>(address)] = static_cast<std::uint8_t>(value);
  }
  cpu.power_on();
  cpu.start_clean();
  cpu.pc = static_cast<std::uint16_t>(test.before.pc);
  cpu.s = static_cast<std::uint16_t>(test.before.s);
  cpu.a = static_cast<std::uint16_t>(test.before.a);
  cpu.x = static_cast<std::uint16_t>(test.before.x);
  cpu.y = static_cast<std::uint16_t>(test.before.y);
  cpu.d = static_cast<std::uint16_t>(test.before.d);
  cpu.dbr = static_cast<std::uint8_t>(test.before.dbr);
  cpu.pbr = static_cast<std::uint8_t>(test.before.pbr);
  cpu.p = static_cast<std::uint8_t>(test.before.p);
  cpu.set_e(test.before.e != 0);

  // WAI's and STP's cases end with a cycle on which nothing is driven: the wait itself.
  std::vector<Cycle> expected = test.cycles;
  if (!expected.empty() && expected.back().pins == "--------") {
    expected.pop_back();
  }
  // A read-modify-write in emulation mode shows a write with VDA low on its middle cycle. No memory takes it, and to
  // the machine it is an internal cycle.
  for (Cycle& cycle : expected) {
    if (cycle.pins.starts_with("---w")) {
      cycle.pins[3] = 'r';
      cycle.value = kNoValue;
    }
  }

  bus.cycles.clear();
  while (bus.cycles.size() < expected.size()) {
    cpu.execute(); // more than once for a block move
  }

  State after;
  after.pc = cpu.pc;
  after.s = cpu.s;
  after.a = cpu.a;
  after.x = cpu.x;
  after.y = cpu.y;
  after.d = cpu.d;
  after.dbr = cpu.dbr;
  after.pbr = cpu.pbr;
  after.p = cpu.p;
  after.e = cpu.e ? 1 : 0;
  const std::string got = describe(after);
  std::string problem;
  if (got != describe(test.after)) {
    problem = "registers";
  } else if (bus.cycles != expected) {
    problem = "cycles";
  }
  for (const auto& [address, value] : test.after.ram) {
    if (bus.memory[static_cast<std::size_t>(address)] != value) {
      problem = "memory";
    }
  }
  if (!problem.empty()) {
    problem = test.name + ": " + problem + "\n before " + describe(test.before) + "\n  after " + describe(test.after) +
              "\n    got " + got + "\n expected" + describe(expected) + "\n      got" + describe(bus.cycles);
  }
  for (const auto& [address, value] : test.before.ram) {
    bus.memory[static_cast<std::size_t>(address)] = 0;
  }
  for (const Cycle& cycle : bus.cycles) {
    bus.memory[static_cast<std::size_t>(cycle.address)] = 0;
  }
  return problem;
}

// The start of a file: a megabyte at a time until it holds more than `limit` cases. Most take under a kilobyte, but the
// block moves' about a hundred, and the whole set is 2.5 GB.
std::string read_file(const std::filesystem::path& path, int limit) {
  constexpr std::string_view kCaseKey = "\"name\"";
  constexpr std::size_t kChunk = 1 << 20;
  std::ifstream in(path, std::ios::binary);
  std::string text;
  int cases = 0;
  while (in && cases <= limit) {
    const std::size_t start = text.size();
    text.resize(start + kChunk);
    in.read(text.data() + start, static_cast<std::streamsize>(kChunk));
    text.resize(start + static_cast<std::size_t>(in.gcount()));
    // A key cut by the end of the last chunk counts in this one.
    std::size_t at = start < kCaseKey.size() ? 0 : start - kCaseKey.size() + 1;
    while ((at = text.find(kCaseKey, at)) != std::string::npos) {
      ++cases;
      at += kCaseKey.size();
    }
  }
  return text;
}

// Runs up to `limit` cases of a file; returns the number that failed and describes the first.
int run_file(const std::filesystem::path& path, int limit, std::string& first_failure, int& run) {
  Reader reader(read_file(path, limit));
  TestBus bus;
  W65816<TestBus> cpu(bus);
  bus.cpu = &cpu;
  Case test;
  int failures = 0;
  for (int i = 0; i < limit && reader.next_case(test); ++i) {
    ++run;
    const std::string problem = run_case(bus, cpu, test);
    if (!problem.empty() && ++failures == 1) {
      first_failure = problem;
    }
  }
  return failures;
}

void run_local_set(int limit) {
  const auto folder = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/w65816/v1";
  if (!std::filesystem::exists(folder / "00.e.json")) {
    SKIP("the SingleStepTests 65816 set is not in " + folder.string());
  }
  int failed_files = 0;
  int run = 0;
  for (int opcode = 0; opcode < 256; ++opcode) {
    for (const char* mode : {"e", "n"}) {
      char name[16];
      std::snprintf(name, sizeof name, "%02x.%s.json", static_cast<unsigned>(opcode), mode);
      std::string first_failure;
      const int failures = run_file(folder / name, limit, first_failure, run);
      if (failures != 0) {
        ++failed_files;
        UNSCOPED_INFO(name << ": " << failures << " failed, the first: " << first_failure);
      }
    }
  }
  CHECK(run > 0);
  CHECK(failed_files == 0);
}

} // namespace

TEST_CASE("W65816: the committed sample of the SingleStepTests set", "[w65816]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/w65816/single_step_sample.json";
  std::string first_failure;
  int run = 0;
  const int failures = run_file(path, 1 << 20, first_failure, run);
  INFO(first_failure);
  CHECK(failures == 0);
  CHECK(run == 1020); // two cases a file, and one of each of MVN's and MVP's, which are long
}

TEST_CASE("W65816: the SingleStepTests set's first 60 cases an opcode (local)", "[w65816]") { run_local_set(60); }

TEST_CASE("W65816: the whole SingleStepTests set (local)", "[.w65816-full]") { run_local_set(1 << 20); }
