// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::zx::tools {

// A Z80 assembler just big enough for the loaders: bytes, words and labelled jumps.
class Asm {
public:
  explicit Asm(int origin) : origin_(origin) {}
  Asm& b(std::initializer_list<int> bytes) {
    for (const int x : bytes) {
      out_.push_back(static_cast<std::uint8_t>(x));
    }
    return *this;
  }
  Asm& bytes(const std::vector<std::uint8_t>& data) {
    out_.insert(out_.end(), data.begin(), data.end());
    return *this;
  }
  Asm& w(int word) { return b({word & 0xFF, (word >> 8) & 0xFF}); }
  Asm& label(const std::string& name) {
    labels_[name] = here();
    return *this;
  }
  // JR / JR cc to a label (opcode, then a displacement fixed up later)
  Asm& jr(int opcode, const std::string& target) {
    b({opcode, 0});
    rel_.push_back({out_.size() - 1, target});
    return *this;
  }
  // an absolute address of a label, plus `offset` (fixed up later)
  Asm& addr(const std::string& target, int offset = 0) {
    abs_.push_back({out_.size(), target});
    abs_offset_.push_back(offset);
    return w(0);
  }
  [[nodiscard]] int here() const { return origin_ + static_cast<int>(out_.size()); }
  [[nodiscard]] int address_of(const std::string& name) const { return labels_.at(name); }
  [[nodiscard]] std::vector<std::uint8_t> finish() const {
    auto bytes = out_;
    for (const auto& [at, target] : rel_) {
      const int d = labels_.at(target) - (origin_ + static_cast<int>(at) + 1);
      if (d < -128 || d > 127) {
        throw std::logic_error("jump out of range: " + target);
      }
      bytes[at] = static_cast<std::uint8_t>(d & 0xFF);
    }
    for (std::size_t i = 0; i < abs_.size(); ++i) {
      const auto& [at, target] = abs_[i];
      const int a = labels_.at(target) + abs_offset_[i];
      bytes[at] = static_cast<std::uint8_t>(a & 0xFF);
      bytes[at + 1] = static_cast<std::uint8_t>(a >> 8);
    }
    return bytes;
  }

  // a few instructions with operands
  Asm& ld_a(int n) { return b({0x3E, n & 0xFF}); }
  Asm& ld_bc(int nn) { return b({0x01}).w(nn); }
  Asm& ld_de(int nn) { return b({0x11}).w(nn); }
  Asm& ld_hl(int nn) { return b({0x21}).w(nn); }
  Asm& ld_sp(int nn) { return b({0x31}).w(nn); }
  Asm& out_c_a() { return b({0xED, 0x79}); }
  Asm& ldir() { return b({0xED, 0xB0}); }
  Asm& call(int nn) { return b({0xCD}).w(nn); }
  Asm& call(const std::string& target) { return b({0xCD}).addr(target); }
  Asm& jp(int nn) { return b({0xC3}).w(nn); }
  Asm& jp_p(const std::string& target) { return b({0xF2}).addr(target); }  // JP P: the FDC not ready
  Asm& jp_z(const std::string& target) { return b({0xCA}).addr(target); }
  // fill `count` bytes from `at` with `value`
  Asm& fill(int at, int count, int value) {
    ld_hl(at).b({0x36, value & 0xFF}).ld_de(at + 1).ld_bc(count - 1).ldir();
    return *this;
  }

  // The uPD765's execution phase, reading into (HL) until it stops sending, then its seven result
  // bytes. Polled from uncontended memory: 78 T-states a byte, inside the 112 the drive allows.
  Asm& fdc_read(const std::string& tag) {
    b({0x0E, 0xFD});                                                     // LD C,&FD
    label(tag + "x").b({0x06, 0x2F});                                    // LD B,&2F (status)
    label(tag + "w").b({0xED, 0x78}).jp_p(tag + "w");                    // IN A,(C) : JP P (not ready)
    b({0xE6, 0x20}).jr(0x28, tag + "r");                                 // AND &20 : JR Z (execution over)
    b({0x06, 0x3F, 0xED, 0xA2}).jr(0x18, tag + "x");                     // LD B,&3F : INI : JR
    label(tag + "r").b({0x1E, 0x07});                                    // LD E,7
    label(tag + "y").b({0x06, 0x2F});
    label(tag + "v").b({0xED, 0x78}).jp_p(tag + "v");
    b({0x06, 0x3F, 0xED, 0x78, 0x1D}).jr(0x20, tag + "y");               // LD B,&3F : IN A,(C) : DEC E : JR NZ
    return *this;
  }

private:
  int origin_;
  std::vector<std::uint8_t> out_;
  std::map<std::string, int> labels_;
  std::vector<std::pair<std::size_t, std::string>> rel_;
  std::vector<std::pair<std::size_t, std::string>> abs_;
  std::vector<int> abs_offset_;
};

} // namespace vitrine::cores::zx::tools
