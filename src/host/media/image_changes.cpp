// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/image_changes.h"

#include "common/hash.h"
#include "common/long_path.h"
#include "common/sha1.h"
#include "host/media/media_files.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace vitrine::host {

namespace {

// The file: the magic, a version (4 bytes), flags (4), the image's size (8), its identity (40 hex digits), the number
// of parts (8), each part's offset (8), length (4) and bytes, then a SHA-1 of everything before it (20). Integers are
// little-endian.
constexpr std::string_view kMagic = "VTDISK\r\n";
constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kGoingIn = 1;
constexpr std::size_t kIdentityLength = 40;
constexpr std::size_t kDigestLength = 20;
constexpr int kMaxDeferred = 15; // looks before a machine that never stops writing is saved anyway

std::string utf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return {u.begin(), u.end()};
}

std::filesystem::path with_suffix(std::filesystem::path path, const char* suffix) {
  path += suffix;
  return path;
}

std::filesystem::path backup_path(const std::filesystem::path& file) { return with_suffix(file, ".bak"); }

// Writes to a stream and a digest together.
class DigestWriter {
public:
  explicit DigestWriter(std::ostream& out) : out_(out) {}
  void bytes(std::span<const std::uint8_t> data) {
    out_.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    sha_.update(std::as_bytes(data));
  }
  void text(std::string_view s) { bytes({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }
  void number(std::uint64_t value, int size) {
    std::array<std::uint8_t, 8> le{};
    for (int b = 0; b < size; ++b) {
      le[static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(value >> (8 * b));
    }
    bytes(std::span(le).first(static_cast<std::size_t>(size)));
  }
  void finish() {
    const auto digest = sha_.digest();
    out_.write(reinterpret_cast<const char*>(digest.data()), static_cast<std::streamsize>(digest.size()));
  }

private:
  std::ostream& out_;
  Sha1 sha_;
};

std::uint64_t hash_parts(const std::vector<ImageChanges::Part>& parts) {
  std::uint64_t hash = 0;
  for (const auto& part : parts) {
    const std::array<std::uint64_t, 3> link{hash, part.offset, fnv1a64(std::as_bytes(std::span(part.bytes)))};
    hash = fnv1a64(std::as_bytes(std::span(link)));
  }
  return hash;
}

void say(const emu::MessageSink& message, const std::string& text) {
  if (message) {
    message(text);
  }
}

} // namespace

std::filesystem::path image_changes_path(const std::filesystem::path& image) { return with_suffix(image, ".vtd"); }

std::optional<ImageChanges> load_image_changes(const std::filesystem::path& file) {
  std::error_code ec;
  if (!std::filesystem::exists(long_path(file), ec)) {
    return std::nullopt;
  }
  const auto size = std::filesystem::file_size(long_path(file), ec);
  std::ifstream in(long_path(file), std::ios::binary);
  const auto damaged = [&] { return std::runtime_error("\"" + utf8(file.filename()) + "\" is damaged"); };
  constexpr std::size_t kHeader = 8 + 4 + 4 + 8 + kIdentityLength + 8;
  if (ec || !in) {
    throw std::runtime_error("\"" + utf8(file.filename()) + "\" can't be read");
  }
  if (size < kHeader + kDigestLength) {
    throw damaged();
  }
  std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
  if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
    throw std::runtime_error("\"" + utf8(file.filename()) + "\" can't be read");
  }
  const auto body = std::span<const std::uint8_t>(data).first(data.size() - kDigestLength);
  Sha1 sha;
  sha.update(std::as_bytes(body));
  if (!std::ranges::equal(sha.digest(), std::span(data).last(kDigestLength)) ||
      !std::equal(kMagic.begin(), kMagic.end(), body.begin())) {
    throw damaged();
  }
  std::size_t at = kMagic.size();
  const auto number = [&](int bytes) {
    if (body.size() - at < static_cast<std::size_t>(bytes)) {
      throw damaged();
    }
    std::uint64_t value = 0;
    for (int b = 0; b < bytes; ++b) {
      value |= static_cast<std::uint64_t>(body[at++]) << (8 * b);
    }
    return value;
  };
  if (number(4) != kVersion) {
    throw std::runtime_error("\"" + utf8(file.filename()) + "\" is from a newer Vitrine");
  }
  ImageChanges changes;
  changes.going_in = (number(4) & kGoingIn) != 0;
  changes.image_size = number(8);
  changes.image_identity.assign(body.begin() + static_cast<std::ptrdiff_t>(at),
                                body.begin() + static_cast<std::ptrdiff_t>(at + kIdentityLength));
  at += kIdentityLength;
  for (auto count = number(8); count > 0; --count) {
    ImageChanges::Part part;
    part.offset = number(8);
    const auto length = static_cast<std::size_t>(number(4));
    if (body.size() - at < length || part.offset > changes.image_size || changes.image_size - part.offset < length) {
      throw damaged();
    }
    part.bytes.assign(body.begin() + static_cast<std::ptrdiff_t>(at),
                      body.begin() + static_cast<std::ptrdiff_t>(at + length));
    at += length;
    changes.parts.push_back(std::move(part));
  }
  return changes;
}

void save_image_changes(const std::filesystem::path& file, const ImageChanges& changes) {
  if (changes.image_identity.size() != kIdentityLength) {
    throw std::invalid_argument("an image's changes need its identity");
  }
  const auto fresh = with_suffix(file, ".new");
  {
    std::ofstream out(long_path(fresh), std::ios::binary | std::ios::trunc);
    DigestWriter writer(out);
    writer.text(kMagic);
    writer.number(kVersion, 4);
    writer.number(changes.going_in ? kGoingIn : 0, 4);
    writer.number(changes.image_size, 8);
    writer.text(changes.image_identity);
    writer.number(changes.parts.size(), 8);
    for (const auto& part : changes.parts) {
      writer.number(part.offset, 8);
      writer.number(part.bytes.size(), 4);
      writer.bytes(part.bytes);
    }
    writer.finish();
    out.close();
    if (!out) {
      std::error_code ec;
      std::filesystem::remove(long_path(fresh), ec);
      throw std::runtime_error("\"" + utf8(file.filename()) + "\" can't be written");
    }
  }
  std::filesystem::rename(long_path(fresh), long_path(file)); // over the old one
}

void write_changes_into_image(const std::filesystem::path& image) {
  const auto file = image_changes_path(image);
  auto changes = load_image_changes(file);
  if (!changes) {
    return;
  }
  const auto name = "\"" + utf8(image.filename()) + "\"";
  if (std::filesystem::file_size(long_path(image)) != changes->image_size ||
      (!changes->going_in && sampled_sha1(image) != changes->image_identity)) {
    throw std::runtime_error(name + " is not the image its changes were made to");
  }
  std::fstream out(long_path(image), std::ios::binary | std::ios::in | std::ios::out);
  if (!out) {
    throw std::runtime_error(name + " can't be written (is it read-only?)");
  }
  if (!changes->going_in) {
    changes->going_in = true;
    save_image_changes(file, *changes);
  }
  for (const auto& part : changes->parts) {
    out.seekp(static_cast<std::streamoff>(part.offset));
    out.write(reinterpret_cast<const char*>(part.bytes.data()), static_cast<std::streamsize>(part.bytes.size()));
  }
  out.close();
  if (!out) {
    throw std::runtime_error(name + " can't be written");
  }
  std::filesystem::remove(long_path(file));
  std::error_code ec;
  std::filesystem::remove(long_path(backup_path(file)), ec); // (of an image that is no more)
}

void ImageChangesKeeper::inserted(emu::MediaBay& bay, std::size_t slot, const std::optional<Medium>& medium,
                                  const emu::MessageSink& message) {
  forget(slot);
  if (!policy_.keep || !medium || !bay.file_writes(slot)) {
    return;
  }
  const auto name = utf8(medium->path.filename());
  if (std::ranges::any_of(slots_, [&](const auto& s) { return s && s->medium.path == medium->path; })) {
    say(message, "\"" + name + "\" is in another drive too: changes made here are not kept");
    return;
  }
  Slot now;
  now.medium = *medium;
  std::error_code ec;
  now.size = std::filesystem::file_size(long_path(medium->path), ec);
  const auto identity = sampled_sha1(medium->path);
  if (ec || !identity) {
    return;
  }
  now.identity = *identity;
  try {
    if (const auto changes = load_image_changes(image_changes_path(medium->path))) {
      if (changes->image_size != now.size || (!changes->going_in && changes->image_identity != now.identity)) {
        throw std::runtime_error("they were made to a different image");
      }
      for (const auto& part : changes->parts) {
        bay.write_file_part(slot, part.offset, part.bytes);
      }
      now.saved_hash = hash_parts(changes->parts);
    }
  } catch (const std::exception& e) {
    // left alone, and nothing is saved over it
    followed_.erase(medium->path);
    say(message, "The changes kept for \"" + name + "\" were not used, and new ones won't be kept: " + e.what());
    return;
  }
  now.seen_writes = now.saved_writes = *bay.file_writes(slot);
  followed_.insert(medium->path);
  if (slots_.size() <= slot) {
    slots_.resize(slot + 1);
  }
  slots_[slot] = std::move(now);
}

void ImageChangesKeeper::forget(std::size_t slot) {
  if (slot < slots_.size()) {
    slots_[slot].reset();
  }
}

void ImageChangesKeeper::state_loaded(const emu::MediaBay& bay, std::size_t slot, const std::optional<Medium>& medium,
                                      bool keep_previous) {
  const auto writes = bay.file_writes(slot);
  if (!medium || !writes || !followed_.contains(medium->path)) {
    forget(slot);
    return;
  }
  if (slots_.size() <= slot) {
    slots_.resize(slot + 1);
  }
  auto& now = slots_[slot];
  if (!now || now->medium.source != medium->source) {
    Slot other;
    other.medium = *medium;
    std::error_code ec;
    other.size = std::filesystem::file_size(long_path(medium->path), ec);
    const auto identity = sampled_sha1(medium->path);
    if (ec || !identity) {
      now.reset();
      return;
    }
    other.identity = *identity;
    now = std::move(other);
  }
  now->seen_writes = *writes;
  now->unsaved = true;
  now->keep_previous = now->keep_previous || keep_previous;
}

void ImageChangesKeeper::save(const emu::MediaBay& bay, std::size_t slot, bool now, const emu::MessageSink& message) {
  if (!policy_.keep || slot >= slots_.size() || !slots_[slot]) {
    return;
  }
  auto& s = *slots_[slot];
  const auto writes = bay.file_writes(slot);
  if (!writes || (*writes == s.saved_writes && !s.unsaved)) {
    return;
  }
  if (!now && *writes != s.seen_writes && ++s.deferred < kMaxDeferred) {
    s.seen_writes = *writes;
    return;
  }
  ImageChanges changes;
  changes.image_identity = s.identity;
  changes.image_size = s.size;
  bay.file_parts(slot, [&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    changes.parts.push_back({offset, {bytes.begin(), bytes.end()}});
  });
  const auto hash = hash_parts(changes.parts);
  s.seen_writes = s.saved_writes = *writes; // (not tried again until it writes more, if this fails)
  s.unsaved = false;
  s.deferred = 0;
  if (hash == s.saved_hash) {
    return;
  }
  const auto file = image_changes_path(s.medium.path);
  try {
    if (s.keep_previous && std::filesystem::exists(long_path(file))) {
      std::filesystem::copy_file(long_path(file), long_path(backup_path(file)),
                                 std::filesystem::copy_options::overwrite_existing);
    }
    save_image_changes(file, changes);
    s.keep_previous = false;
    s.saved_hash = hash;
  } catch (const std::exception& e) {
    say(message, "The changes to \"" + utf8(s.medium.path.filename()) + "\" could not be kept: " + e.what());
  }
}

void ImageChangesKeeper::write_images(const emu::MessageSink& message) {
  if (!policy_.keep || !policy_.write_image) {
    return;
  }
  for (const auto& image : followed_) {
    try {
      write_changes_into_image(image);
    } catch (const std::exception& e) {
      say(message, std::string("The changes stay beside the image: ") + e.what());
    }
  }
  followed_.clear();
  slots_.clear();
}

} // namespace vitrine::host
