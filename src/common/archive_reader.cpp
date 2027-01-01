// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/archive_reader.h"

#include "common/recording_file.h"
#include "common/zip_reader.h"

#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cctype>
#include <format>
#include <stdexcept>
#include <utility>

namespace vitrine {
namespace {

using Bytes = std::vector<std::byte>;

constexpr std::uint64_t kLargestUnpacked = 4ull << 30; // the files of one archive together
constexpr std::size_t kMostInner = 200;                // archives in an archive

std::string lower_extension(std::string_view name) {
  const auto dot = name.find_last_of("./\\");
  if (dot == std::string_view::npos || name[dot] != '.') {
    return {};
  }
  std::string out(name.substr(dot + 1));
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string_view file_part(std::string_view name) {
  const auto from = name.find_last_of("/\\");
  return from == std::string_view::npos ? name : name.substr(from + 1);
}

bool is_about(std::string_view name) {
  constexpr auto kAbout =
      std::to_array<std::string_view>({"txt", "nfo", "diz", "md", "htm", "html", "url", "jpg", "jpeg", "png", "gif"});
  return std::ranges::find(kAbout, lower_extension(name)) != kAbout.end();
}

bool starts(std::span<const std::byte> data, std::string_view mark) {
  return data.size() >= mark.size() && std::equal(mark.begin(), mark.end(), data.begin(), [](char a, std::byte b) {
           return static_cast<std::byte>(a) == b;
         });
}

// Packed without an archive's list of files: gzip, bzip2, xz.
bool is_packed_stream(std::span<const std::byte> data) {
  return starts(data, "\x1F\x8B") || starts(data, "BZh") || starts(data, std::string_view("\xFD\x37zXZ\0", 6));
}

struct FreeArchive {
  void operator()(archive* a) const { archive_read_free(a); }
};
using Handle = std::unique_ptr<archive, FreeArchive>;

std::runtime_error damaged(archive* a) {
  const char* why = archive_error_string(a);
  const std::string text = why != nullptr ? why : "it is damaged";
  std::string lower(text);
  std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower.find("encrypted") != std::string::npos || lower.find("password") != std::string::npos) {
    return std::runtime_error("this archive is password protected");
  }
  if ((archive_format(a) == ARCHIVE_FORMAT_RAR || archive_format(a) == ARCHIVE_FORMAT_RAR_V5) &&
      (lower.find("volume") != std::string::npos || lower.find("multi-volume") != std::string::npos)) {
    return std::runtime_error("it is only one volume of a RAR archive");
  }
  return std::runtime_error(std::string("this archive can't be read: ") + text);
}

Handle open(std::span<const std::byte> data) {
  Handle a(archive_read_new());
  if (!a) {
    throw std::runtime_error("no memory for an archive");
  }
  archive_read_support_format_7zip(a.get());
  archive_read_support_format_rar(a.get());
  archive_read_support_format_rar5(a.get());
  archive_read_support_format_lha(a.get());
  archive_read_support_format_tar(a.get());
  if (is_packed_stream(data)) { // else anything at all would do for an archive
    archive_read_support_filter_gzip(a.get());
    archive_read_support_filter_bzip2(a.get());
    archive_read_support_filter_xz(a.get());
    archive_read_support_format_raw(a.get());
  }
  if (archive_read_open_memory(a.get(), data.data(), data.size()) != ARCHIVE_OK) {
    throw damaged(a.get());
  }
  return a;
}

// The next file's header, or nullptr after the last.
archive_entry* next(archive* a) {
  archive_entry* entry = nullptr;
  const int result = archive_read_next_header(a, &entry);
  if (result == ARCHIVE_EOF) {
    return nullptr;
  }
  if (result == ARCHIVE_RETRY &&
      (archive_format(a) == ARCHIVE_FORMAT_RAR || archive_format(a) == ARCHIVE_FORMAT_RAR_V5)) {
    throw std::runtime_error("it is only one volume of a RAR archive");
  }
  if (result < ARCHIVE_WARN) {
    throw damaged(a);
  }
  return entry;
}

std::string name_of(archive_entry* entry, std::size_t number) {
  const char* name = archive_entry_pathname_utf8(entry);
  if (name == nullptr) {
    name = archive_entry_pathname(entry); // in some other character set
  }
  std::string out = name != nullptr ? name : std::format("file {}", number + 1);
  std::ranges::replace(out, '\\', '/');
  return out;
}

Bytes contents(archive* a, std::uint64_t& room) {
  Bytes out;
  const void* block = nullptr;
  std::size_t size = 0;
  la_int64_t offset = 0;
  while (true) {
    const int result = archive_read_data_block(a, &block, &size, &offset);
    if (result == ARCHIVE_EOF) {
      return out;
    }
    if (result < ARCHIVE_WARN) {
      throw damaged(a);
    }
    const auto end = static_cast<std::uint64_t>(offset) + size;
    if (offset < 0 || end > room) {
      throw std::runtime_error("this archive's files are too large to unpack");
    }
    out.resize(std::max(out.size(), static_cast<std::size_t>(end)));
    std::copy_n(static_cast<const std::byte*>(block), size, out.begin() + static_cast<std::ptrdiff_t>(offset));
  }
}

} // namespace

struct ArchiveReader::Impl {
  Bytes data;
  bool recording = false; // data is one
  std::unique_ptr<ZipReader> zip;
  std::vector<Entry> entries;
  // All but a zip are packed as one stream, so the first file read unpacks them all. (Reading it again from its start
  // for every file would take far longer.)
  mutable std::vector<Bytes> unpacked;
  mutable std::string problem; // what stopped the unpacking
  mutable bool tried = false;
  // The archives in this one, and where each entry is: which of them, and its place there.
  std::vector<std::unique_ptr<ArchiveReader>> inner;
  std::vector<std::pair<std::size_t, std::size_t>> places;

  void list(std::string_view name) {
    if (recording) {
      name = file_part(name);
      entries.push_back({std::string(name.substr(0, name.rfind('.'))) + ".wav", recording_wav_size(data), false});
      return;
    }
    const auto a = open(data);
    const bool packed_alone = is_packed_stream(data);
    while (auto* entry = next(a.get())) {
      Entry e{name_of(entry, entries.size()),
              archive_entry_size_is_set(entry) != 0 ? static_cast<std::uint64_t>(archive_entry_size(entry)) : 0,
              archive_entry_filetype(entry) == AE_IFDIR,
              archive_entry_is_data_encrypted(entry) != 0 || archive_entry_is_metadata_encrypted(entry) != 0};
      if (e.folder && !e.name.ends_with('/')) {
        e.name += '/';
      }
      if (packed_alone && archive_format(a.get()) == ARCHIVE_FORMAT_RAW && !name.empty()) {
        name = file_part(name);
        e.name = std::string(name.substr(0, name.rfind('.')));
      }
      entries.push_back(std::move(e));
    }
  }

  void unpack() const {
    tried = true;
    std::uint64_t room = kLargestUnpacked;
    try {
      const auto a = open(data);
      while (next(a.get()) != nullptr) {
        auto file = contents(a.get(), room);
        room -= file.size();
        unpacked.push_back(std::move(file));
      }
    } catch (const std::runtime_error& e) {
      problem = e.what();
    }
  }

  [[nodiscard]] Bytes own(std::size_t index) const {
    if (zip) {
      return zip->read_at(index);
    }
    if (recording) {
      return recording_to_wav(data);
    }
    if (!tried) {
      unpack();
    }
    if (index >= unpacked.size()) {
      throw std::runtime_error(problem);
    }
    return unpacked[index];
  }

  bool open_inner() {
    std::vector<std::size_t> archives;
    for (std::size_t i = 0; i < entries.size(); ++i) {
      if (is_macintosh_extra(entries[i].name)) {
        continue;
      }
      if (has_archive_name(entries[i].name)) {
        archives.push_back(i);
      } else if (!entries[i].folder && !is_about(entries[i].name)) {
        return false;
      }
    }
    if (archives.empty() || archives.size() > kMostInner) {
      return false;
    }
    std::vector<Entry> files;
    try {
      for (const auto at : archives) {
        const auto& name = entries[at].name;
        auto reader = std::make_unique<ArchiveReader>(own(at), name);
        for (std::size_t i = 0; i < reader->entries().size(); ++i) {
          const auto& e = reader->entries()[i];
          files.push_back({name + "/" + e.name, e.size, e.folder, e.encrypted});
          places.emplace_back(inner.size(), i);
        }
        inner.push_back(std::move(reader));
      }
    } catch (const std::runtime_error&) { // not all are archives after all
      inner.clear();
      places.clear();
      return false;
    }
    entries = std::move(files);
    return true;
  }
};

ArchiveReader::ArchiveReader(std::span<const std::byte> data, std::string_view name)
    : ArchiveReader(Bytes(data.begin(), data.end()), name) {}

ArchiveReader::ArchiveReader(std::vector<std::byte>&& data, std::string_view name) : impl_(std::make_unique<Impl>()) {
  if (starts(data, "PK")) {
    impl_->zip = std::make_unique<ZipReader>(std::move(data));
    for (auto& e : impl_->zip->entries()) {
      impl_->entries.push_back({std::move(e.name), e.size, e.folder, e.encrypted});
    }
  } else {
    impl_->data = std::move(data);
    impl_->recording = is_packed_recording(impl_->data);
    impl_->list(name);
  }
}

ArchiveReader::~ArchiveReader() = default;

bool ArchiveReader::open_inner() { return impl_->inner.empty() && impl_->open_inner(); }

std::vector<std::string> ArchiveReader::names() const {
  std::vector<std::string> out;
  for (const auto& e : impl_->entries) {
    out.push_back(e.name);
  }
  return out;
}

const std::vector<ArchiveReader::Entry>& ArchiveReader::entries() const { return impl_->entries; }

std::optional<std::vector<std::byte>> ArchiveReader::read(std::string_view name) const {
  const auto at = std::ranges::find(impl_->entries, name, &Entry::name);
  if (at != impl_->entries.end()) {
    return read_at(static_cast<std::size_t>(at - impl_->entries.begin()));
  }
  for (std::size_t i = 0; impl_->inner.empty() && i < impl_->entries.size(); ++i) {
    const auto& archive = impl_->entries[i].name;
    if (has_archive_name(archive) && name.starts_with(archive + "/")) {
      return ArchiveReader(impl_->own(i), archive).read(name.substr(archive.size() + 1));
    }
  }
  return std::nullopt;
}

std::vector<std::byte> ArchiveReader::read_at(std::size_t index) const {
  if (index >= impl_->entries.size()) {
    throw std::runtime_error("no such file in this archive");
  }
  if (!impl_->inner.empty()) {
    const auto [which, place] = impl_->places[index];
    return impl_->inner[which]->read_at(place);
  }
  return impl_->own(index);
}

bool is_macintosh_extra(std::string_view name) {
  return name.starts_with("__MACOSX/") || file_part(name).starts_with("._");
}

std::span<const std::string_view> archive_extensions() {
  static constexpr auto kArchives = std::to_array<std::string_view>(
      {"zip", "7z", "rar", "lha", "lzh", "gz", "tgz", "bz2", "xz", "tar", "aif", "aiff", "aifc", "flac"});
  return kArchives;
}

bool has_archive_name(std::string_view name) {
  return std::ranges::find(archive_extensions(), lower_extension(name)) != archive_extensions().end();
}

} // namespace vitrine
