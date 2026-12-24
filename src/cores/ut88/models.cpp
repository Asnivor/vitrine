// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ut88/models.h"

#include <array>
#include <stdexcept>
#include <string>

namespace vitrine::cores::ut88 {
namespace {

constexpr std::size_t kMonitorSize = 0x800;
constexpr std::size_t kFontSize = 0x800;
constexpr std::size_t kCalculatorSize = 0x800;

// The UT-88's line is 84 characters of six dots, 63 us, and its picture has 28 rows; the author gives both, and a
// frame of 20.16 ms. The Micro-80's line is 64 us and all its 32 rows are shown.
constexpr std::array<TextModel, 4> kTextModels = {{
    {Model::Ut88, "ut-88", "UT-88", 9, 504, 28, 288},
    {Model::Micro80, "micro-80", "Micro-80", 8, 512, 32, 328},
    {Model::Radio99, "radio-99dm", "Radio-99DM", 8, 512, 32, 328},
    {Model::Kristall2, "kristall-2", "Kristall-2", 8, 512, 32, 328},
}};

constexpr std::array<Monitor, 6> kMonitors = {{
    {"f", "ut-88", "Monitor F", "ut88.monitor_f", kMonitorSize,
     "a5808a4f68fb10eb7f17f2a05c3b8479fec0e05d", TapeKind::Ut88},
    {"0", "ut-88-board", "Monitor 0", "ut88.monitor_0", 0x400,
     "16b71b3051a800386d664dbcc5983b783475d0c6", TapeKind::Ut88Board},
    {"original", "micro-80", "As published (1983)", "ut88.monitor_micro80", kMonitorSize,
     "6bd3e396539a15e2ccffa7486cae06ef6ddd1d03", TapeKind::Micro80},
    {"rk", "micro-80", "The Radio-86RK's, adapted", "ut88.monitor_micro80rk", kMonitorSize,
     "4c866e7463691b36e3f807620505f5602b154856", TapeKind::Radio86},
    {"radio-99dm", "radio-99dm", "Radio-99DM", "ut88.monitor_radio99", kMonitorSize,
     "c8233c72548bc79846b9d998766a10df349c5bda", TapeKind::Radio86},
    {"kristall-2", "kristall-2", "Kristall-2", "ut88.monitor_kristall2", kMonitorSize,
     "8ce5158def7fca91ec7e11efbb10aa5d70b7c36d", TapeKind::Kristall2},
}};

} // namespace

const TextModel* find_text_model(std::string_view id) {
  for (const TextModel& model : kTextModels) {
    if (model.id == id) {
      return &model;
    }
  }
  return nullptr;
}

std::span<const Monitor> monitors() { return kMonitors; }

const Monitor& find_monitor(std::string_view model, std::string_view id) {
  const Monitor* first = nullptr;
  for (const Monitor& monitor : kMonitors) {
    if (monitor.model == model) {
      if (monitor.id == id) {
        return monitor;
      }
      first = first == nullptr ? &monitor : first;
    }
  }
  if (first == nullptr) {
    throw std::runtime_error("UT-88: no such model: " + std::string(model));
  }
  return *first;
}

std::span<const emu::FirmwareRequirement> firmware_list() {
  static const std::vector<emu::FirmwareRequirement> kFirmware = [] {
    std::vector<emu::FirmwareRequirement> list;
    const auto add = [&](const char* id, const std::string& label, std::size_t size, const char* sha1, bool required) {
      list.push_back({id, label, required, {{sha1, size, label}}});
    };
    add(kUt88Font, "UT-88 character generator", kFontSize, "357efbb295cd9e47fa97d4d03f4f1859a915b5c3", true);
    for (const Monitor& monitor : kMonitors) {
      const TextModel* model = find_text_model(monitor.model);
      const std::string machine = model != nullptr ? model->name : "UT-88 first module";
      add(monitor.firmware, machine + " monitor: " + monitor.label, monitor.size, monitor.sha1,
          model != nullptr && model->model == Model::Ut88);
    }
    add(kCalculator, "UT-88 first module: calculator ROM", kCalculatorSize, "36254ad0dae6324c7031a77d094cd8554e0fbee7",
        false);
    add(kMicro80Font, "Micro-80 character generator", kFontSize, "761319cc6747661b33e84aa449cec83800543b5b", false);
    add(kKristallFont, "Kristall-2 character generator", kFontSize, "830c38735dcb1c8a271fa0027f94b4e034848fc8", false);
    return list;
  }();
  return kFirmware;
}

std::vector<std::uint8_t> load_firmware(const emu::CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The UT-88 core needs its firmware (") + id + "): see the firmware manager.");
  }
  return *std::move(data);
}

} // namespace vitrine::cores::ut88
