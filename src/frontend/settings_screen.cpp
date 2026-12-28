// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/settings_screen.h"

#include "emu/core.h"
#include "host/core_settings.h"

#include <RmlUi/Core.h>

#include <stdexcept>
#include <variant>

namespace vitrine::frontend {

namespace {

struct OptionView {
  Rml::String value;
  Rml::String label;
};

struct RowView {
  Rml::String key;
  Rml::String label;
  Rml::String description;
  Rml::String kind;  // "bool" | "enum" | "text"
  Rml::String text;  // current value as text (enum: the option value)
  bool on = false;
  bool error = false;
  bool stacked = false;  // many or long options: they go under the text, the row's full width
  Rml::Vector<OptionView> options;
  Rml::String heading; // the section this row starts (empty: it continues the one above)
};

constexpr const char* kPresetKey = "__preset";

struct BindView {
  Rml::String name;
  Rml::String label;
  Rml::String keys; // on the keyboard and mouse
  Rml::String pad;
  bool capturing_keys = false;
  bool capturing_pad = false;
};

struct TabView {
  Rml::String title;
};

std::string value_text(const emu::SettingValue& v) {
  if (const auto* b = std::get_if<bool>(&v)) {
    return *b ? "true" : "false";
  }
  if (const auto* i = std::get_if<std::int64_t>(&v)) {
    return std::to_string(*i);
  }
  return std::get<std::string>(v);
}

} // namespace

struct SettingsScreen::Impl {
  Rml::Context* context = nullptr;
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;

  std::vector<SettingsPage> pages;
  std::vector<BindingPage> binding_pages;

  // view state
  Rml::String title = "Settings";
  Rml::Vector<TabView> tabs;
  int current = 0;
  bool is_binding_tab = false;
  Rml::String note;
  Rml::Vector<RowView> rows;
  Rml::Vector<Rml::String> problems; // the machine's sheet: combinations its core refuses
  Rml::Vector<BindView> binds;
  bool restart_visible = false;
  bool defaults_visible = false;
  std::vector<bool> dirty;  // per settings page

  SettingsPage* current_page() {
    return !is_binding_tab && current < static_cast<int>(pages.size()) ? &pages[static_cast<std::size_t>(current)]
                                                                       : nullptr;
  }
  BindingPage* current_binding_page() {
    const int i = current - static_cast<int>(pages.size());
    return is_binding_tab && i >= 0 && i < static_cast<int>(binding_pages.size())
               ? &binding_pages[static_cast<std::size_t>(i)]
               : nullptr;
  }

  void rebuild() {
    is_binding_tab = current >= static_cast<int>(pages.size());
    rows.clear();
    binds.clear();
    problems.clear();
    restart_visible = false;
    defaults_visible = false;
    if (SettingsPage* page = current_page()) {
      note = page->note;
      restart_visible = page->apply_on_restart && dirty[static_cast<std::size_t>(current)];
      // The model the values describe, which decides the settings and options shown.
      std::string model;
      if (page->factory != nullptr) {
        if (const auto* field = host::model_field(*page->factory)) {
          model = page->values.get_string(field->key);
        }
        if (const auto presets = page->factory->presets(); !presets.empty()) {
          const auto chosen = host::matching_preset(*page->factory, page->values);
          RowView row;
          row.key = kPresetKey;
          row.label = "Preset";
          row.kind = "enum";
          row.text = chosen.value_or("custom");
          row.description = "A ready-made machine; choosing one sets the settings below. Custom: your own choice.";
          for (const auto& preset : presets) {
            row.options.push_back({preset.id, preset.label});
            if (chosen == preset.id) {
              row.description = preset.description;
            }
          }
          if (!chosen) {
            row.options.push_back({"custom", "Custom"});
          }
          row.stacked = true;
          rows.push_back(std::move(row));
        }
        for (const auto& problem : page->factory->check(page->values)) {
          problems.push_back(problem);
        }
      }
      std::string group;
      for (const auto& field : page->values.schema().fields()) {
        if (!page->fields.empty() && std::find(page->fields.begin(), page->fields.end(), field.key) == page->fields.end()) {
          continue;
        }
        if (!model.empty() && !field.available_on(model)) {
          continue;
        }
        RowView row;
        if (field.group != group) {
          row.heading = field.group;
          group = field.group;
        }
        row.key = field.key;
        row.label = field.label;
        row.description = field.description;
        const auto& value = page->values.get(field.key);
        row.text = value_text(value);
        switch (field.type) {
        case emu::SettingType::Bool:
          row.kind = "bool";
          row.on = std::get<bool>(value);
          break;
        case emu::SettingType::Enum:
          row.kind = "enum";
          {
            std::size_t chars = 0;
            for (const auto& o : field.options) {
              if (!model.empty() && !field.option_available(o.value, model)) {
                continue;
              }
              row.options.push_back({o.value, o.label});
              chars += o.label.size();
            }
            // beside the text they'd wrap into a ragged cloud and squeeze the description
            row.stacked = field.options.size() > 4 || chars > 34;
          }
          break;
        case emu::SettingType::Int:
        case emu::SettingType::String: row.kind = "text"; break;
        }
        rows.push_back(std::move(row));
      }
    } else if (BindingPage* bpage = current_binding_page()) {
      note = bpage->note;
      defaults_visible = bpage->has_defaults;
      for (const auto& r : bpage->rows) {
        using Device = host::Binding::Device;
        const auto binding = host::Binding::parse(r.binding);
        const auto shown = [&](Device device) {
          const auto text = binding.on(device).to_string();
          return text.empty() ? Rml::String("none") : text;
        };
        binds.push_back({r.name, r.label, shown(Device::Keys), shown(Device::Gamepad)});
      }
    }
    model.DirtyAllVariables();
  }

  void edited(const Rml::String& key, auto&& apply) {
    SettingsPage* page = current_page();
    if (page == nullptr) {
      return;
    }
    try {
      const auto* model_field = page->factory != nullptr ? host::model_field(*page->factory) : nullptr;
      const std::string model_before = model_field != nullptr ? page->values.get_string(model_field->key) : "";
      apply(page->values);
      if (page->factory != nullptr) {
        // another model brings its own defaults for its per-model settings (the host keeps the ones chosen)
        if (model_field != nullptr && key != kPresetKey && page->values.get_string(model_field->key) != model_before) {
          host::apply_model_defaults(*page->factory, page->values);
        }
        host::fit_to_model(*page->factory, page->values);
      }
    } catch (const emu::SettingsError&) {
      for (auto& row : rows) {
        if (row.key == key) {
          row.error = true;
        }
      }
      model.DirtyVariable("rows");
      return;
    }
    if (page->apply_on_restart) {
      dirty[static_cast<std::size_t>(current)] = true;
    }
    callbacks.changed(page->id, page->values);
    rebuild();
  }
};

SettingsScreen::SettingsScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.context = context;
  s.callbacks = std::move(callbacks);

  Rml::DataModelConstructor ctor = context->CreateDataModel("settings");
  if (!ctor) {
    throw std::runtime_error("could not create the settings data model");
  }
  if (auto opt = ctor.RegisterStruct<OptionView>()) {
    opt.RegisterMember("value", &OptionView::value);
    opt.RegisterMember("label", &OptionView::label);
  }
  ctor.RegisterArray<Rml::Vector<OptionView>>();
  if (auto row = ctor.RegisterStruct<RowView>()) {
    row.RegisterMember("key", &RowView::key);
    row.RegisterMember("label", &RowView::label);
    row.RegisterMember("description", &RowView::description);
    row.RegisterMember("kind", &RowView::kind);
    row.RegisterMember("text", &RowView::text);
    row.RegisterMember("on", &RowView::on);
    row.RegisterMember("error", &RowView::error);
    row.RegisterMember("stacked", &RowView::stacked);
    row.RegisterMember("options", &RowView::options);
    row.RegisterMember("heading", &RowView::heading);
  }
  ctor.RegisterArray<Rml::Vector<RowView>>();
  if (auto bind = ctor.RegisterStruct<BindView>()) {
    bind.RegisterMember("name", &BindView::name);
    bind.RegisterMember("label", &BindView::label);
    bind.RegisterMember("keys", &BindView::keys);
    bind.RegisterMember("pad", &BindView::pad);
    bind.RegisterMember("capturing_keys", &BindView::capturing_keys);
    bind.RegisterMember("capturing_pad", &BindView::capturing_pad);
  }
  ctor.RegisterArray<Rml::Vector<BindView>>();
  if (auto tab = ctor.RegisterStruct<TabView>()) {
    tab.RegisterMember("title", &TabView::title);
  }
  ctor.RegisterArray<Rml::Vector<TabView>>();

  ctor.Bind("title", &s.title);
  ctor.Bind("tabs", &s.tabs);
  ctor.Bind("current", &s.current);
  ctor.Bind("is_binding_tab", &s.is_binding_tab);
  ctor.Bind("note", &s.note);
  ctor.Bind("rows", &s.rows);
  ctor.RegisterArray<Rml::Vector<Rml::String>>();
  ctor.Bind("problems", &s.problems);
  ctor.Bind("binds", &s.binds);
  ctor.Bind("restart_visible", &s.restart_visible);
  ctor.Bind("defaults_visible", &s.defaults_visible);

  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("tab", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.current = args[0].Get<int>();
      s.rebuild();
    }
  });
  ctor.BindEventCallback("toggle", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.empty()) {
      return;
    }
    const auto key = args[0].Get<Rml::String>();
    s.edited(key, [&](emu::SettingsValues& v) { v.set(key, !v.get_bool(key)); });
  });
  ctor.BindEventCallback("choose", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.size() < 2) {
      return;
    }
    const auto key = args[0].Get<Rml::String>();
    const auto value = args[1].Get<Rml::String>();
    if (key == kPresetKey) {
      const SettingsPage* page = s.current_page();
      if (page == nullptr || page->factory == nullptr || value == "custom") {
        return;
      }
      const emu::CoreFactory& factory = *page->factory;
      s.edited(key, [&](emu::SettingsValues& v) { host::apply_preset(factory, v, value); });
      return;
    }
    s.edited(key, [&](emu::SettingsValues& v) { v.set(key, value); });
  });
  ctor.BindEventCallback("edit", [&s](Rml::DataModelHandle, Rml::Event& ev, Args args) {
    if (args.empty()) {
      return;
    }
    const auto key = args[0].Get<Rml::String>();
    const auto text = ev.GetParameter<Rml::String>("value", "");
    // Keep the typed text even while it is invalid, so the field doesn't fight the user.
    for (auto& row : s.rows) {
      if (row.key == key) {
        row.text = text;
        row.error = false;
      }
    }
    s.edited(key, [&](emu::SettingsValues& v) { v.set_from_string(key, text); });
  });
  ctor.BindEventCallback("capture", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    BindingPage* page = s.current_binding_page();
    if (page == nullptr || args.size() < 2) {
      return;
    }
    const auto name = args[0].Get<Rml::String>();
    const bool pad = args[1].Get<bool>();
    s.rebuild(); // (another may be waiting)
    for (auto& b : s.binds) {
      if (b.name == name) {
        b.capturing_keys = !pad;
        b.capturing_pad = pad;
        (pad ? b.pad : b.keys) = pad                      ? "Press a button…"
                                 : page->id == "controls" ? "Press a key, or click here…"
                                                          : "Press a key…";
      }
    }
    s.model.DirtyVariable("binds");
    s.callbacks.capture(page->id, name, pad ? host::Binding::Device::Gamepad : host::Binding::Device::Keys);
  });
  ctor.BindEventCallback("restart", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (SettingsPage* page = s.current_page()) {
      s.callbacks.restart(page->id, page->values);
    }
  });
  ctor.BindEventCallback("restore_defaults", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (const BindingPage* page = s.current_binding_page()) {
      s.callbacks.restore_defaults(page->id);
    }
  });
  ctor.BindEventCallback("back", [&s](Rml::DataModelHandle, Rml::Event&, Args) { s.callbacks.close(); });
  s.model = ctor.GetModelHandle();

  const auto path = (ui_dir / "settings.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

SettingsScreen::~SettingsScreen() = default;

void SettingsScreen::open(std::vector<SettingsPage> pages, std::vector<BindingPage> binding_pages,
                          const std::string& title) {
  auto& s = *impl_;
  s.title = title;
  s.pages = std::move(pages);
  s.binding_pages = std::move(binding_pages);
  s.dirty.assign(s.pages.size(), false);
  for (std::size_t i = 0; i < s.pages.size(); ++i) {
    s.dirty[i] = s.pages[i].apply_on_restart && s.pages[i].pending;
  }
  s.tabs.clear();
  for (const auto& p : s.pages) {
    s.tabs.push_back({p.title});
  }
  for (const auto& p : s.binding_pages) {
    s.tabs.push_back({p.title});
  }
  s.current = 0;
  s.rebuild();
  s.document->Show(Rml::ModalFlag::None);  // not modal: the menu bar stays clickable
}

void SettingsScreen::close() { impl_->document->Hide(); }

void SettingsScreen::select_tab(int index) {
  auto& s = *impl_;
  if (index >= 0 && index < static_cast<int>(s.tabs.size())) {
    s.current = index;
    s.rebuild();
  }
}

bool SettingsScreen::is_open() const { return impl_->document->IsVisible(); }

void SettingsScreen::set_binding(const std::string& page, const std::string& name, const std::string& binding) {
  auto& s = *impl_;
  for (auto& bp : s.binding_pages) {
    if (bp.id == page) {
      for (auto& r : bp.rows) {
        if (r.name == name) {
          r.binding = binding;
        }
      }
    }
  }
  s.rebuild();
}

void SettingsScreen::cancel_capture() { impl_->rebuild(); }

bool SettingsScreen::over_capturing_row() const {
  for (auto* at = impl_->context->GetHoverElement(); at != nullptr; at = at->GetParentNode()) {
    if (at->IsClassSet("capturing")) {
      return true;
    }
  }
  return false;
}

Rml::ElementDocument* SettingsScreen::document() const { return impl_->document; }

} // namespace vitrine::frontend
