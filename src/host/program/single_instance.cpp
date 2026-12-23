// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/program/single_instance.h"

#include "host/media/image_tool.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;

constexpr const char* kNote = ".open"; // a note's ending, once it is whole
constexpr std::size_t kMostFiles = 1000;

} // namespace

SingleInstance::SingleInstance(const fs::path& folder) : folder_(folder / "running") {
  std::error_code none;
  fs::create_directories(folder_, none);
  const auto file = folder_ / "lock";
#ifdef _WIN32
  const auto handle =
      CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (handle != INVALID_HANDLE_VALUE) {
    lock_ = reinterpret_cast<std::intptr_t>(handle);
  } else {
    first_ = GetLastError() != ERROR_SHARING_VIOLATION;
  }
#else
  const int descriptor = ::open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (descriptor >= 0 && ::flock(descriptor, LOCK_EX | LOCK_NB) != 0) {
    ::close(descriptor);
    first_ = false;
  } else {
    lock_ = descriptor;
  }
#endif
  if (first_) {
    (void)take(); // left for one that ended before it saw them
  }
}

SingleInstance::~SingleInstance() {
  if (lock_ == -1) {
    return;
  }
#ifdef _WIN32
  CloseHandle(reinterpret_cast<HANDLE>(lock_));
#else
  ::close(static_cast<int>(lock_));
#endif
}

bool SingleInstance::hand_over(const std::vector<fs::path>& files) const {
  const auto name = std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
  const auto draft = folder_ / (name + ".part");
  {
    std::ofstream out(draft, std::ios::binary);
    for (const auto& file : files) {
      std::error_code none;
      const auto whole = fs::absolute(file, none);
      out << to_utf8(none ? file : whole) << '\n';
    }
    if (!out.flush()) {
      return false;
    }
  }
#ifdef _WIN32
  AllowSetForegroundWindow(ASFW_ANY); // the user has just started this one, so it may pass the front on
#endif
  std::error_code failed;
  fs::rename(draft, folder_ / (name + kNote), failed);
  return !failed;
}

std::optional<std::vector<fs::path>> SingleInstance::take() const {
  std::vector<fs::path> notes;
  std::error_code none;
  for (fs::directory_iterator it(folder_, none), end; !none && it != end; it.increment(none)) {
    if (it->path().extension() == kNote) {
      notes.push_back(it->path());
    }
  }
  if (notes.empty()) {
    return std::nullopt;
  }
  std::ranges::sort(notes);
  std::vector<fs::path> files;
  for (const auto& note : notes) {
    {
      std::ifstream in(note, std::ios::binary);
      std::string line;
      while (files.size() < kMostFiles && std::getline(in, line)) {
        if (!line.empty()) {
          files.push_back(to_path(line));
        }
      }
    }
    fs::remove(note, none);
  }
  return files;
}

} // namespace vitrine::host
