// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The searches of the machines' list and of the formats' table, and the issues on a machine's page. Without this script the
// lists are simply whole, and the page has a link to the issues.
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

// A machine's issues, as GitHub has them now. One is closed when its fix is in the development version, and has a milestone:
// the release that it will be in. The milestone is closed with that release. Until then the program that a visitor can
// download still has the fault, so the issue stays among the open ones.
{
  const box = document.querySelector(".issues");
  const kinds = [["bug", "Bug"], ["accuracy", "Accuracy"], ["needs-files", "Files wanted"], ["feature-request", "Wish"]];

  const labels = (issue) => issue.labels.map((label) => label.name);
  const waiting = (issue) => issue.state === "closed" && issue.milestone !== null && issue.milestone.state === "open";
  const kind = (issue) => {
    const at = kinds.findIndex(([label]) => labels(issue).includes(label));
    return at < 0 ? kinds.length : at;
  };
  // The start of the text, without Markdown's signs
  const beginning = (issue) => {
    const text = (issue.body || "").replace(/<!--[^]*?-->|```[^]*?```/g, " ").replace(/!?\[([^\]]*)\]\([^)]*\)/g, "$1")
      .replace(/^[#>\s]+|[*`|]/gm, " ").replace(/\s+/g, " ").trim();
    return text.length > 180 ? text.slice(0, 180).replace(/\s+\S*$/, "") + " …" : text;
  };
  const make = (name, text) => {
    const element = document.createElement(name);
    element.textContent = text;
    return element;
  };
  const line = (issue) => {
    const link = make("a", "");
    link.href = issue.html_url;
    link.append(make("b", issue.title));
    if (issue.state === "closed") {
      link.append(make("span", waiting(issue) ? "Fixed in the next release"
        : issue.state_reason === "not_planned" ? "Closed"
        : issue.milestone ? `Fixed in ${issue.milestone.title}` : "Done"));
    } else if (kind(issue) < kinds.length) {
      link.append(make("span", kinds[kind(issue)][1]));
    }
    link.append(make("small", beginning(issue)));
    const item = make("li", "");
    item.append(link);
    return item;
  };
  const fetchAll = async (from) => {
    const found = [];
    for (let page = 1; ; ++page) {
      const answer = await fetch(from + (page > 1 ? `&page=${page}` : ""));
      if (!answer.ok) {
        throw new Error(`GitHub answers ${answer.status}`);
      }
      const some = await answer.json();
      found.push(...some.filter((issue) => !issue.pull_request));
      if (some.length < 100 || !from.includes("?")) {
        return found;
      }
    }
  };

  if (box) {
    const choice = box.querySelector("select");
    const list = box.querySelector("ul");
    const say = box.querySelector(".say");
    say.textContent = "Loading the list …";
    fetchAll(box.dataset.from).then((issues) => {
      const isOpen = (issue) => issue.state === "open" || waiting(issue);
      const sets = {
        open: issues.filter(isOpen).sort((a, b) => waiting(a) - waiting(b) || kind(a) - kind(b) || b.number - a.number),
        closed: issues.filter((issue) => !isOpen(issue)).sort((a, b) => b.closed_at.localeCompare(a.closed_at)),
      };
      for (const option of choice.options) {
        option.textContent += ` (${sets[option.value].length})`;
      }
      const show = () => {
        const chosen = sets[choice.value];
        list.replaceChildren(...chosen.map(line));
        list.scrollTop = 0;
        list.hidden = chosen.length === 0;
        say.textContent = chosen.length > 0 ? "" : choice.value === "open" ? "No open issues." : "No closed issues.";
      };
      choice.addEventListener("change", show);
      choice.parentElement.hidden = false;
      show();
    }).catch(() => {
      say.textContent = "The list can't be loaded just now.";
    });
  }
}
