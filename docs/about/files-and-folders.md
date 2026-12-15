# Files and folders
Vermilion follows the XDG base directory specification, so every file it writes lives in your home directory and nothing is ever written beside the executable. The paths below are the defaults, which the environment variables `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME` move to another location whenever they are set.

## Written today
| What | Where |
|---|---|
| Settings, shared by both editors | `~/.config/vermilion/settings.ini` |
| The tabs of the last quit, the recent files, and the defaults that `--make-default` replaced | `~/.local/state/vermilion/state.ini` |
| Crash-recovery copies, readable by you alone | `~/.local/state/vermilion/recovery/light/` |
| The editor's colour schemes, copied there on first use | `~/.cache/vermilion/styles/` |
| Your default program for each file type, which only `--make-default` and `--revert-default` change | `~/.config/mimeapps.list` |

A damaged `state.ini` reopens no tabs and produces an empty recent list, and Vermilion preserves the damaged copy as `state.ini.bad` the next time it writes the file.

## Planned
| What | Where |
|---|---|
| The IDE's list of known projects | `~/.local/state/vermilion/state.ini` |
| The IDE's crash-recovery copies | `~/.local/state/vermilion/recovery/ide/` |
| A project's shared file, meant to be committed | `<folder>/.vermilion/project.vpf` |
| A project's personal files, which git ignores: its open tabs and expanded folders with their last good copy, its agent settings and its flushed items | `<folder>/.vermilion/` |
| A project's readable description | `<folder>/PROJECT.md` |
| The address and token of Vermilion's MCP server, readable by you alone | `$XDG_RUNTIME_DIR` |

No API key is ever stored, because the coding agent in the Agent tab keeps its own, and the names of the planned files may still change at the development gates that introduce them.
