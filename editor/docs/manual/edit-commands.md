# Edit commands
Every command of the Edit menu operates on the active document, even while the menu itself is visible, and the menu
displays every command's shortcut beside it.

| Command | Shortcut | What it does |
|---|---|---|
| Undo | Ctrl+Z | Takes back the last change. |
| Redo | Ctrl+Y or Ctrl+Shift+Z | Makes an undone change again. |
| Cut | Ctrl+X | Moves the selected text to the clipboard. |
| Copy | Ctrl+C | Copies the selected text to the clipboard. |
| Paste | Ctrl+V | Inserts the clipboard's text at the cursor. |
| Select All | Ctrl+A | Selects the whole document. |
| Move Line Up | Alt+Up | Exchanges the cursor's line, or the selected lines, with the line above. |
| Move Line Down | Alt+Down | Exchanges them with the line below. |
| Insert Page Break | Ctrl+Enter | Makes the text behind the cursor begin a new page when it is [printed](printing.md). |

An undo that returns the document to its last unmodified state, as originally opened or last saved, removes the `*`
from its tab.

## Tabs and new lines
The Tab key inserts either a tab character or spaces, exactly as many as the tab width in Settings specifies, and the
status bar displays which of the two the active document receives, for example "Spaces: 4" or "Tabs: 4":

- A makefile always receives tab characters, because the language requires them.
- A document that is already indented receives what the majority of its indented lines begin with, as Vermilion found
  them when it opened the file.
- Every other document receives what **Indent with** specifies (Settings → Editor; spaces by default).

With **Auto-indent** on (Settings → Editor; on by default), Enter automatically begins the new line with the identical
spaces and tabs that begin the previous line, whereas Shift+Enter always starts the new line at the left edge, without
indentation. Ctrl+Z immediately after Enter takes back the indentation first and the line break second, and text that
you paste, or that a file already contains when it opens, is never indented; see [Settings](settings.md).

Find, Replace and Go to Line reside separately in the Search menu; see [Find, Replace and Go to
Line](search-and-replace.md).
