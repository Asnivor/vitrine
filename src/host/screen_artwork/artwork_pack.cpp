// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/screen_artwork/artwork_pack.h"

#include "common/zip_reader.h"
#include "devices/video/screen_artwork/screen_artwork.h"

#include <miniz.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace vitrine::host {
namespace {

using Bytes = std::vector<std::uint8_t>;

// The archive with the files that are used, and nothing else.
[[nodiscard]] Bytes lighter(const Bytes& file) {
  const devices::ScreenArtwork artwork(file);
  const ZipReader zip(std::as_bytes(std::span(file)));
  mz_zip_archive archive{};
  if (!mz_zip_writer_init_heap(&archive, 0, file.size() / 4)) {
    throw std::runtime_error("no memory for a zip archive");
  }
  const std::unique_ptr<mz_zip_archive, decltype(&mz_zip_writer_end)> close(&archive, &mz_zip_writer_end);
  for (const std::string& name : artwork.files_used()) {
    const auto bytes = zip.read(name);
    // (A PNG is packed already.)
    if (!bytes || !mz_zip_writer_add_mem(&archive, name.c_str(), bytes->data(), bytes->size(), MZ_BEST_SPEED)) {
      throw std::runtime_error("could not pack " + name);
    }
  }
  void* data = nullptr;
  std::size_t size = 0;
  if (!mz_zip_writer_finalize_heap_archive(&archive, &data, &size)) {
    throw std::runtime_error("could not finish a zip archive");
  }
  const auto* first = static_cast<const std::uint8_t*>(data);
  Bytes result(first, first + size);
  mz_free(data);
  return result;
}

} // namespace

std::size_t pack_artwork(const ArtworkFiles& files, std::span<const emu::ArtworkItem> games,
                         const std::filesystem::path& folder) {
  const auto matches = files.find(games);
  std::set<std::filesystem::path> done;
  std::size_t count = 0;
  for (std::size_t at = 0; at < games.size(); ++at) {
    const ArtworkMatch& match = matches[at];
    if (!match.found()) {
      continue;
    }
    ++count;
    const bool set = match.how == ArtworkMatch::How::Set;
    auto target = folder / (set ? games[at].set : games[at].id);
    target += match.path.extension();
    if (!done.insert(target).second) {
      continue;
    }
    std::error_code error;
    const auto made = std::filesystem::last_write_time(target, error);
    if (!error && made >= std::filesystem::last_write_time(match.path)) {
      continue;
    }
    std::ifstream in(match.path, std::ios::binary);
    Bytes bytes(std::istreambuf_iterator<char>(in), {});
    if (!in) {
      throw std::runtime_error("could not read " + match.path.string());
    }
    if (bytes.size() > 2 && bytes[0] == 'P' && bytes[1] == 'K') {
      bytes = lighter(bytes);
    }
    std::filesystem::create_directories(folder);
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) {
      throw std::runtime_error("could not write " + target.string());
    }
  }
  return count;
}

} // namespace vitrine::host
