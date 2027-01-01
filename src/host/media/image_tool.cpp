// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/image_tool.h"

#include "common/archive_reader.h"
#include "host/state/codec.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;

constexpr int kDeepest = 32; // a damaged folder can hold itself

std::string shown(const fs::path& path) { return to_utf8(path); }

// A name nothing has yet in `folder`.
fs::path fresh(const fs::path& folder, const std::string& name) {
  const auto wanted = to_path(media::safe_file_name(name));
  auto path = folder / wanted;
  for (int n = 2; fs::exists(fs::symlink_status(path)); ++n) {
    path = folder / wanted.stem();
    path += " (" + std::to_string(n) + ")";
    path += wanted.extension();
  }
  return path;
}

bool save_one(const media::FilingSystem& files, const media::FileEntry& e, const fs::path& folder,
              const std::function<bool(const SavedFile&)>& saved) {
  const auto data = files.read(e);
  SavedFile s;
  s.path = fresh(folder, e.name);
  s.size = data.bytes.size();
  s.problem = data.problem.empty() && !data.bad.empty() ? "parts of it can't be read" : data.problem;
  std::ofstream out(s.path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.bytes.data()), static_cast<std::streamsize>(data.bytes.size()));
  if (!out.flush()) {
    throw std::runtime_error("can't write " + shown(s.path));
  }
  return saved(s);
}

bool save_folder(const media::FilingSystem& files, const media::FileEntry* from, const fs::path& folder, int depth,
                 const std::function<bool(const SavedFile&)>& saved) {
  fs::create_directories(folder);
  for (const auto& e : files.list(from)) {
    const bool go_on =
        !e.folder ? save_one(files, e, folder, saved)
                  : depth >= kDeepest ||
                        save_folder(files, &e, folder / to_path(media::safe_file_name(e.name)), depth + 1, saved);
    if (!go_on) {
      return false;
    }
  }
  return true;
}

} // namespace

fs::path to_path(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

std::string to_utf8(const fs::path& path) {
  const auto u = path.u8string();
  return {u.begin(), u.end()};
}

fs::path long_path(fs::path path) {
#ifdef _WIN32
  path = fs::absolute(path).lexically_normal().make_preferred();
  if (const auto& text = path.native(); text.size() > 200 && !text.starts_with(L"\\\\")) {
    path = L"\\\\?\\" + text;
  }
#endif
  return path;
}

media::Medium open_image(const fs::path& given) {
  const auto path = long_path(given);
  auto medium = media::open_medium_file(path);
  if (medium.format() == nullptr || medium.format()->kind != media::Kind::Archive || medium.format()->id == "lha") {
    return medium;
  }
  std::ifstream in(path, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  ArchiveReader zip(std::as_bytes(std::span(bytes)), shown(path.filename()));
  zip.open_inner();
  const auto& entries = zip.entries();
  if (std::ranges::any_of(entries, [](const auto& e) { return media::upper(e.name).ends_with(".SLAVE"); })) {
    return medium; // a WHDLoad pack is one thing, whatever its game's files are
  }
  const auto count = std::ranges::count_if(entries, [](const auto& e) { return !e.folder; });
  std::optional<media::Medium> best;
  for (const auto& entry_info : entries) {
    std::optional<std::vector<std::byte>> entry;
    try {
      entry = entry_info.folder ? std::nullopt : zip.read(entry_info.name);
    } catch (const std::runtime_error&) {
      continue;
    }
    if (!entry) {
      continue;
    }
    const auto* from = reinterpret_cast<const std::uint8_t*>(entry->data());
    auto m = media::open_medium({from, from + entry->size()}, entry_info.name);
    // among several files, a name alone doesn't make one the archive's image
    if (m.matches.empty() || (count > 1 && m.matches.front().certainty < media::Certainty::Size)) {
      continue;
    }
    if (!best || m.matches.front().certainty > best->matches.front().certainty) {
      best = std::move(m);
    }
  }
  return best ? std::move(*best) : std::move(medium);
}

void save_files(const media::FilingSystem& files, const media::FileEntry* what, const fs::path& folder,
                const std::function<bool(const SavedFile&)>& saved) {
  const auto to = long_path(folder);
  if (what != nullptr && !what->folder) {
    fs::create_directories(to);
    (void)save_one(files, *what, to, saved);
  } else {
    (void)save_folder(files, what, to, 0, saved);
  }
}

void save_new_file(const fs::path& given, std::span<const std::uint8_t> data) {
  save_new_file({given, {}, [data](std::ostream& out) {
                   out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
                 }});
}

void save_new_file(const media::OutputFile& file) {
  if (file.write == nullptr) {
    save_new_file(file.path, file.bytes);
    return;
  }
  const auto path = long_path(file.path);
  if (fs::exists(fs::symlink_status(path))) {
    throw std::runtime_error(shown(file.path) + " is there already");
  }
  std::ofstream out(path, std::ios::binary);
  try {
    file.write(out);
    if (!out.flush()) {
      throw std::runtime_error("can't write " + shown(file.path));
    }
  } catch (...) {
    if (out.is_open()) {
      out.close();
      std::error_code ignored;
      fs::remove(path, ignored);
    }
    throw;
  }
}

namespace {

media::CopySource gather_from_disk(const fs::path& path, int depth, std::uintmax_t& held) {
  constexpr std::uintmax_t kLargest = 64u << 20, kMost = 256u << 20;
  media::CopySource out;
  out.entry.name = shown(path.filename());
  std::error_code none;
  if (fs::is_directory(path)) {
    out.entry.folder = true;
    std::vector<fs::path> inside;
    for (const auto& e : fs::directory_iterator(path)) {
      inside.push_back(e.path());
    }
    std::ranges::sort(inside);
    for (const auto& p : inside) {
      if (depth < kDeepest) {
        out.inside.push_back(gather_from_disk(p, depth + 1, held));
      }
    }
    return out;
  }
  const auto size = fs::file_size(path, none);
  if (none) {
    throw std::runtime_error("can't read " + out.entry.name);
  }
  if (size > kLargest || size > kMost - held) {
    throw std::runtime_error(out.entry.name + " is too large for a disk");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (in.bad() || !in.is_open()) {
    throw std::runtime_error("can't read " + out.entry.name);
  }
  held += bytes.size();
  out.data.bytes.assign(bytes.begin(), bytes.end());
  out.entry.size = bytes.size();
  const auto time = fs::last_write_time(path, none);
  if (!none) {
#ifdef _LIBCPP_VERSION
    const auto system = std::chrono::file_clock::to_sys(time); // libc++ has no clock_cast yet
#else
    const auto system = std::chrono::clock_cast<std::chrono::system_clock>(time);
#endif
    out.entry.date = std::format("{:%Y-%m-%d %H:%M:%S}", std::chrono::floor<std::chrono::seconds>(system));
  }
  return out;
}

int add_gathered(media::ImageEdit& edit, std::size_t volume, const std::string& folder, const media::CopySource& from) {
  if (!from.entry.folder) {
    (void)edit.add(volume, folder, {from.entry.name, from.data.bytes, {}, from.entry.date});
    return 1;
  }
  const auto name = edit.make_folder(volume, folder, from.entry.name);
  int count = 0;
  for (const auto& inside : from.inside) {
    count += add_gathered(edit, volume, folder.empty() ? name : folder + "/" + name, inside);
  }
  return count;
}

} // namespace

media::CopySource gather_from_disk(const fs::path& given) {
  std::uintmax_t held = 0;
  return gather_from_disk(long_path(given), 0, held);
}

int add_from_disk(media::ImageEdit& edit, std::size_t volume, const std::string& folder, const fs::path& given) {
  return add_gathered(edit, volume, folder, gather_from_disk(given));
}

void save_over(const fs::path& given, std::span<const std::uint8_t> before, std::span<const std::uint8_t> after) {
  const auto path = long_path(given);
  {
    std::ifstream in(path, std::ios::binary);
    std::vector<char> now((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!std::ranges::equal(now, before, {}, [](char c) { return static_cast<std::uint8_t>(c); })) {
      throw std::runtime_error("the image is in an archive, or has changed since it was opened: save it as a new one");
    }
  }
  auto fresh = path, kept = path;
  fresh += ".new";
  kept += ".bak";
  std::error_code none;
  fs::remove(fresh, none);
  save_new_file(fresh, after);
  if (!fs::exists(fs::symlink_status(kept))) {
    fs::copy_file(path, kept);
  }
  fs::rename(fresh, path, none);
  if (none) {
    fs::remove(fresh, none);
    throw std::runtime_error("can't write " + shown(given) + ": is it open somewhere else?");
  }
}

namespace {

bool source_is_unchanged(const fs::path& path, const std::shared_ptr<const media::Source>& before) {
  std::error_code none;
  if (fs::file_size(path, none) != before->size() || none) {
    return false; // its sectors don't start where the file does, or it has grown
  }
  std::ifstream in(path, std::ios::binary);
  constexpr std::size_t kPage = 65536;
  std::vector<std::uint8_t> held(kPage), got(kPage);
  std::uint64_t offset = 0;
  while (offset < before->size()) {
    const auto count = std::min<std::uint64_t>(kPage, before->size() - offset);
    in.seekg(static_cast<std::streamoff>(offset));
    held.resize(static_cast<std::size_t>(count));
    got.resize(static_cast<std::size_t>(count));
    in.read(reinterpret_cast<char*>(held.data()), static_cast<std::streamsize>(count));
    if (!in || !before->read(offset, got)) {
      return false;
    }
    if (!std::ranges::equal(held, got)) {
      return false;
    }
    offset += count;
  }
  return true;
}

void write_changed_units(const fs::path& path, std::uint64_t size,
                         const media::EditSource::Units& changes) {
  std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
  if (!file) {
    throw std::runtime_error("can't be written");
  }
  for (const auto& [unit, bytes] : changes) {
    const auto offset = unit * media::EditSource::kUnit;
    if (offset >= size) {
      continue;
    }
    const auto count = std::min<std::size_t>(media::EditSource::kUnit, static_cast<std::size_t>(size - offset));
    file.seekp(static_cast<std::streamoff>(offset));
    file.write(reinterpret_cast<const char*>(bytes.bytes.data()), static_cast<std::streamsize>(count));
  }
  if (!file.flush()) {
    throw std::runtime_error("it can't be written");
  }
  for (const auto& [unit, bytes] : changes) {
    const auto offset = unit * media::EditSource::kUnit;
    if (offset >= size) {
      continue;
    }
    const auto count = std::min<std::size_t>(media::EditSource::kUnit, static_cast<std::size_t>(size - offset));
    std::array<std::uint8_t, media::EditSource::kUnit> back{};
    file.seekg(static_cast<std::streamoff>(offset));
    file.read(reinterpret_cast<char*>(back.data()), static_cast<std::streamsize>(count));
    if (!file || !std::equal(back.begin(), back.begin() + static_cast<std::ptrdiff_t>(count), bytes.bytes.begin())) {
      throw std::runtime_error("it didn't read back as it was written");
    }
  }
}

} // namespace

void save_over(const fs::path& given, std::shared_ptr<const media::Source> before,
               const media::EditSource::Units& changes) {
  const auto path = long_path(given);
  if (!source_is_unchanged(path, before)) {
    throw std::runtime_error("the image is in an archive, or has changed since it was opened: save it as a new one");
  }
  auto fresh = path, kept = path;
  fresh += ".new";
  kept += ".bak";
  std::error_code none;
  fs::remove(fresh, none);
  try {
    fs::copy_file(path, fresh);
    write_changed_units(fresh, before->size(), changes);
  } catch (const std::exception& e) {
    fs::remove(fresh, none);
    throw std::runtime_error("can't write " + shown(given) + ": " + e.what());
  }
  if (!fs::exists(fs::symlink_status(kept))) {
    fs::copy_file(path, kept);
  }
  fs::rename(fresh, path, none);
  if (none) {
    fs::remove(fresh, none);
    throw std::runtime_error("can't write " + shown(given) + ": is it open somewhere else?");
  }
}

void save_new_over(const fs::path& given, const fs::path& original_path,
                   std::shared_ptr<const media::Source> before, const media::EditSource::Units& changes) {
  const auto path = long_path(fs::absolute(given));
  if (fs::exists(fs::symlink_status(path))) {
    throw std::runtime_error("there is a file of that name already");
  }
  if (!source_is_unchanged(long_path(original_path), before)) {
    throw std::runtime_error("the image is in an archive, has more than its sectors in it, or has changed since it was "
                             "opened: convert it to a plain one first");
  }
  try {
    fs::copy_file(long_path(original_path), path);
    write_changed_units(path, before->size(), changes);
  } catch (const std::exception& e) {
    std::error_code none;
    fs::remove(path, none);
    throw std::runtime_error("can't write " + shown(given) + ": " + e.what());
  }
}


Preview preview(std::span<const std::uint8_t> data, std::size_t lines) {
  Preview p;
  const auto sample = data.first(std::min<std::size_t>(data.size(), 2048));
  const auto printable = [](std::uint8_t b) { return (b >= 32 && b < 127) || b == '\r' || b == '\n' || b == '\t'; };
  // text may end with a machine's own mark or padding, but has little else in it that can't be printed
  p.text = !sample.empty() && std::ranges::count_if(sample, printable) * 20 >= std::ssize(sample) * 19;
  if (p.text) {
    std::string line;
    const auto end_line = [&] {
      p.lines.push_back(std::move(line));
      line.clear();
    };
    for (std::size_t i = 0; i < data.size() && p.lines.size() < lines; ++i) {
      const auto b = data[i];
      if (b == '\n' || b == '\r') { // CR LF, LF or CR
        end_line();
        i += b == '\r' && i + 1 < data.size() && data[i + 1] == '\n' ? 1 : 0;
      } else if (b == '\t') {
        line.append(8 - line.size() % 8, ' ');
      } else if (b >= 32 && b < 127) {
        line += static_cast<char>(b);
      }
      if (line.size() == 80) {
        end_line();
      }
    }
    if (!line.empty() && p.lines.size() < lines) {
      end_line();
    }
    return p;
  }
  for (std::size_t at = 0; at < data.size() && p.lines.size() < lines; at += 16) {
    auto line = std::format("{:06X} ", at);
    std::string characters;
    for (std::size_t i = 0; i < 16; ++i) {
      if (at + i < data.size()) {
        const auto b = data[at + i];
        line += std::format(" {:02X}", b);
        characters += b >= 32 && b < 127 ? static_cast<char>(b) : '.';
      } else {
        line += "   ";
      }
    }
    p.lines.push_back(line + "  " + characters);
  }
  return p;
}

} // namespace vitrine::host
