// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"

#include <format>

namespace vitrine::media {

bool Faults::note(Fault fault) {
  const bool now = disk_ != nullptr && !fault.repair.empty() && !fault.shared;
  mended_ = mended_ || now;
  found_.push_back(std::move(fault));
  return now;
}

bool Faults::add(std::string path, std::string what, std::string repair) {
  return note({std::move(path), std::move(what), std::move(repair)});
}

bool Faults::add_minor(std::string path, std::string what, std::string repair) {
  return note({std::move(path), std::move(what), std::move(repair), false, true});
}

void Faults::add_shared(std::string path, std::string what, std::string repair) {
  (void)note({std::move(path), std::move(what), std::move(repair), true});
}

BlockUse::BlockUse(std::uint64_t blocks, std::string unit)
    : unit_(std::move(unit)), owner_(static_cast<std::size_t>(blocks)) {}

void BlockUse::reserve(std::uint64_t block, std::uint64_t count) {
  for (std::uint64_t n = block; n < block + count && n < owner_.size(); ++n) {
    owner_[static_cast<std::size_t>(n)] = kOwn;
  }
}

bool BlockUse::claim(std::uint64_t block, const std::string& path) {
  if (block >= owner_.size()) {
    return false;
  }
  if (names_.empty() || names_.back() != path) { // a file's pieces come one after the other
    names_.push_back(path);
  }
  const auto own = static_cast<std::uint32_t>(names_.size()) + kOwn;
  auto& owner = owner_[static_cast<std::size_t>(block)];
  if (owner != 0) {
    if (owner != own) {
      ++shared_[{own, owner}];
    }
    return false;
  }
  owner = own;
  return true;
}

void BlockUse::note_shared(Faults& faults, bool can_move) const {
  for (const auto& [owners, n] : shared_) {
    const auto& path = names_[owners.first - kOwn - 1];
    if (owners.second == kOwn) {
      faults.add_shared(path, std::format("it runs into {} of the disk's own", count(n)), {});
      continue;
    }
    faults.add_shared(path,
                      std::format("it shares {} with \"{}\": one of the two has lost what was there", count(n),
                                  names_[owners.second - kOwn - 1]),
                      can_move ? "it is given room of its own, with what the shared part holds now" : "");
  }
}

bool BlockUse::compare_map(Faults& faults, std::uint64_t from, std::uint64_t to,
                           const std::function<bool(std::uint64_t)>& is_free) const {
  std::uint64_t in_danger = 0, lost = 0;
  for (auto b = from; b < to && b < owner_.size(); ++b) {
    const bool free = is_free(b), used = owner_[static_cast<std::size_t>(b)] != 0;
    in_danger += free && used ? 1 : 0;
    lost += !free && !used ? 1 : 0;
  }
  bool write = false;
  if (in_danger != 0) {
    write = faults.add({},
                       std::format("{} with files in {} marked as free: the next file saved could overwrite {}",
                                   count(in_danger), in_danger == 1 ? "is" : "are", in_danger == 1 ? "it" : "them"),
                       in_danger == 1 ? "it is marked as used" : "they are marked as used");
  }
  if (lost != 0) {
    write =
        faults.add_minor({},
                         std::format("{} marked as used, but no file has {} (a game may keep something there)",
                                     count(lost) + (lost == 1 ? " is" : " are"), lost == 1 ? "it" : "them"),
                         lost == 1 ? "it is marked as free; what is in it stays until something is saved there"
                                   : "they are marked as free; what is in them stays until something is saved there") ||
        write;
  }
  return write;
}

std::string BlockUse::count(std::uint64_t n) const { return std::format("{} {}{}", n, unit_, n == 1 ? "" : "s"); }

} // namespace vitrine::media
