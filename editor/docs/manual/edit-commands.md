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

An undo that returns the document to its last unmodified state, as originally opened or last saved, removes the `*`
from its tab.

## Tabs and new lines
The Tab key inserts spaces, exactly as many as the tab width in Settings specifies, never a tab character. With
**Auto-indent** on (Settings → Editor; on by default), Enter automatically begins the new line with the identical
spaces and tabs that begin the previous line, whereas Shift+Enter always starts the new line at the left edge, without
indentation. Ctrl+Z immediately after Enter takes back the indentation first and the line break second, and text that
you paste, or that a file already contains when it opens, is never indented; see [Settings](settings.md).

Find, Replace and Go to Line reside separately in the Search menu; see [Find, Replace and Go to
Line](search-and-replace.md).
