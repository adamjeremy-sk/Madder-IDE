<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk) -->
# Security policy

## Reporting a vulnerability

Please report a security problem privately through GitHub's [private vulnerability reporting](https://github.com/adamjeremy-sk/Vermilion-Editor/security/advisories/new), never in a public issue, pull request or discussion: it is the project's only reporting channel, and it keeps the report between you and the maintainer until a fixed release is out.

## What counts

The following problems count as security bugs and belong in a private report rather than a public issue:

- a file that, once opened, makes the editor run code, or write or delete files it was not asked to;
- any crash that a specially crafted file causes, since in a C++ program a crash can be memory corruption;
- data reaching people it should not, such as recovery copies that other users of the computer can read;
- an install script or package that changes more than it says it does;
- and release files that do not match the checksums, the signature or the attestation published with them.

Hangs, slowness and wrong display are ordinary bugs, so please report them in a public issue, where other users can see them and add what they know. Problems in GTK, GtkSourceView or GLib belong to those projects, a problem that needs an attacker who already controls your account is out of scope, and the IDE and the AI agent come under this policy once they are released, an alpha included.

## Supported versions

Only the newest release receives security fixes, and every fix arrives as a new release. So once the IDE's first release, 0.2.0, is published, the 0.1 releases stop receiving fixes, while a release candidate stops being supported once the release it leads to is published. The three programs (the light editor, the IDE and the model monitor) share one version number, so this applies to all of them together.

## What happens next

The maintainer acknowledges every report within 7 days and publishes a fixed release within 30 days of the report; the fix itself is made and pushed like any other change, so it can appear in the repository before that release. Once that release is out, users of the PPA receive the fix with their next system update, users of the `.tar.gz` archive install the new release again, and the advisory describing the problem is published, crediting the reporter if they wish.

## Weaknesses in other projects' code

A weakness that the project finds in a library or tool Vermilion relies on, such as GTK, GLib, cryptsetup or udisks, is reported privately to that project and is not disclosed by Vermilion until that project has published its fix. Meanwhile, wherever such a weakness exposes Vermilion's users, Vermilion works around it in its own code, in its next release.
