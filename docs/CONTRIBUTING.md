<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk) -->
# Contributing

Vermilion Editor accepts outside code contributions from its first release, v0.1.0, onwards, under the terms on this page. Bugs and feature requests go in [issues](https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new/choose), questions and early ideas in [Discussions](https://github.com/adamjeremy-sk/Vermilion-Editor/discussions), and security problems in a private report as the [security policy](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/SECURITY.md) describes. The [governance](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/GOVERNANCE.md) page explains how decisions are made, and the [code of conduct](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CODE_OF_CONDUCT.md) applies to every conversation.

## What is welcome

Fixes are welcome at any time, whether they repair a defect, correct the documentation or add a missing test, and the open bugs are the [issues labelled `bug`](https://github.com/adamjeremy-sk/Vermilion-Editor/issues?q=is%3Aissue%20is%3Aopen%20label%3Abug). A new feature starts as an issue instead: once the maintainer accepts it, its design is agreed in the issue, with the options set out before their decision, and the pull request then builds that design. Features the maintainer dropped or parked take the same path, since these are features the maintainer has no plans to build, which is not the same as refusing them.

Translations are welcome at any time too. The program's texts are in [`po/`](https://github.com/adamjeremy-sk/Vermilion-Editor/tree/main/po), one file for each language, and every one of them began as a draft made with the help of AI that no native speaker had read. A correction can be a pull request that changes the `.po` file, or simply an [issue](https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new/choose) that names the wrong text and the right one. For a new language, open an issue first; the pull request then adds its file, its name to `po/LINGUAS` and `src/core/languages.h`, and an access letter for each label, and `tools/check_translations.sh` tells whether they fit together.

What cannot fit the project stays closed: telemetry, support for systems other than Linux, any layer over the plain GTK 4 C API such as gtkmm or libadwaita, C++ exceptions, a look that comes from anywhere but the one CSS stylesheet, and any new dependency the maintainer has not approved. The [coding guidelines](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/coding-guidelines.md) give the rules that every change follows.

## Where a pull request goes

A fix to a released part targets `main`, and the maintainer moves the pull request to the branch of their open gate, so it reaches `main` with that gate and ships in the next release. Releases are cut from `main` whenever a fix or a finished gate is worth shipping, and no older release receives fixes.

A feature gets a gate of its own: once the maintainer's open gate has merged, they create a branch `gate/<name>` from `main` and retarget the pull request to it. They audit the change against its tests, the coding guidelines, `clang-format`, `SourceCheck.Repo` and the sign-off, then build and try it themselves before merging it on GitHub with a merge commit, which keeps your commits and their sign-offs. The gate then closes like any other, with the documentation brought up to date and a merge into `main`, and the feature ships in the next release. Contributed gates are listed in [docs/addendum.md](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/addendum.md) rather than in the roadmap, so they never count in its progress figure.

## Licence and sign-off

Every contribution comes in under the project's licence, GPL-3.0-or-later, and every commit in it carries a `Signed-off-by:` line, which `git commit -s` adds. That line certifies the [Developer Certificate of Origin](https://developercertificate.org/): that you wrote the change, or otherwise have the right to submit it under that licence. It must match the commit's author, name and email alike, and the project's `Sign-off` check fails any commit that lacks it; `git rebase --signoff` adds the line to commits already made, and GitHub adds it to edits made on its website. You keep the copyright in your work, so moving the project away from the GPL would need the consent of every contributor, while the words "or later" already allow later versions of the GPL.

## Copyright lines

Every file starts with its licence line and the maintainer's copyright line, in the file's own comment syntax, and a file you create starts with them too. Markdown files carry the two lines as HTML comments, and a file that cannot hold a comment gets a sidecar named after it with `.license` added, unless the root `REUSE.toml` covers its path.

When your change to a file is legally significant, which the [GNU maintainers' guide](https://www.gnu.org/prep/maintain/html_node/Legally-Significant.html) puts at about 15 lines of original code or text, you may add your own copyright line after the existing ones, in exactly this form (here in a C++ file):

```
// Copyright (C) <year> <name> (@<GitHub handle>)
```

The year is that of your first change to the file, given as a single year, the name contains no parentheses and no `@`, and the name and handle both match your `Signed-off-by` line and the pull request's author; a sidecar takes the same fields as `SPDX-FileCopyrightText: <year> <name> (@<GitHub handle>)`.

A file holds five copyright lines at most, the maintainer's first, and after the fifth comes the fixed line `Further copyright holders: see docs/AUTHORS.md`, while each later contributor to that file is listed in [docs/AUTHORS.md](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/AUTHORS.md). The file's purpose comment follows the last of these lines, and no copyright line is ever removed. Smaller changes are credited in the history of git and, if you wish, in `docs/AUTHORS.md`, while small changes that together pass the bar earn the line. `SourceCheck.Repo`, part of every test run, enforces the form in the `.cpp`, `.h` and `.sh` files under `src`, `tests` and `tools`, and review covers every other file.

## Code and documents

Code follows the [coding guidelines](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/coding-guidelines.md), whose rules bind every change, whether a person or an AI writes it, and the [Building](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/README.md#building) section of the README lists the development packages, `clang-format` among them. Keep each commit to one logical change, sign it off, and leave out tool and attribution lines such as `Co-Authored-By`. A fix to a document is welcome too, although the maintainer may reword it in the project's plain style before merging it.

## AI help

AI help is welcome, and the pull request says which tools you used and for what, mentioning autocomplete too, which otherwise counts as your own typing, while commits carry no tool lines. An AI never adds a `Signed-off-by` line, since the person who signs off has reviewed every line and answers for it. A copyright line covers only that person's own significant work, never text an AI produced alone, because the US Copyright Office's report [Copyright and Artificial Intelligence, Part 2: Copyrightability](https://www.copyright.gov/ai/) (January 2025) concluded that prompts alone do not make a person the author of an AI's output, although the law of other countries differs.

## The pull request

The pull request template lists what to give: the accepted issue for a feature, the target branch, the sign-off, the AI line, the build and the test count you ran, and any copyright lines you added. Continuous integration runs on a contributor's pull request only after the maintainer approves the run.
