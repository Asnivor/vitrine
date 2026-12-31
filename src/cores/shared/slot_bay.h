// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// Something a medium goes into: one slot of a SlotBay.
class SlotDevice {
public:
  virtual ~SlotDevice() = default;

  [[nodiscard]] virtual const emu::MediaSlot& slot() const = 0;
  virtual std::size_t add(std::vector<std::uint8_t> image, std::string name) = 0;
  virtual void select(std::optional<std::size_t> index) = 0;
  virtual void remove(std::size_t index) = 0;
  [[nodiscard]] virtual std::vector<std::string> names() const = 0;
  [[nodiscard]] virtual std::optional<std::size_t> current() const = 0;
  virtual bool seek(std::size_t /*position*/) { return false; }
  [[nodiscard]] virtual std::optional<std::size_t> position() const { return std::nullopt; }
  [[nodiscard]] virtual std::optional<emu::MediaBay::Written> written(std::size_t /*index*/) const {
    return std::nullopt;
  }
  virtual void in_its_file(std::size_t /*index*/) {}
  [[nodiscard]] virtual std::optional<emu::MediaBay::Written> card() const { return std::nullopt; }
  [[nodiscard]] virtual std::optional<emu::MediaBay::Written> new_card() const { return std::nullopt; }
  [[nodiscard]] virtual std::optional<bool> write_protected() const { return std::nullopt; }
  virtual bool set_write_protected(bool /*on*/) { return false; }
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> /*files*/) const {
    return std::nullopt;
  }
  // A medium that stays in its file: see emu::MediaBay.
  virtual std::optional<std::size_t> add_file(const std::filesystem::path& /*path*/, std::string /*name*/,
                                              std::uint64_t /*identity*/) {
    return std::nullopt;
  }
  [[nodiscard]] virtual std::optional<std::uint64_t> file_writes() const { return std::nullopt; }
  virtual void file_parts(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& /*use*/) const {}
  virtual void write_file_part(std::uint64_t /*offset*/, std::span<const std::uint8_t> /*bytes*/) {}
};

// A machine's media bay as a list of slot devices, each looking after its own queue. The devices are the machine's
// members; the bay only refers to them.
class SlotBay final : public emu::MediaBay {
public:
  // Adds a device and returns its slot number.
  std::size_t attach(SlotDevice& device) {
    devices_.push_back(&device);
    slots_.push_back(device.slot());
    return devices_.size() - 1;
  }

  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    return at(slot).add(std::move(image), std::move(name));
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override { at(slot).select(index); }
  void remove(std::size_t slot, std::size_t index) override { at(slot).remove(index); }
  bool seek(std::size_t slot, std::size_t position) override { return at(slot).seek(position); }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override { return at(slot).position(); }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    return at(slot).write_protected();
  }
  bool set_write_protected(std::size_t slot, bool on) override { return at(slot).set_write_protected(on); }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override { return at(slot).names(); }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override { return at(slot).current(); }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    return at(slot).written(index);
  }
  void in_its_file(std::size_t slot, std::size_t index) override { at(slot).in_its_file(index); }
  [[nodiscard]] std::optional<Written> card(std::size_t slot) const override { return at(slot).card(); }
  [[nodiscard]] std::optional<Written> new_card(std::size_t slot) const override { return at(slot).new_card(); }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override {
    return at(slot).merge_files(files);
  }
  std::optional<std::size_t> add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override {
    return at(slot).add_file(path, std::move(name), identity);
  }
  [[nodiscard]] std::optional<std::uint64_t> file_writes(std::size_t slot) const override {
    return at(slot).file_writes();
  }
  void file_parts(std::size_t slot,
                  const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const override {
    at(slot).file_parts(use);
  }
  void write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) override {
    at(slot).write_file_part(offset, bytes);
  }

private:
  [[nodiscard]] SlotDevice& at(std::size_t slot) const {
    if (slot >= devices_.size()) {
      throw std::out_of_range("No such media slot");
    }
    return *devices_[slot];
  }

  std::vector<SlotDevice*> devices_;
  std::vector<emu::MediaSlot> slots_;
};

// The queue every slot device keeps, whatever a medium is once read (`T`). A device derives from it, turns an image
// into a T in add(), and acts on changed() when another medium goes in or the slot is emptied.
template <class T>
class QueuedSlot : public SlotDevice {
public:
  explicit QueuedSlot(emu::MediaSlot slot) : slot_(std::move(slot)) {}

  [[nodiscard]] const emu::MediaSlot& slot() const override { return slot_; }
  void select(std::optional<std::size_t> index) override {
    queue_.set_current(index);
    changed(false);
  }
  void remove(std::size_t index) override {
    if (queue_.current() == index) {
      select(std::nullopt);
    }
    queue_.remove(index);
  }
  [[nodiscard]] std::vector<std::string> names() const override { return queue_.names(); }
  [[nodiscard]] std::optional<std::size_t> current() const override { return queue_.current(); }

protected:
  // Another medium is in, or none; `restored` when a savestate made the change (the machine's own state follows).
  virtual void changed(bool restored) = 0;

  std::size_t enqueue(std::string name, std::uint64_t hash, T value, std::uint64_t former = 0) {
    const std::size_t index = queue_.add(std::move(name), hash, std::move(value), former);
    // A slot that doesn't queue applies its medium at once; the others take the first and keep the rest waiting.
    if (!slot_.queues || !queue_.current()) {
      select(index);
    }
    return index;
  }

  void sync_queue(emu::StateArchive& archive) {
    const auto previous = queue_.current();
    queue_.sync_state(archive, slot_.id);
    if (archive.is_reading() && previous != queue_.current()) {
      changed(true);
    }
  }

  emu::MediaSlot slot_;
  emu::MediaQueue<T> queue_;
};

// "mcr" for "Games.MCR", or empty.
[[nodiscard]] inline std::string file_extension(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string out(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return out;
}

// A slot whose media are plain images: a ROM module, or a program put straight into memory. `check` throws
// std::runtime_error for an image it can't take; `apply` gets the image now in (empty: none).
class ImageSlot final : public QueuedSlot<std::vector<std::uint8_t>> {
public:
  using Check = std::function<void(std::span<const std::uint8_t> image, const std::string& name)>;
  using Apply = std::function<void(std::span<const std::uint8_t> image, const std::string& name, bool restored)>;
  // Several files that are one image: see emu::MediaBay::merge_files.
  using Merge = std::function<std::optional<std::vector<std::uint8_t>>(std::span<const emu::NamedFile> files)>;

  ImageSlot(emu::MediaSlot slot, Check check, Apply apply, Merge merge = {})
      : QueuedSlot(std::move(slot)), check_(std::move(check)), apply_(std::move(apply)), merge_(std::move(merge)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    check_(image, name);
    // a card's file changes whenever a game saves, and a state has the card's contents: it goes by the name
    const std::uint64_t contents = fnv1a64(std::as_bytes(std::span(image)));
    const std::uint64_t hash = card_ ? fnv1a64(std::as_bytes(std::span(name))) : contents;
    return enqueue(std::move(name), hash, std::move(image), contents);
  }

  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override {
    return merge_ ? merge_(files) : std::nullopt;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("slot_" + slot_.id, 1, [&] { sync_queue(archive); });
  }

  // For a slot that memory cards go into, which the machine writes to.
  struct Card {
    // The card that is in, as the kind of file that `image` is; that is empty for the machine's own.
    std::function<emu::MediaBay::Written(std::span<const std::uint8_t> image, const std::string& name)> as_file;
    std::function<bool()> changed;     // since it went in
    std::function<void()> in_its_file; // it needs no keeping any more
    std::function<emu::MediaBay::Written()> blank;
  };
  void holds_cards(Card card) { card_ = std::move(card); }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    return card_ && queue_.current() == index && card_->changed() ? card() : std::nullopt;
  }
  void in_its_file(std::size_t index) override {
    if (card_ && queue_.current() == index) {
      card_->in_its_file();
    }
  }
  [[nodiscard]] std::optional<emu::MediaBay::Written> card() const override {
    if (!card_) {
      return std::nullopt;
    }
    const auto* entry = queue_.current_entry();
    return entry != nullptr ? card_->as_file(entry->value, entry->name) : card_->as_file({}, {});
  }
  [[nodiscard]] std::optional<emu::MediaBay::Written> new_card() const override {
    return card_ ? std::optional(card_->blank()) : std::nullopt;
  }

private:
  void changed(bool restored) override {
    const auto* entry = queue_.current_entry();
    if (entry != nullptr) {
      apply_(entry->value, entry->name, restored);
    } else {
      apply_({}, {}, restored);
    }
  }

  Check check_;
  Apply apply_;
  Merge merge_;
  std::optional<Card> card_;
};

} // namespace vitrine::cores
