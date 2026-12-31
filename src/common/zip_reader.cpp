// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/zip_reader.h"

#include <cstring>
#include <fstream>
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

namespace {

std::vector<std::string> names_in(mz_zip_archive& zip) {
  std::vector<std::string> out;
  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  for (mz_uint i = 0; i < count; ++i) {
    char name[512];
    mz_zip_reader_get_filename(&zip, i, name, sizeof name);
    out.emplace_back(name);
  }
  return out;
}

std::size_t read_from_file(void* opaque, mz_uint64 offset, void* buffer, std::size_t bytes) {
  auto& file = *static_cast<std::ifstream*>(opaque);
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  file.read(static_cast<char*>(buffer), static_cast<std::streamsize>(bytes));
  return static_cast<std::size_t>(file.gcount());
}

} // namespace

std::vector<std::string> ZipReader::names() const { return names_in(impl_->zip); }

std::vector<std::string> zip_file_names(const std::filesystem::path& path) {
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  std::ifstream file(path, std::ios::binary);
  mz_zip_archive zip{};
  zip.m_pRead = read_from_file;
  zip.m_pIO_opaque = &file;
  if (error || !file || !mz_zip_reader_init(&zip, size, 0)) {
    return {};
  }
  auto names = names_in(zip);
  mz_zip_reader_end(&zip);
  return names;
}

std::vector<ZipReader::Entry> ZipReader::entries() const {
  std::vector<Entry> out;
  for (auto& name : names()) {
    mz_zip_archive_file_stat stat{};
    const auto index = static_cast<mz_uint>(out.size());
    const bool known = mz_zip_reader_file_stat(&impl_->zip, index, &stat) != 0;
    out.push_back({std::move(name), known ? stat.m_uncomp_size : 0,
                   mz_zip_reader_is_file_a_directory(&impl_->zip, index) != 0,
                   mz_zip_reader_is_file_encrypted(&impl_->zip, index) != 0});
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
  mz_zip_archive_file_stat stat{};
  if (mz_zip_reader_file_stat(&impl_->zip, static_cast<mz_uint>(index), &stat) != 0 &&
      mz_zip_reader_is_file_encrypted(&impl_->zip, static_cast<mz_uint>(index)) != 0) {
    throw std::runtime_error("this zip entry is password protected");
  }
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
