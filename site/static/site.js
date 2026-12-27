// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The searches of the machines' list and of the formats' table. Without this script both are simply whole.
{
  const field = document.getElementById("q");
  const list = document.getElementById("list");
  const rows = document.querySelectorAll("#rows tbody tr");

  // The word has to begin a word of the machine's, so that "6502" doesn't find "65C02" and "atari" finds Atari alone
  const matches = (text, wanted) => wanted.every((word) => (" " + text).includes(" " + word));
  const words = () => field.value.toLowerCase().split(/\s+/).filter(Boolean);

  if (field && list) {
    const items = [...list.children];
    const show = () => {
      const wanted = words();
      let shown = 0;
      for (const item of items) {
        item.hidden = !matches(item.dataset.w, wanted);
        item.style.display = item.hidden ? "none" : "";
        shown += item.hidden ? 0 : 1;
      }
      document.getElementById("count").textContent = shown;
      document.getElementById("empty").hidden = shown > 0;
    };
    const order = document.getElementById("sort");
    order.addEventListener("change", () => {
      const name = (item) => item.querySelector("b").textContent;
      const by = {
        maker: (a, b) => items.indexOf(a) - items.indexOf(b),
        year: (a, b) => (a.dataset.y || 9999) - (b.dataset.y || 9999) || name(a).localeCompare(name(b)),
        name: (a, b) => name(a).localeCompare(name(b)),
      }[order.value];
      list.append(...[...items].sort(by));
    });
    field.value = new URLSearchParams(location.search).get("q") || "";
    field.addEventListener("input", show);
    show();
  } else if (field && rows.length) {
    field.addEventListener("input", () => {
      const wanted = words();
      for (const row of rows) {
        const text = row.textContent.toLowerCase();
        row.style.display = wanted.every((word) => text.includes(word)) ? "" : "none";
      }
    });
  }
}
