<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->
# Firmware page

- Reviewed the reference screenshot, repo guidance and launcher with Get-Content and rg. Next, split machine navigation from ROM details and use FirmwareManager for file choices.
- Added machine summaries, search, required-file filtering and validated choices with reset. Checked the existing dialog and manager APIs with rg and Get-Content. Next, lay out the page and build.
- Built the split view. pwsh was inaccessible and Windows PowerShell blocked the script (both 1). Ran VS Ninja directly for vitrine and vitrine_tests, then [firmware], [frontend] and bundled/local captures (all 0). Next, refine search and check both list ends.
- Refined ROM search and added --panel firmware:end. Repeated both builds, suites and captures (0). The drop notice overlapped the footer, so moved feedback into it. Next, verify final renders and tests.
- Final VS Ninja builds, [firmware] (704 assertions), [frontend] (2110 assertions) and scratch captures exited 0. Verified filename filtering and drop feedback. Next, exercise Choose and Reset interactively.
