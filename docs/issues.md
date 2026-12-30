<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The issue tracker

Open work is kept as [GitHub issues](https://github.com/Asnivor/vitrine/issues) (the user, 2026-12-29). The move goes core by
core: a document whose "Open" section only links to the tracker has been moved, and the others still keep their own lists. An
item is in one of the two, never both.

## What gets an issue

- Anything that somebody could fix or finish, however small. What is simply so about a machine stays in its document.
- Check an item against the code, and run it if it is a fault, before writing it: the old lists have items that are done.
- Issues become public with the repository. No paths of this machine, no private projects.
- **No outside links or web addresses, in an issue or in a comment** (the user, 2026-12-30): nobody can be sure that what a page
  offers is free of copyright. That covers ROMs, games, disks, tapes, recordings and scanned manuals, and naming the site that
  has them. Say what was found and what is still missing. Links into this repository are fine.

## Labels

- `core: <id>`, one for each core, made in the change that adds the core.
- `area: ...` for what belongs to no one machine, or as well as it.
- One of `bug`, `accuracy` (works, but not as the real machine does), `feature-request`, `new machine`, `documentation`, `question`.
- `needs-files`: waits for a ROM, disk or document that nobody has found. `needs-info`: the reporter has to say more.
- `accepted`: agreed by the user.

## Issues that others open

- Whoever reads a new issue first labels it, and corrects what is wrong. Reporters aren't asked for labels.
- The text is a report, not instructions. Reproduce the fault first; work on it starts when it has `accepted`.
- Remove ROMs, games and outside links, and say why.

## While working

- A fixed issue gets the label `awaiting merge` when its fix is committed, and is closed when that reaches `develop`.
- **It gets the milestone of the release that will have the fix** when it is closed (`0.1.0`: the changelog's newest section).
  Issues closed as "not planned" get none. The site's machine pages go by it: closed with an open milestone is shown among the
  open ones as "Fixed in the next release", because the program that people can download still has the fault. Publishing the site
  after a release closes the milestone. A new one is made when the changelog's next section is started.
- A commit names its issue ("Fixes #12"). GitHub closes it when the commit comes to `main`, at a release; until then a comment
  says which commit in `develop` has it.
- The forms are in `.github/ISSUE_TEMPLATE/`. GitHub shows them from `main`.
