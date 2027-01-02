// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/reshoot_tool.h"

#include "frontend/setting_rows.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>

#include <stdexcept>
#include <utility>

namespace vitrine::frontend {

namespace {

struct LookView {
  Rml::String name, description, size, picture;
  bool chosen = false;
  bool shown = false;
};

struct ChapterView {
  Rml::String time, title;

  friend bool operator==(const ChapterView&, const ChapterView&) = default;
};

struct PageTab {
  Rml::String title;
};

constexpr const char* kPresetKey = "__preset";

struct JobView {
  Rml::String name, state, width;
};

Rml::String image_path(const std::filesystem::path& path) {
  if (path.empty()) {
    return {};
  }
  const auto u = path.generic_u8string();
  Rml::String s(u.begin(), u.end());
  return s.starts_with('/') ? "/" + s : s;
}

} // namespace

struct ReshootTool::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::String movie, details, time, picture, note;
  bool seeking = false, tall = false, can_make = false, making = false;
  Rml::Vector<LookView> looks;
  Rml::Vector<JobView> jobs;
  Rml::Vector<ChapterView> chapters;
  Rml::String range;
  bool whole = true;

  // The tabs: the looks first, then the pages.
  std::vector<Page> pages;
  Rml::Vector<PageTab> tabs;
  int tab = 0;
  Rml::String page_note;
  Rml::Vector<SettingRowView> rows;

  Page* page() {
    return tab > 0 && tab <= static_cast<int>(pages.size()) ? &pages[static_cast<std::size_t>(tab - 1)] : nullptr;
  }

  void rebuild() {
    rows.clear();
    page_note.clear();
    if (const Page* p = page()) {
      page_note = p->note;
      if (!p->presets.empty()) {
        SettingRowView row;
        row.key = kPresetKey;
        row.label = "Start from";
        row.description = "Takes over everything of that look, to change below.";
        row.kind = "enum";
        row.text = p->preset;
        for (const auto& preset : p->presets) {
          row.options.push_back({preset.value, preset.label});
        }
        rows.push_back(std::move(row));
      }
      for (auto& row : setting_rows(p->values, p->fields, p->model)) {
        rows.push_back(std::move(row));
      }
    }
    model.DirtyAllVariables();
  }

  void edited(const Rml::String& key, auto&& apply) {
    Page* p = page();
    if (p == nullptr) {
      return;
    }
    try {
      apply(p->values);
    } catch (const emu::SettingsError&) {
      for (auto& row : rows) {
        row.error = row.error || row.key == key;
      }
      model.DirtyVariable("rows");
      return;
    }
    p->preset.clear();
    // (the callback may set the pages anew)
    const auto id = p->id;
    const auto values = p->values;
    if (callbacks.changed) {
      callbacks.changed(id, values);
    }
    rebuild();
  }
};

ReshootTool::ReshootTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("reshoot");
  if (!ctor) {
    throw std::runtime_error("could not create the re-shoot data model");
  }
  if (auto l = ctor.RegisterStruct<LookView>()) {
    l.RegisterMember("name", &LookView::name);
    l.RegisterMember("description", &LookView::description);
    l.RegisterMember("size", &LookView::size);
    l.RegisterMember("picture", &LookView::picture);
    l.RegisterMember("chosen", &LookView::chosen);
    l.RegisterMember("shown", &LookView::shown);
  }
  ctor.RegisterArray<Rml::Vector<LookView>>();
  if (auto j = ctor.RegisterStruct<JobView>()) {
    j.RegisterMember("name", &JobView::name);
    j.RegisterMember("state", &JobView::state);
    j.RegisterMember("width", &JobView::width);
  }
  ctor.RegisterArray<Rml::Vector<JobView>>();
  if (auto c = ctor.RegisterStruct<ChapterView>()) {
    c.RegisterMember("time", &ChapterView::time);
    c.RegisterMember("title", &ChapterView::title);
  }
  ctor.RegisterArray<Rml::Vector<ChapterView>>();
  if (auto t = ctor.RegisterStruct<PageTab>()) {
    t.RegisterMember("title", &PageTab::title);
  }
  ctor.RegisterArray<Rml::Vector<PageTab>>();
  register_setting_rows(ctor);
  ctor.Bind("tabs", &s.tabs);
  ctor.Bind("tab", &s.tab);
  ctor.Bind("page_note", &s.page_note);
  ctor.Bind("rows", &s.rows);
  ctor.Bind("range", &s.range);
  ctor.Bind("whole", &s.whole);
  ctor.Bind("movie", &s.movie);
  ctor.Bind("details", &s.details);
  ctor.Bind("time", &s.time);
  ctor.Bind("picture", &s.picture);
  ctor.Bind("note", &s.note);
  ctor.Bind("seeking", &s.seeking);
  ctor.Bind("tall", &s.tall);
  ctor.Bind("can_make", &s.can_make);
  ctor.Bind("making", &s.making);
  ctor.Bind("looks", &s.looks);
  ctor.Bind("jobs", &s.jobs);
  ctor.Bind("chapters", &s.chapters);
  using Args = const Rml::VariantList&;
  const auto plain = [&ctor](const char* name, const std::function<void()>& callback) {
    ctor.BindEventCallback(name, [&callback](Rml::DataModelHandle, Rml::Event&, Args) {
      if (callback) {
        callback();
      }
    });
  };
  plain("choose_movie", s.callbacks.choose_movie);
  plain("make", s.callbacks.make);
  plain("add_chapter", s.callbacks.add_chapter);
  const auto numbered = [&ctor](const char* name, const std::function<void(std::size_t)>& callback) {
    ctor.BindEventCallback(name, [&callback](Rml::DataModelHandle, Rml::Event&, Args args) {
      if (callback && !args.empty()) {
        callback(static_cast<std::size_t>(args[0].Get<int>()));
      }
    });
  };
  numbered("remove_chapter", s.callbacks.remove_chapter);
  numbered("show_chapter", s.callbacks.show_chapter);
  ctor.BindEventCallback("name_chapter", [&s](Rml::DataModelHandle, Rml::Event& event, Args args) {
    // when Return is pressed or the field is left, rather than at every letter
    const auto at = args.empty() ? s.chapters.size() : static_cast<std::size_t>(args[0].Get<int>());
    auto* field = rmlui_dynamic_cast<Rml::ElementFormControl*>(event.GetCurrentElement());
    if (s.callbacks.name_chapter && at < s.chapters.size() && field != nullptr &&
        (event.GetType() != "change" || event.GetParameter<bool>("linebreak", false))) {
      s.callbacks.name_chapter(at, field->GetValue());
    }
  });
  plain("cancel", s.callbacks.cancel);
  plain("open_folder", s.callbacks.open_folder);
  ctor.BindEventCallback("toggle", [&s](Rml::DataModelHandle, Rml::Event& event, Args args) {
    event.StopPropagation(); // (the card behind the tick shows its look)
    if (s.callbacks.toggle && !args.empty()) {
      s.callbacks.toggle(static_cast<std::size_t>(args[0].Get<int>()));
    }
  });
  ctor.BindEventCallback("show", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.show && !args.empty()) {
      s.callbacks.show(static_cast<std::size_t>(args[0].Get<int>()));
    }
  });
  ctor.BindEventCallback("move", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.move && !args.empty()) {
      s.callbacks.move(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("mark", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.mark && !args.empty()) {
      s.callbacks.mark(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("page", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.tab = args[0].Get<int>();
      s.rebuild();
    }
  });
  ctor.BindEventCallback("switch", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      const auto key = args[0].Get<Rml::String>();
      s.edited(key, [&](emu::SettingsValues& v) { v.set(key, !v.get_bool(key)); });
    }
  });
  ctor.BindEventCallback("choose", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.size() < 2) {
      return;
    }
    const auto key = args[0].Get<Rml::String>();
    const auto value = args[1].Get<Rml::String>();
    if (key != kPresetKey) {
      s.edited(key, [&](emu::SettingsValues& v) { v.set(key, value); });
    } else if (const Page* p = s.page(); p != nullptr && s.callbacks.start_from) {
      s.callbacks.start_from(std::string(p->id), value);
    }
  });
  ctor.BindEventCallback("edit", [&s](Rml::DataModelHandle, Rml::Event& event, Args args) {
    if (args.empty()) {
      return;
    }
    const auto key = args[0].Get<Rml::String>();
    const auto text = event.GetParameter<Rml::String>("value", "");
    for (auto& row : s.rows) { // (kept while it is invalid, so that the field doesn't fight the user)
      if (row.key == key) {
        if (row.text == text) {
          return;
        }
        row.text = text;
        row.error = false;
      }
    }
    s.edited(key, [&](emu::SettingsValues& v) { v.set_from_string(key, text); });
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, Args) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "reshoot.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

ReshootTool::~ReshootTool() = default;

void ReshootTool::set_pages(std::vector<Page> pages) {
  auto& s = *impl_;
  s.pages = std::move(pages);
  s.tabs.clear();
  s.tabs.push_back({"Looks"});
  for (const auto& page : s.pages) {
    s.tabs.push_back({page.title});
  }
  if (s.tab > static_cast<int>(s.pages.size())) {
    s.tab = 0;
  }
  s.rebuild();
}

void ReshootTool::set_view(const View& view) {
  auto& s = *impl_;
  s.movie = view.movie;
  s.details = view.details;
  s.time = view.time;
  s.picture = image_path(view.picture);
  s.note = view.note;
  s.seeking = view.seeking;
  s.range = view.range;
  s.whole = view.whole;
  s.tall = view.tall;
  s.can_make = view.can_make;
  s.making = view.making;
  s.looks.clear();
  for (const auto& l : view.looks) {
    s.looks.push_back({l.name, l.description, l.size, image_path(l.picture), l.chosen, l.shown});
  }
  Rml::Vector<ChapterView> chapters;
  for (const auto& c : view.chapters) {
    chapters.push_back({c.time, c.title});
  }
  if (chapters != s.chapters) { // (otherwise a title being typed in stays as it is)
    s.chapters = std::move(chapters);
    s.model.DirtyVariable("chapters");
  }
  s.jobs.clear();
  for (const auto& j : view.jobs) {
    s.jobs.push_back({j.name, j.state, std::to_string(j.percent) + "%"});
  }
  // (not the settings: a field being typed in stays as it is)
  for (const char* name : {"movie", "details", "time", "picture", "note", "seeking", "range", "whole", "tall",
                           "can_make", "making", "looks", "jobs"}) {
    s.model.DirtyVariable(name);
  }
}

void ReshootTool::open() {
  impl_->document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  impl_->document->PullToFront();
}

void ReshootTool::close() {
  auto& s = *impl_;
  if (s.document->IsVisible()) {
    s.document->Hide();
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  }
}

bool ReshootTool::is_open() const { return impl_->document->IsVisible(); }

void ReshootTool::raise() { impl_->document->PullToFront(); }

} // namespace vitrine::frontend
