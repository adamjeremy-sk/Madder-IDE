# Find, Replace and Go to Line
The Search menu contains Find…, Find Next, Find Previous, Replace… and Go to Line…; Find, Replace and Go to Line are
compact windows that remain open while you continue editing, and every command of the Search menu operates on the
active document.

## Find
Find… (Ctrl+F) opens the Find window: type the text and press Enter, or click Find Next, to move to the following
match, whereas Find Previous moves in the opposite direction. When the search passes the end of the document it wraps
around, and the window indicates it; Close, or Escape, closes the window.

- Find Next (F3) and Find Previous (Shift+F3) repeat the search from the menu or the keyboard, even after the window
  has closed.
- Match case restricts the matches to text with identical capital letters.
- Match whole word only accepts a match exclusively when it is an entire word, not part of a longer word.
- Regular expression interprets the text as a pattern, in the syntax of GLib (similar to Perl); with it off, every
  character is literal, including a backslash.
- Every match in the document is highlighted, and the window identifies the current match and the total, for example
  "3 of 12 matches"; an invalid pattern is explained in the window, and nothing is searched.

## Replace
Replace… (Ctrl+H) opens the Replace window, which offers the same options as Find and an additional field, Replace
with.

- Replace modifies the current match and advances to the following one.
- Replace All modifies every match in the scope simultaneously; the scope, selected above the buttons, is either Whole
  document or Selection only (the text that was selected when you opened the window or chose the scope).
- With Regular expression on, the replacement may contain `\1` to `\9` or `\g<name>` for a group of the pattern, `\0`
  for the entire match, `\n` and `\t`, and the case switches `\U`, `\L`, `\u`, `\l` and `\E`. A replacement that names
  a group the pattern does not define is refused with a message instead of deleting text, and with Regular expression
  off, the replacement is literal.
- Replace All counts as one step of Undo, however many matches it modifies, so Edit → Undo takes the entire operation
  back.
- In a read-only document, both buttons are unavailable (greyed out), whereas Find operates as usual.

### Large documents
On an enormous document, Replace All operates in brief slices so that the application stays responsive: the window
displays "Replacing: 12,000 of about 289,000", the document is locked against editing, and the Replace All button
becomes Cancel. Cancel stops the operation and keeps every replacement made so far, as one step of Undo, and Undo and
Redo do nothing while the operation continues.

Two observations, measured on a text of 50 MB with 289,000 matches, deserve particular attention:
- Replace All modifies approximately 4,500 matches a second, so that operation took about a minute.
- Undoing an especially large operation takes longer than the operation itself, and the window does not respond
  meanwhile; undoing 19,000 matches took about 10 seconds, so let it finish.

Every open copy of such a file additionally occupies memory of its own, roughly 18 times the file's size, so close
every copy that you no longer need.

## Go to Line
Go to Line… (Ctrl+G) asks for a line number, or `line:column`, for example `120` or `120:8`, and the window indicates
the range of available lines. A number beyond the last line moves to the last line and says so; press Enter or click
Go.

## The current line
The line containing the cursor is shaded, so that it is easily visible, and the shade follows the colour mode;
**Highlight current line** in Tools → Settings…, on the Appearance tab, switches it off (see [Settings](settings.md)).

## Limits
- A document consisting of one enormous line with numerous highlighted matches may make the window slow or
  unresponsive, because the display highlights every match; search for something rarer in such a file.
- Undoing a Replace All in a very large document can take noticeably longer than the replacement itself took, so when
  the document had no unsaved changes before it, File → Reload from Disk (Ctrl+R) is the quicker way back.
- A regular expression that needs too much work on the text, such as `(a+)+` on a long run of the letter a, stops
  the search, and the window shows "Search stopped: the pattern is too costly here" instead of the count; Replace All
  stops at the same point and reports how many matches it replaced. A simpler pattern, here `a+`, finds the same text.
- A regular expression that fails only at the end of a very long line, such as `a+$` on a line of 200,000 characters,
  can hold the window for minutes, because the search starts again at every character of the line; in files with such
  lines, switch Regular expression off or begin the pattern with characters that occur rarely.
- The Find and Replace windows keep no history of earlier searches, so a previous search term has to be typed again.
