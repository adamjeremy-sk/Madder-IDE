# Settings

## Opening the Settings window
Tools → Settings… or Ctrl+Comma (Ctrl+,) opens the Settings window, which has three tabs, Appearance, Editor and
Files, and three buttons:

- **OK** applies every modification and closes the window.
- **Apply** applies every modification and keeps the window open; it remains unavailable (greyed out) until something
  has actually changed.
- **Cancel** closes the window and discards every modification, exactly as Esc and the window's close button do.

Each tab arranges its settings in two columns: the left column holds every label or check box, and the right column
holds the control that belongs to it, if any, aligned at an identical horizontal position on all three tabs.

Nothing in the application changes until you press Apply or OK; afterwards every modification becomes visible
immediately, without a restart. Language and the three start settings (Start maximized, the window dimensions beside
it, and On start) are saved identically but take effect only at the following start, so the open window retains its
present language and size.
The window reads the settings file again whenever it opens.

## Appearance
- **Theme** is System, Classic System, Light, Classic Light, Dark or Classic Dark. System, the default, picks Light or
  Dark by the desktop's own light or dark preference and follows it whenever it changes, and Classic System does the
  same with Classic Light and Classic Dark; on a desktop without such a preference, a GTK theme whose name ends in
  "-dark" counts as dark. Light and Dark have rounded, flat controls in the style of GTK 4, the Classic themes keep the
  raised ones of earlier versions, and the colours of the editor's text follow the theme automatically.
- **Language** is the language of the menus, windows and messages: System, the default, or English, Bahasa Indonesia,
  Deutsch, Español, Français, Português (Brasil) or Русский, each under the name that its own speakers use. This manual
  remains in English. Where the program is translated, **Report a wrong translation** beside the choice opens the page
  on GitHub where a mistake can be reported.
- **Highlight current line**, on by default, shades the line that currently contains the cursor.
- **Use system font**, on by default, gives the editor the desktop's monospace font; the font button beside it is then
  unavailable and displays Monospace 12, the system's generic monospace family. Turning the box off makes that family
  the initial font, and the font button, which offers exclusively fixed-width fonts, selects another.
- **Start maximized**, off by default, opens the window maximized at the following start.
- The two number boxes beside Start maximized specify, in pixels, the width and height at which the window opens and
  to which it returns whenever you un-maximize it: 1100 x 700 by default, anywhere from 640 x 400 to 7680 x 4320.
  Vermilion automatically reduces a size larger than the screen until it fits. **Use current size** copies the
  window's present dimensions into the two boxes and is unavailable while the window is maximized; see [The window and
  tabs](window-and-tabs.md).
- The Compare window likewise follows the theme and the editor font, and applies the tab width of the Editor tab; see
  [Comparing texts](comparing-with-disk.md).

## Editor
- **Tab width** is 4 or 8: the width at which a tab character is displayed, and the number of spaces that the Tab key
  inserts where it inserts spaces.
- **Indent with** is Spaces, the default, or Tabs: what the Tab key inserts in a document that is not indented yet;
  makefiles and documents that are indented already follow their own rule, see [Edit commands](edit-commands.md).
- **Auto-indent**, on by default, begins every new line that Enter creates with the identical spaces and tabs that
  begin the previous line, whereas Shift+Enter always starts at the left edge, without indentation; see [Edit
  commands](edit-commands.md).
- **Matching brackets**, off by default, shades the bracket beside the cursor together with its corresponding partner;
  the Compare window never shades either, whatever this setting specifies.
- **Typewriter mode**, off by default, holds the cursor's line in the middle of the window while the text moves past
  it, whether you type, press the arrow keys or jump with Find; the empty space below the last line lets that one
  reach the middle too, whereas the first lines of a text remain at the top. The mouse wheel and the scroll bar work
  as usual until the cursor moves again, and a click leaves the text where it is unless **Centre on a click** is on
  too, which is unavailable without Typewriter mode.
- **Check spelling**, off by default, checks the spelling of every document that Tools → Check Spelling has not given
  a choice of its own, and **Language** chooses the dictionary, System by default; see [Spell
  checking](spell-checking.md).
- **Vermilion's word list** and **Personal word list**, both on by default, decide whether the words of Vermilion's
  own list and of Enchant's personal list count as spelt right, and whether the right-click menu offers to add a word
  to each.

## Files
- **On start** is either Blank page, the default, which creates an empty "Untitled 1", or Reopen last tabs, which
  reopens the files that occupied tabs at the previous quit, at most 50 of them; see [The window and
  tabs](window-and-tabs.md).
- **Long line limit** is the maximum number of characters that an individual line may contain before Vermilion asks
  "Open Anyway" or "Cancel" ahead of opening its file (see [Opening and saving files](open-and-save.md)): any number
  from 10,000 to 5,000,000, with 350,000 as the default. The Compare window applies the identical limit and refuses to
  compare a side with a longer line.
- **Large file limit** is the size, in megabytes, above which Vermilion asks "Open Anyway" or "Cancel" before it opens
  a file (see [Opening and saving files](open-and-save.md)): any number from 10 to 10,000, with 100 as the default.
- **Ask before reloading files over 10 MB** is the same setting as "Do not ask again" in the confirmation that File →
  Reload from Disk displays for an enormous file; see [Files changed on disk](files-changed-on-disk.md).

## The settings file
The settings reside in `~/.config/vermilion/settings.ini` (or under `$XDG_CONFIG_HOME`); Vermilion writes exclusively
the keys whose values you change, even back to their defaults, so the file holds only the settings you have set, and
it preserves every key and group that it does not recognise.

| Group | Key | Values | Default |
|---|---|---|---|
| `[appearance]` | `colour_mode` | `system`; `standard_light` and `standard_dark` for Light and Dark; `classic_system`, `light` and `dark` for the Classic themes | `system` |
| `[appearance]` | `highlight_current_line` | `true`, `false` | `true` |
| `[editor]` | `font` | a font name such as `DejaVu Sans Mono 11`; empty means the system monospace font | empty (the system monospace font) |
| `[editor]` | `tab_width` | `4`, `8` | `4` |
| `[editor]` | `indent_with` | `spaces`, `tabs` | `spaces` |
| `[editor]` | `auto_indent` | `true`, `false` | `true` |
| `[editor]` | `highlight_matching_brackets` | `true`, `false` | `false` |
| `[editor]` | `typewriter_mode` | `true`, `false` | `false` |
| `[editor]` | `typewriter_click` | `true`, `false` | `false` |
| `[editor]` | `check_spelling` | `true`, `false` | `false` |
| `[editor]` | `spelling_language` | a dictionary's tag such as `en_GB`; empty means the system's language | empty (the system's language) |
| `[editor]` | `spelling_vermilion_words` | `true`, `false` | `true` |
| `[editor]` | `spelling_personal_words` | `true`, `false` | `true` |
| `[files]` | `confirm_large_reload` | `true`, `false` | `true` |
| `[files]` | `large_file_limit` | 10 to 10000 | 100 |
| `[files]` | `long_line_limit` | 10000 to 5000000 | 350000 |
| `[files]` | `on_start` | `blank_page`, `reopen_tabs` | `blank_page` |
| `[window]` | `start_maximized` | `true`, `false` | `false` |
| `[window]` | `width` | 640 to 7680 | 1100 |
| `[window]` | `height` | 400 to 4320 | 700 |

An invalid value is replaced by its default, and a number outside its permitted range moves to the nearest end of that
range. A settings file that is not valid, or exceeds 256 KiB, is ignored for that run and replaced by a new one the
next time you apply a modification, with the previous file preserved as `settings.ini.bad`. A settings file that
cannot be opened at all, such as one without read permission, a folder or a pipe, is ignored too but never replaced.
If the file cannot be written, the status bar reports "Could not save the settings" and the application continues
with the new values until it closes.

## What Vermilion remembers
The tabs of the last quit are not a setting: Vermilion records them in `~/.local/state/vermilion/state.ini` (or under
`$XDG_STATE_HOME`) at every quit, whatever On start specifies, so selecting Reopen last tabs afterwards restores the
tabs of the most recent quit.

The same file holds the list of File → Open Recent, saved every time it changes (see [Opening and saving
files](open-and-save.md)); when it cannot be saved, the status bar reports "Could not keep the recent files" with the
reason, once per session, and the menu continues to display the list until Vermilion closes.

An unreadable state file, or one exceeding 256 KiB, reopens nothing and yields an empty recent list, and Vermilion
preserves it as `state.ini.bad` the next time it writes the file. Vermilion remembers neither the window's size and
position nor the cursor's line.
