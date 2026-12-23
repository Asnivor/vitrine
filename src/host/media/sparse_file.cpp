// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/sparse_file.h"

#include "host/media/image_tool.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <vector>

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <winioctl.h>
// clang-format on
#endif

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;

// Windows fills a file up to where it is written, unless it is told that the empty parts are to stay so.
bool leave_gaps([[maybe_unused]] const fs::path& path) {
#ifdef _WIN32
  const HANDLE file =
      CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD none = 0;
  const bool done = DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &none, nullptr) != 0;
  CloseHandle(file);
  return done;
#else
  return true; // what else it runs on does so by itself
#endif
}

void write_pieces(const fs::path& path, const media::SparseImage& image) {
  std::uint64_t held = 0;
  for (const auto& [at, bytes] : image.pieces) {
    held += bytes.size();
  }
  const auto needed = leave_gaps(path) ? held : image.size;
  std::error_code unknown;
  if (const auto space = fs::space(path.parent_path(), unknown); !unknown && space.available < needed) {
    throw std::runtime_error("there isn't room for it on this computer's disk");
  }
  fs::resize_file(path, image.size);
  std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
  for (const auto& [at, bytes] : image.pieces) {
    file.seekp(static_cast<std::streamoff>(at));
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  if (!file.flush()) {
    throw std::runtime_error("it can't be written");
  }
  std::vector<char> back;
  for (const auto& [at, bytes] : image.pieces) {
    back.resize(bytes.size());
    file.seekg(static_cast<std::streamoff>(at));
    file.read(back.data(), static_cast<std::streamsize>(back.size()));
    if (!file || !std::ranges::equal(back, bytes, {}, [](char c) { return static_cast<std::uint8_t>(c); })) {
      throw std::runtime_error("it didn't read back as it was written");
    }
  }
}

} // namespace

void save_new_image(const fs::path& given, const media::SparseImage& image) {
  const auto path = long_path(fs::absolute(given));
  save_new_file(path, {}); // it must not be there yet
  try {
    write_pieces(path, image);
  } catch (const std::exception& e) {
    std::error_code none;
    fs::remove(path, none);
    throw std::runtime_error("can't write " + to_utf8(given) + ": " + e.what());
  }
}

} // namespace vitrine::host
