// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/zip_reader.h"

#include <cstring>
#include <miniz.h>
#include <stdexcept>
#include <utility>

namespace vitrine {

struct ZipReader::Impl {
  std::vector<std::byte> data; // miniz reads from this in place
  mz_zip_archive zip{};
  bool open = false;
};

ZipReader::ZipReader(std::span<const std::byte> data) : ZipReader(std::vector<std::byte>(data.begin(), data.end())) {}

ZipReader::ZipReader(std::vector<std::byte>&& data) : impl_(std::make_unique<Impl>()) {
  impl_->data = std::move(data);
  if (!mz_zip_reader_init_mem(&impl_->zip, impl_->data.data(), impl_->data.size(), 0)) {
    throw std::runtime_error("not a zip archive, or a damaged one");
  }
  impl_->open = true;
}

ZipReader::~ZipReader() {
  if (impl_->open) {
    mz_zip_reader_end(&impl_->zip);
  }
}

std::vector<std::string> ZipReader::names() const {
  std::vector<std::string> out;
  const mz_uint count = mz_zip_reader_get_num_files(&impl_->zip);
  for (mz_uint i = 0; i < count; ++i) {
    char name[512];
    mz_zip_reader_get_filename(&impl_->zip, i, name, sizeof name);
    out.emplace_back(name);
  }
  return out;
}

std::vector<ZipReader::Entry> ZipReader::entries() const {
  std::vector<Entry> out;
  for (auto& name : names()) {
    mz_zip_archive_file_stat stat{};
    const auto index = static_cast<mz_uint>(out.size());
    const bool known = mz_zip_reader_file_stat(&impl_->zip, index, &stat) != 0;
    out.push_back({std::move(name), known ? stat.m_uncomp_size : 0,
                   mz_zip_reader_is_file_a_directory(&impl_->zip, index) != 0});
  }
  return out;
}

std::optional<std::vector<std::byte>> ZipReader::read(std::string_view name) const {
  const std::string n(name);
  const int index = mz_zip_reader_locate_file(&impl_->zip, n.c_str(), nullptr, 0);
  if (index < 0) {
    return std::nullopt;
  }
  return read_at(static_cast<std::size_t>(index));
}

std::vector<std::byte> ZipReader::read_at(std::size_t index) const {
  std::size_t size = 0;
  void* data = mz_zip_reader_extract_to_heap(&impl_->zip, static_cast<mz_uint>(index), &size, 0);
  if (data == nullptr) {
    char name[512] = {};
    mz_zip_reader_get_filename(&impl_->zip, static_cast<mz_uint>(index), name, sizeof name);
    throw std::runtime_error("corrupt entry " + std::string(name) + " in the zip archive");
  }
  std::vector<std::byte> out(size);
  if (size != 0) {
    std::memcpy(out.data(), data, size);
  }
  mz_free(data);
  return out;
}

} // namespace vitrine
