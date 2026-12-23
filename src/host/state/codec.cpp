// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/state/codec.h"

#include <miniz.h>
#include <zstd.h>

#include <cstring>
#include <stdexcept>
#include <string>

namespace vitrine::host {

std::vector<std::byte> zstd_compress(std::span<const std::byte> data, int level) {
  std::vector<std::byte> out(ZSTD_compressBound(data.size()));
  const std::size_t n = ZSTD_compress(out.data(), out.size(), data.data(), data.size(), level);
  if (ZSTD_isError(n) != 0) {
    throw std::runtime_error(std::string("zstd compression failed: ") + ZSTD_getErrorName(n));
  }
  out.resize(n);
  return out;
}

void zstd_decompress_into(std::span<const std::byte> data, std::vector<std::byte>& out) {
  const unsigned long long size = ZSTD_getFrameContentSize(data.data(), data.size());
  if (size == ZSTD_CONTENTSIZE_ERROR || size == ZSTD_CONTENTSIZE_UNKNOWN) {
    throw std::runtime_error("corrupt zstd data");
  }
  out.resize(static_cast<std::size_t>(size));
  const std::size_t n = ZSTD_decompress(out.data(), out.size(), data.data(), data.size());
  if (ZSTD_isError(n) != 0 || n != size) {
    throw std::runtime_error("corrupt zstd data");
  }
}

std::vector<std::byte> zstd_decompress(std::span<const std::byte> data) {
  std::vector<std::byte> out;
  zstd_decompress_into(data, out);
  return out;
}

std::vector<std::byte> encode_png(const emu::VideoView& video) {
  if (video.pixels == nullptr || video.width <= 0 || video.height <= 0) {
    return {};
  }
  std::vector<unsigned char> rgb(static_cast<std::size_t>(video.width) * video.height * 3);
  std::size_t o = 0;
  for (int y = 0; y < video.height; ++y) {
    for (const std::uint32_t p : video.row(y)) {
      rgb[o++] = static_cast<unsigned char>(p >> 16);
      rgb[o++] = static_cast<unsigned char>(p >> 8);
      rgb[o++] = static_cast<unsigned char>(p);
    }
  }
  std::size_t length = 0;
  void* png = tdefl_write_image_to_png_file_in_memory_ex(rgb.data(), video.width, video.height, 3, &length,
                                                         MZ_DEFAULT_LEVEL, MZ_FALSE);
  if (png == nullptr) {
    throw std::runtime_error("PNG encoding failed");
  }
  std::vector<std::byte> out(length);
  std::memcpy(out.data(), png, length);
  mz_free(png);
  return out;
}

// ---- zip ------------------------------------------------------------------------------------

struct ZipWriter::Impl {
  mz_zip_archive zip{};
};

ZipWriter::ZipWriter() : impl_(std::make_unique<Impl>()) {
  if (!mz_zip_writer_init_heap(&impl_->zip, 0, 64 * 1024)) {
    throw std::runtime_error("could not start a zip archive");
  }
}

ZipWriter::~ZipWriter() { mz_zip_writer_end(&impl_->zip); }

void ZipWriter::add(std::string_view name, std::span<const std::byte> data, bool deflate) {
  const std::string n(name);
  const mz_uint flags = deflate ? MZ_DEFAULT_LEVEL : MZ_NO_COMPRESSION;
  if (!mz_zip_writer_add_mem(&impl_->zip, n.c_str(), data.data(), data.size(), flags)) {
    throw std::runtime_error("could not add " + n + " to the zip archive");
  }
}

void ZipWriter::add_text(std::string_view name, std::string_view text) { add(name, as_bytes(text), true); }

std::vector<std::byte> ZipWriter::finish() {
  void* buffer = nullptr;
  std::size_t size = 0;
  if (!mz_zip_writer_finalize_heap_archive(&impl_->zip, &buffer, &size)) {
    throw std::runtime_error("could not finish the zip archive");
  }
  std::vector<std::byte> out(size);
  std::memcpy(out.data(), buffer, size);
  return out;  // the heap buffer belongs to the archive and is freed by mz_zip_writer_end()
}

} // namespace vitrine::host
