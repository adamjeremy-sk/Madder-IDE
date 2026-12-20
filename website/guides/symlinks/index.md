# Symbolic Links

> **Symbolic links guide** · **Overview** · [Fundamentals](fundamentals.md) · [History](history.md) · [Security](security.md)

A symbolic link is a small file whose only content is a path, which the system follows whenever a program opens the link. The same indirection that lets administrators reorganize storage without breaking a path has made links a classic tool for attacks. This guide explains in three pages how links work on Linux, macOS and Windows, how they came to exist, and how to write and review code that handles them safely.

## The pages

| Page | Covers | Start here if you… |
|---|---|---|
| [**Fundamentals**](fundamentals.md) | What a link is, names and inodes, path resolution, the `..` problem, the commands on Linux, macOS and Windows, how common tools and APIs treat links, pitfalls and a cheat sheet | want to make, inspect or remove links, or to know what a tool does with them |
| [**History**](history.md) | Multics and MIT, 4.2BSD, POSIX, the Plan 9 dissent, Linux's hardening, Windows' reparse points, Apple's aliases, and a timeline | want to know why links behave the way they do |
| [**Security**](security.md) | How links become attack tools, time-of-check-to-time-of-use races and how they are won, real vulnerabilities, operating-system defenses, link-safe code, and review and testing | write or review code that runs with more privilege than the people who can write to its folders |

**Suggested reading order:** fundamentals first, then security, with the history whenever its questions arise, although each page defines its own terminology and stands independently.
