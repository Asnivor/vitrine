// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// Which kinds of file the desktop opens with vitrine-media: for this user only, one extension at a time, each only when
// it is asked for, and each put back as it was.
class FileAssociations {
public:
  enum class State { Free, Ours, Others };
  virtual ~FileAssociations() = default;
  // `extension`: without its dot, in small letters.
  [[nodiscard]] virtual State state(std::string_view extension) const = 0;
  // Both throw std::runtime_error if the system doesn't let them.
  virtual void take(std::string_view extension) = 0;
  virtual void give_back(std::string_view extension) = 0;
  // Tells the desktop, after any number of them.
  virtual void announce() {}
};

// Windows keeps them in its registry. The logic is over this, so that it can be tested without one.
class ValueStore {
public:
  virtual ~ValueStore() = default;
  // `key`: "HKCU\Software\...". An empty name is a key's own value.
  [[nodiscard]] virtual std::optional<std::string> get(const std::string& key, const std::string& name) const = 0;
  virtual void set(const std::string& key, const std::string& name, const std::string& value) = 0;
  virtual void remove(const std::string& key, const std::string& name) = 0;
  virtual void remove_key(const std::string& key) = 0; // with those in it
};
[[nodiscard]] std::unique_ptr<FileAssociations> registry_associations(std::shared_ptr<ValueStore> store,
                                                                      const std::string& program);

// Linux keeps them in files: a kind of file for each extension, and a desktop entry that opens them. `data`:
// ~/.local/share.
[[nodiscard]] std::unique_ptr<FileAssociations> desktop_associations(const std::filesystem::path& data,
                                                                     const std::string& program);

// This computer's own; null where there is neither.
[[nodiscard]] std::unique_ptr<FileAssociations> system_associations(const std::filesystem::path& program);

} // namespace vitrine::host
