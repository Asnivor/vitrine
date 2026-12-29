// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/recompiler/code_memory.h"

#include "devices/cpu/recompiler/emitter.h"

#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#ifdef __APPLE__
#include <pthread.h>
#endif
#endif

namespace vitrine::devices::recompiler {

namespace {

struct Mapping {
  std::uint8_t* write = nullptr;
  std::uint8_t* run = nullptr;
};

#ifdef _WIN32

Mapping map(std::size_t bytes) {
  const auto size = static_cast<unsigned long long>(bytes);
  constexpr unsigned kHalf = 32;
  HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_EXECUTE_READWRITE,
                                      static_cast<DWORD>(size >> kHalf), static_cast<DWORD>(size), nullptr);
  if (section == nullptr) {
    return {};
  }
  void* const write = MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, bytes);
  void* const run = MapViewOfFile(section, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, bytes);
  CloseHandle(section); // the views keep it
  if (write == nullptr || run == nullptr) {
    if (write != nullptr) {
      UnmapViewOfFile(write);
    }
    if (run != nullptr) {
      UnmapViewOfFile(run);
    }
    return {};
  }
  return {static_cast<std::uint8_t*>(write), static_cast<std::uint8_t*>(run)};
}
void unmap(const Mapping& mapping, std::size_t /*bytes*/) {
  UnmapViewOfFile(mapping.write);
  UnmapViewOfFile(mapping.run);
}

#else

#ifdef MAP_JIT
constexpr int kJit = MAP_JIT;
#else
constexpr int kJit = 0;
#endif

Mapping map(std::size_t bytes) {
#ifdef __linux__
  if (const int file = memfd_create("vitrine-code", MFD_CLOEXEC); file >= 0) {
    Mapping both;
    if (ftruncate(file, static_cast<off_t>(bytes)) == 0) {
      void* const write = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
      void* const run = mmap(nullptr, bytes, PROT_READ | PROT_EXEC, MAP_SHARED, file, 0);
      if (write != MAP_FAILED && run != MAP_FAILED) {
        both = {static_cast<std::uint8_t*>(write), static_cast<std::uint8_t*>(run)};
      } else {
        if (write != MAP_FAILED) {
          munmap(write, bytes);
        }
        if (run != MAP_FAILED) {
          munmap(run, bytes);
        }
      }
    }
    close(file);
    if (both.write != nullptr) {
      return both;
    }
  }
#endif
  void* const memory =
      mmap(nullptr, bytes, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | kJit, -1, 0);
  if (memory == MAP_FAILED) {
    return {};
  }
  return {static_cast<std::uint8_t*>(memory), static_cast<std::uint8_t*>(memory)};
}
void unmap(const Mapping& mapping, std::size_t bytes) {
  munmap(mapping.write, bytes);
  if (mapping.run != mapping.write) {
    munmap(mapping.run, bytes);
  }
}

#endif

} // namespace

CodeMemory::CodeMemory(std::size_t bytes) {
  if (!Emitter::supported()) {
    return;
  }
  const Mapping mapping = map(bytes);
  if (mapping.write == nullptr) {
    return;
  }
  write_ = mapping.write;
  run_ = mapping.run;
  size_ = bytes;
}

CodeMemory::~CodeMemory() {
  if (write_ != nullptr) {
    unmap({write_, run_}, size_);
  }
}

// Not static, though only Apple's need them: they are about this memory.
// NOLINTBEGIN(readability-convert-member-functions-to-static)
void CodeMemory::begin_writing() {
#if defined(__APPLE__) && defined(__aarch64__)
  pthread_jit_write_protect_np(0);
#endif
}
void CodeMemory::end_writing() {
#if defined(__APPLE__) && defined(__aarch64__)
  pthread_jit_write_protect_np(1);
#endif
}
// NOLINTEND(readability-convert-member-functions-to-static)

void CodeMemory::take(std::size_t bytes) {
  constexpr std::size_t kAlign = 16;
  used_ = std::min(size_, (used_ + bytes + kAlign - 1) & ~(kAlign - 1));
}

} // namespace vitrine::devices::recompiler
