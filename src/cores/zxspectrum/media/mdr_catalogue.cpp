// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/media/mdr_catalogue.h"

#include <map>

namespace vitrine::cores::zx {

std::uint8_t mdr_checksum(const MicrodriveCartridge& c, int from, int count) {
  unsigned sum = 0;
  for (int i = 0; i < count; ++i) {
    sum += c.at(from + i);
    sum = (sum & 0xFF) + (sum >> 8);  // (ADD then ADC 0: the carry brought round)
  }
  return static_cast<std::uint8_t>(sum == 0xFF ? 0 : sum);
}

emu::DiskInfo::Report mdr_report(const MicrodriveCartridge& c, std::string name) {
  constexpr int kBlock = MicrodriveCartridge::kBlockLength;
  emu::DiskInfo::Report r;
  r.name = std::move(name);
  r.filesystem = "Microdrive";
  r.layout = std::to_string(c.blocks()) + " blocks";
  struct File {
    int size = 0;
    int records = 0;
    bool print = false;
    bool have_header = false;
    std::uint8_t header[9] = {};
  };
  std::map<std::string, File> files;
  std::vector<std::string> order;
  int free_blocks = 0;
  bool named = false;
  for (int b = 0; b < c.blocks(); ++b) {
    const int at = b * kBlock;
    if ((c.at(at) & 0x01) == 0 || mdr_checksum(c, at, 14) != c.at(at + 14)) {
      continue;  // not a formatted block header
    }
    if (!named) {
      for (int i = 0; i < 10; ++i) {
        r.label += static_cast<char>(c.at(at + 4 + i));
      }
      while (!r.label.empty() && r.label.back() == ' ') {
        r.label.pop_back();
      }
      named = true;
    }
    const int rec = at + 15;
    const auto flag = c.at(rec);
    const int length = c.at(rec + 2) | (c.at(rec + 3) << 8);
    if (length == 0) {
      // an empty record: free, or (EOF set) a block FORMAT found bad and took out of use
      free_blocks += (flag & 0x02) == 0 ? 1 : 0;
      continue;
    }
    if (mdr_checksum(c, rec, 14) != c.at(rec + 14) ||
        mdr_checksum(c, rec + 15, MicrodriveCartridge::kDataLength) != c.at(rec + 15 + MicrodriveCartridge::kDataLength)) {
      continue;  // a damaged record (its descriptor or data): CAT passes over it too
    }
    std::string fname;
    for (int i = 0; i < 10; ++i) {
      fname += static_cast<char>(c.at(rec + 4 + i));
    }
    while (!fname.empty() && fname.back() == ' ') {
      fname.pop_back();
    }
    auto [it, fresh] = files.try_emplace(fname);
    if (fresh) {
      order.push_back(fname);
    }
    auto& f = it->second;
    f.size += length;
    ++f.records;
    f.print = f.print || (flag & 0x04) == 0;  // (bit 2 low: a PRINT file, written through a stream)
    if (c.at(rec + 1) == 0 && (flag & 0x04) != 0) {
      f.have_header = true;
      for (int i = 0; i < 9; ++i) {
        f.header[i] = c.at(rec + 15 + i);
      }
    }
  }
  for (const auto& n : order) {
    const auto& f = files[n];
    emu::DiskInfo::File out;
    out.name = n;
    out.size = f.size;
    if (f.print || !f.have_header) {
      out.detail = "Print file";
    } else {
      const auto word = [&](int i) { return f.header[i] | (f.header[i + 1] << 8); };
      switch (f.header[0]) {
      case 0: {
        const int line = word(7);
        out.detail = line < 10000 ? "BASIC LINE " + std::to_string(line) : "BASIC";
        break;
      }
      case 1: out.detail = "Number array"; break;
      case 2: out.detail = "Character array"; break;
      case 3: out.detail = "CODE " + std::to_string(word(3)) + "," + std::to_string(word(1)); break;
      default: out.detail = "Type " + std::to_string(f.header[0]); break;
      }
    }
    r.files.push_back(std::move(out));
  }
  r.free_bytes = free_blocks * MicrodriveCartridge::kDataLength;
  return r;
}

} // namespace vitrine::cores::zx
