// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/disc_file.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <utility>

namespace vitrine::devices::optical {
namespace {

// How much of `wanted` there is from `offset` on.
std::size_t there(std::uint64_t offset, std::size_t wanted, std::uint64_t size) {
  return offset >= size ? 0 : static_cast<std::size_t>(std::min<std::uint64_t>(wanted, size - offset));
}

class InMemory final : public DiscFile {
public:
  explicit InMemory(std::shared_ptr<const std::vector<std::uint8_t>> bytes) : bytes_(std::move(bytes)) {}
  [[nodiscard]] std::uint64_t size() const override { return bytes_->size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    const std::size_t count = there(offset, out.size(), size());
    if (count != 0) {
      std::copy_n(bytes_->begin() + static_cast<std::ptrdiff_t>(offset), count, out.begin());
    }
    return count == out.size();
  }

private:
  std::shared_ptr<const std::vector<std::uint8_t>> bytes_;
};

class OnDisk final : public DiscFile {
public:
  explicit OnDisk(const std::filesystem::path& path) : file_(path, std::ios::binary | std::ios::ate) {
    if (!file_) {
      throw std::runtime_error("The disc's file can't be read.");
    }
    size_ = static_cast<std::uint64_t>(file_.tellg());
  }
  [[nodiscard]] std::uint64_t size() const override { return size_; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    const std::size_t count = there(offset, out.size(), size_);
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset));
    file_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(count));
    return file_.good() && count == out.size();
  }

private:
  mutable std::ifstream file_;
  std::uint64_t size_ = 0;
};

class Part final : public DiscFile {
public:
  Part(Ptr whole, std::uint64_t offset, std::uint64_t size) : whole_(std::move(whole)), offset_(offset), size_(size) {
    if (offset > whole_->size() || size > whole_->size() - offset) {
      throw std::runtime_error("The disc's image is cut short.");
    }
  }
  [[nodiscard]] std::uint64_t size() const override { return size_; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    const std::size_t count = there(offset, out.size(), size_);
    return whole_->read(offset_ + offset, out.first(count)) && count == out.size();
  }

private:
  Ptr whole_;
  std::uint64_t offset_;
  std::uint64_t size_;
};

class Zeros final : public DiscFile {
public:
  explicit Zeros(std::uint64_t size) : size_(size) {}
  [[nodiscard]] std::uint64_t size() const override { return size_; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    const std::size_t count = there(offset, out.size(), size_);
    std::fill_n(out.begin(), count, std::uint8_t{0});
    return count == out.size();
  }

private:
  std::uint64_t size_;
};

} // namespace

DiscFile::Ptr DiscFile::of(std::vector<std::uint8_t> bytes) {
  return of(std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes)));
}
DiscFile::Ptr DiscFile::of(std::shared_ptr<const std::vector<std::uint8_t>> bytes) {
  return std::make_shared<const InMemory>(std::move(bytes));
}
DiscFile::Ptr DiscFile::open(const std::filesystem::path& path) { return std::make_shared<const OnDisk>(path); }
DiscFile::Ptr DiscFile::part(Ptr whole, std::uint64_t offset, std::uint64_t size) {
  return std::make_shared<const Part>(std::move(whole), offset, size);
}
DiscFile::Ptr DiscFile::zeros(std::uint64_t size) { return std::make_shared<const Zeros>(size); }

} // namespace vitrine::devices::optical
