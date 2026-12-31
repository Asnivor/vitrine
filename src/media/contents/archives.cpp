// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/archive_reader.h"
#include "devices/storage/archive/lha/lha.h"
#include "media/contents/contents.h"
#include "media/filesystems/amiga_dos/amiga_text.h"
#include "media/filesystems/archive/archive_files.h"
#include "media/volume/source.h"

#include <algorithm>
#include <format>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;

bool is_slave(std::string_view path) { return upper(path).ends_with(".SLAVE"); }

// What a WHDLoad slave says of its game. It is an Amiga program whose first bytes are WHDLoad's table (whdload.i): the
// mark, its version, then words that point at texts, counted from the table's start.
void add_slave(View file, std::string_view path, std::vector<Fact>& facts) {
  facts.push_back({"WHDLoad slave", archive_text(path)});
  constexpr std::string_view kMark = "WHDLOADS";
  const auto mark = std::search(file.begin(), file.end(), kMark.begin(), kMark.end(),
                                [](std::uint8_t a, char b) { return a == static_cast<std::uint8_t>(b); });
  if (mark == file.end() || mark - file.begin() < 4) {
    return;
  }
  const auto table = file.subspan(static_cast<std::size_t>(mark - file.begin()) - 4);
  const auto word = [&](std::size_t at) {
    return at + 2 <= table.size() ? static_cast<std::size_t>(table[at]) << 8 | table[at + 1] : 0;
  };
  const auto version = word(12);
  if (version < 10) { // the texts came with version 10
    return;
  }
  for (const auto& [at, name] : {std::pair{36, "title"}, std::pair{38, "copyright"}, std::pair{40, "installer"}}) {
    const auto from = word(static_cast<std::size_t>(at));
    if (from == 0 || from >= table.size()) {
      continue;
    }
    const auto text = table.subspan(from);
    const auto end = std::ranges::find(text, std::uint8_t{0});
    std::string line;
    for (const auto b : text.first(std::min<std::size_t>(static_cast<std::size_t>(end - text.begin()), 300))) {
      // a new line, or the mark that ends one in WHDLoad's own window
      line += b == 10 || b == 0xFF ? "; " : b < 32 ? "" : amiga_text(std::span(&b, 1));
    }
    if (!line.empty()) {
      facts.push_back({name, std::move(line)});
    }
  }
}

Contents open_lha(View data) {
  Contents c;
  auto files = std::make_unique<ArchiveFiles>("LHA archive");
  std::vector<Fact> slaves;
  std::size_t damaged = 0;
  for (auto& e : devices::read_lha(data)) {
    if (e.directory) {
      files->add_folder(e.path, std::move(e.date));
      continue;
    }
    if (is_slave(e.path)) {
      add_slave(e.data, e.path, slaves);
    }
    FileData file;
    file.problem = e.cut_short ? "the archive stops before its end" : e.bad_sum ? "its checksum is wrong" : "";
    damaged += file.problem.empty() ? 0 : 1;
    file.bytes = std::move(e.data);
    const auto size = file.bytes.size();
    files->add(e.path, size, std::move(e.date), [file = std::move(file)] { return file; });
  }
  if (files->count() == 0) {
    throw std::runtime_error("nothing in this archive can be unpacked");
  }
  c.facts.push_back({"files", std::to_string(files->count())});
  c.facts.insert(c.facts.end(), slaves.begin(), slaves.end());
  if (damaged != 0) {
    c.problem = std::format("{} of its files came out damaged", damaged);
  }
  c.files = std::move(files);
  return c;
}

Contents open_packed(View data, const std::string& what) {
  constexpr std::uint64_t kLargest = 512u << 20;
  Contents c;
  const auto zip = std::make_shared<const ArchiveReader>(std::as_bytes(data));
  auto files = std::make_unique<ArchiveFiles>(what);
  if (std::ranges::any_of(zip->entries(), [](const auto& e) { return e.encrypted; })) {
    c.problem = "this archive is password protected";
  }
  std::size_t index = 0;
  for (const auto& e : zip->entries()) {
    const auto at = index++;
    const auto path = devices::archive_path(e.name);
    if (e.folder) {
      files->add_folder(path);
      continue;
    }
    const auto read = [zip, at, size = e.size] {
      FileData file;
      if (size > kLargest) {
        file.problem = "it is too large to unpack here";
        return file;
      }
      try {
        const auto bytes = zip->read_at(at);
        const auto* from = reinterpret_cast<const std::uint8_t*>(bytes.data());
        file.bytes.assign(from, from + bytes.size());
      } catch (const std::runtime_error& e) {
        const std::string text(e.what());
        file.problem = text.find("password") != std::string::npos     ? "it is password protected"
                       : text.find("one volume") != std::string::npos ? "it is only one volume of a RAR archive"
                                                                      : "it is damaged";
      }
      return file;
    };
    if (is_slave(path)) {
      add_slave(read().bytes, path, c.facts);
    }
    files->add(path, e.size, {}, read);
  }
  c.facts.insert(c.facts.begin(), {"files", std::to_string(files->count())});
  c.files = std::move(files);
  return c;
}

} // namespace

Contents open_archive(const Format& format, View data) { return format.id == "lha" ? open_lha(data) : open_packed(data, std::string(format.name)); }

} // namespace vitrine::media
