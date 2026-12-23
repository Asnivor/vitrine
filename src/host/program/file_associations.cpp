// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/program/file_associations.h"

#include "host/media/image_tool.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off: shlobj.h needs windows.h first
#include <windows.h>
#include <shlobj.h>
// clang-format on
#endif

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;

// ---- Windows ----

constexpr const char* kProgId = "Vitrine.Media";
const std::string kClasses = "HKCU\\Software\\Classes\\";
const std::string kBefore = "HKCU\\Software\\Vitrine\\Media\\Before"; // whose each extension was

class RegistryAssociations final : public FileAssociations {
public:
  RegistryAssociations(std::shared_ptr<ValueStore> store, std::string program)
      : store_(std::move(store)), program_(std::move(program)) {}

  [[nodiscard]] State state(std::string_view extension) const override {
    const auto dot = "." + std::string(extension);
    // what the user picked in "Open with" goes before everything, and only Windows may write it
    if (const auto picked = store_->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" +
                                            dot + "\\UserChoice",
                                        "ProgId")) {
      return *picked == kProgId ? State::Ours : State::Others;
    }
    for (const auto& classes : {kClasses, std::string("HKLM\\Software\\Classes\\")}) {
      if (const auto owner = store_->get(classes + dot, ""); owner && !owner->empty()) {
        return *owner == kProgId ? State::Ours : State::Others;
      }
    }
    return State::Free;
  }

  void take(std::string_view extension) override {
    const auto dot = "." + std::string(extension);
    const std::string own = kClasses + kProgId;
    store_->set(own, "", "Disk or tape image");
    store_->set(own + "\\DefaultIcon", "", "\"" + program_ + "\",0");
    store_->set(own + "\\shell\\open\\command", "", "\"" + program_ + "\" \"%1\"");
    const auto before = store_->get(kClasses + dot, "");
    if (!store_->get(kBefore, dot)) {
      store_->set(kBefore, dot, before && *before != kProgId ? *before : "");
      store_->set(kBefore, "", std::to_string(count() + 1));
    }
    store_->set(kClasses + dot, "", kProgId);
    store_->set(kClasses + dot + "\\OpenWithProgids", kProgId, "");
  }

  void give_back(std::string_view extension) override {
    const auto dot = "." + std::string(extension);
    const auto before = store_->get(kBefore, dot);
    if (const auto now = store_->get(kClasses + dot, ""); now && *now == kProgId) { // else it is another's by now
      if (before && !before->empty()) {
        store_->set(kClasses + dot, "", *before);
      } else {
        store_->remove(kClasses + dot, "");
      }
    }
    store_->remove(kClasses + dot + "\\OpenWithProgids", kProgId);
    if (before) {
      store_->remove(kBefore, dot);
      const int left = count() - 1;
      store_->set(kBefore, "", std::to_string(left));
      if (left <= 0) { // the last of them: nothing of ours stays
        store_->remove_key(kBefore);
        store_->remove_key(kClasses + kProgId);
      }
    }
  }

  void announce() override {
#ifdef _WIN32
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
#endif
  }

private:
  [[nodiscard]] int count() const { return std::atoi(store_->get(kBefore, "").value_or("0").c_str()); }

  std::shared_ptr<ValueStore> store_;
  std::string program_;
};

#ifdef _WIN32

std::wstring wide(const std::string& text) { return to_path(text).wstring(); }

class Registry final : public ValueStore {
public:
  [[nodiscard]] std::optional<std::string> get(const std::string& key, const std::string& name) const override {
    const auto [root, path] = split(key);
    std::wstring value(1024, L'\0');
    auto size = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    if (RegGetValueW(root, path.c_str(), wide(name).c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &size) !=
        ERROR_SUCCESS) {
      return std::nullopt;
    }
    value.resize(size / sizeof(wchar_t) - 1); // it counts the zero at the end
    return to_utf8(fs::path(value));
  }
  void set(const std::string& key, const std::string& name, const std::string& value) override {
    const auto [root, path] = split(key);
    const auto text = wide(value);
    if (RegSetKeyValueW(root, path.c_str(), wide(name).c_str(), REG_SZ, text.c_str(),
                        static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS) {
      throw std::runtime_error("Windows doesn't let it be changed");
    }
  }
  void remove(const std::string& key, const std::string& name) override {
    const auto [root, path] = split(key);
    (void)RegDeleteKeyValueW(root, path.c_str(), wide(name).c_str());
  }
  void remove_key(const std::string& key) override {
    const auto [root, path] = split(key);
    (void)RegDeleteTreeW(root, path.c_str());
  }

private:
  static std::pair<HKEY, std::wstring> split(const std::string& key) {
    return {key.starts_with("HKLM") ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, wide(key.substr(5))};
  }
};

#endif

// ---- Linux ----

class DesktopAssociations final : public FileAssociations {
public:
  DesktopAssociations(const fs::path& data, std::string program)
      : kinds_(data / "mime" / "packages" / "vitrine-media.xml"),
        entry_(data / "applications" / "vitrine-media.desktop"), data_(data), program_(std::move(program)) {
    // our own file says which they are
    std::ifstream in(kinds_, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    constexpr std::string_view kStart = "pattern=\"*.";
    for (auto at = text.find(kStart); at != std::string::npos; at = text.find(kStart, at + 1)) {
      const auto from = at + kStart.size();
      if (const auto end = text.find('"', from); end != std::string::npos) {
        ours_.push_back(text.substr(from, end - from));
      }
    }
  }

  [[nodiscard]] State state(std::string_view extension) const override {
    return std::ranges::find(ours_, extension) != ours_.end() ? State::Ours : State::Free;
  }
  void take(std::string_view extension) override {
    if (state(extension) != State::Ours) {
      ours_.emplace_back(extension);
      write();
    }
  }
  void give_back(std::string_view extension) override {
    if (std::erase(ours_, extension) != 0) {
      write();
    }
  }
  void announce() override {
#ifndef _WIN32
    // both are the desktop's own tools; one without them looks at the files itself
    for (const auto& [tool, folder] : {std::pair{"update-mime-database", data_ / "mime"},
                                       std::pair{"update-desktop-database", data_ / "applications"}}) {
      std::string quoted;
      for (const char c : folder.string()) {
        quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
      }
      [[maybe_unused]] const int done = std::system((std::string(tool) + " '" + quoted + "' >/dev/null 2>&1").c_str());
    }
#endif
  }

private:
  void write() const {
    std::error_code none;
    if (ours_.empty()) {
      fs::remove(kinds_, none);
      fs::remove(entry_, none);
      return;
    }
    fs::create_directories(kinds_.parent_path(), none);
    fs::create_directories(entry_.parent_path(), none);
    std::ofstream kinds(kinds_, std::ios::binary), entry(entry_, std::ios::binary);
    kinds << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
             "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n";
    entry << "[Desktop Entry]\nType=Application\nName=Vitrine Media\nComment=Look into disk and tape images\nExec=\""
          << program_ << "\" %F\nIcon=vitrine-media\nTerminal=false\nCategories=Utility;\nMimeType=";
    for (const auto& e : ours_) {
      kinds << "  <mime-type type=\"application/x-vitrine-" << e << "\">\n    <comment>Disk or tape image</comment>\n"
            << "    <glob pattern=\"*." << e << "\" weight=\"60\"/>\n  </mime-type>\n";
      entry << "application/x-vitrine-" << e << ';';
    }
    kinds << "</mime-info>\n";
    entry << '\n';
    if (!kinds.flush() || !entry.flush()) {
      throw std::runtime_error("can't write " + to_utf8(entry_));
    }
  }

  fs::path kinds_, entry_, data_;
  std::string program_;
  std::vector<std::string> ours_;
};

} // namespace

std::unique_ptr<FileAssociations> registry_associations(std::shared_ptr<ValueStore> store, const std::string& program) {
  return std::make_unique<RegistryAssociations>(std::move(store), program);
}

std::unique_ptr<FileAssociations> desktop_associations(const fs::path& data, const std::string& program) {
  return std::make_unique<DesktopAssociations>(data, program);
}

std::unique_ptr<FileAssociations> system_associations(const fs::path& program) {
#ifdef _WIN32
  return registry_associations(std::make_shared<Registry>(), to_utf8(program));
#elif defined(__linux__)
  const char* data = std::getenv("XDG_DATA_HOME");
  const char* home = std::getenv("HOME");
  if (data != nullptr && *data != 0) {
    return desktop_associations(data, to_utf8(program));
  }
  return home != nullptr && *home != 0 ? desktop_associations(fs::path(home) / ".local" / "share", to_utf8(program))
                                       : nullptr;
#else
  (void)program;
  return nullptr;
#endif
}

} // namespace vitrine::host
