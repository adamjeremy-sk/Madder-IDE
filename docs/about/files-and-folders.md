# Files and folders
Vermilion follows the XDG base directory specification, so every file it writes lives in your home directory and nothing is ever written beside the executable. The paths below are the defaults, which the environment variables `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME` move to another location whenever they are set.

## What it writes
| What | Where |
|---|---|
| Settings | `~/.config/vermilion/settings.ini` |
| Vermilion's word list for spell checking, which Add to Vermilion's Dictionary writes and any editor can change | `~/.config/vermilion/words.txt` |
| What Print chose last: the paper, the margins and the options | `~/.config/vermilion/print.ini` |
| The personal word list of each language, which Enchant writes for Add to Personal Dictionary and other programs that use Enchant share | `~/.config/enchant/` |
| The tabs of the last quit, the recent files, and the defaults that `--make-default` replaced | `~/.local/state/vermilion/state.ini` |
| Crash-recovery copies, readable by you alone | `~/.local/state/vermilion/recovery/light/` |
| The editor's colour schemes, copied there on first use | `~/.cache/vermilion/styles/` |
| Your default program for each file type, which only `--make-default` and `--revert-default` change | `~/.config/mimeapps.list` |

A damaged `state.ini` reopens no tabs and produces an empty recent list, and Vermilion preserves the damaged copy as `state.ini.bad` the next time it writes the file.
