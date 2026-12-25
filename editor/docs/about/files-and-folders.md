# Files and folders
Vermilion follows the XDG base directory specification, so every file it writes lives in your home directory and nothing is ever written beside the executable. The paths below are the defaults, which the environment variables `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME` move to another location whenever they are set.

## Written today
| What | Where |
|---|---|
| Settings, shared by both editors | `~/.config/vermilion/settings.ini` |
| Vermilion's word list for spell checking, which Add to Vermilion's Dictionary writes and any editor can change | `~/.config/vermilion/words.txt` |
| The personal word list of each language, which Enchant writes for Add to Personal Dictionary and other programs that use Enchant share | `~/.config/enchant/` |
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
| A project's dictionary, the words its people add for spell checking, meant to be committed | `<folder>/.vermilion/dictionary.txt` |
| A project's personal files, which git ignores: its open tabs and expanded folders with their last good copy, its agent settings and its flushed items | `<folder>/.vermilion/` |
| An encrypted project's container, named by eight random digits, with a hidden copy of its encrypted key beside it | `<folder>/<digits>.pvp`, `<folder>/.<digits>.pvp.header` |
| The guard's service file, written only when the guard is not installed from a package | `~/.local/share/systemd/user/vermilion-guard.service` |
| The notes of the IDE's last crashes, kept inside an encrypted project | `<folder>/.vermilion/crash/` |
| A project's readable description | `<folder>/PROJECT.md` |
| The address and token of Vermilion's MCP server, readable by you alone | `$XDG_RUNTIME_DIR` |

No API key is ever stored, because the coding agent in the Agent tab keeps its own, and the names of the planned files may still change at the development gates that introduce them.
