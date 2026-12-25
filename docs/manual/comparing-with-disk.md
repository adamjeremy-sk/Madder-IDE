# Comparing texts

The Compare window displays two texts side by side and colours every line that differs: a document beside its file on
disk, beside the document of the last tab or beside the clipboard, a recovery copy beside its file, or two files named
on the command line. When the right side is a document in a tab, you can also take changes from the left side into
it, as described below; otherwise the window is exclusively a viewer, and in neither case does it write a file.

## Opening it
- **Tools → Compare with Disk** (Ctrl+D) compares the active document with its file, and is unavailable (greyed out)
  for an untitled document, for a file that was deleted or moved on disk, while the document loads or saves, and
  during a Replace All.
- **Tools → Compare with Clipboard** (Alt+T, then B) compares the selected text, or the whole document when nothing is
  selected, with the text on the clipboard, and is unavailable while the clipboard holds no text.
- **Tools → Rearview Diff** (Ctrl+Shift+D) compares the active document with the document of the last tab you were in,
  unsaved modifications included. That tab carries a small folded corner at its top left, and hovering over it names
  the command; when it closes, the corner moves to the tab you were in before it. After a start that reopened tabs, no
  tab carries the corner, and the command is unavailable, until you have changed tabs once.
- **Show diff** on the bar that reports a file changed on disk, or back on disk (see [Files changed on
  disk](files-changed-on-disk.md)), opens it too; the bar remains, so Reload and Keep mine are still available
  afterwards.
- **Compare** in the question about a recovery copy at start-up opens it as well, with the recovery copy on the right
  (see [Crash recovery](crash-recovery.md)).
- `vermilion --diff FILE1 FILE2` in a terminal opens it directly (see [Command-line
  options](command-line-options.md)).

Exactly one Compare window exists: every new comparison, however it is requested, appears in the identical window,
which immediately comes forward. The editor remains usable while the window is open, and a Compare window opened over
the editor closes automatically whenever the editor's window closes.

The window initially opens tall enough for 36 lines and wide enough for two sides of 80 characters, unless the screen
is smaller; you can resize it, and its size is not remembered.

## What it shows
- The right side displays the text you currently hold, which is the document, the selected part of it or the recovered
  copy, and the left side what it is compared with: the file on disk, the last tab or the clipboard. With `--diff`,
  FILE1 occupies the left and FILE2 the right, and the title above each side names it and gives the time of the
  comparison, for example "On disk: main.cpp (12:04:31)" and "In the editor: main.cpp (12:04:31)".
- Lines present exclusively on the left are red, lines present exclusively on the right are green, and modified lines
  are yellow on both sides; a grey row stands opposite every line that the other side does not have, so the two sides
  remain level.
- Within a pair of modified lines, the words that differ are marked in a stronger shade, unless the two lines have too
  little in common to be versions of each other.
- Each side displays the line numbers of its own text, so the numbers are those you see in the editor; for a selection
  they start at 1.
- Spaces and tabs count exactly, whereas the encoding and the line endings are not compared: the right end of the
  status line identifies them, for example "UTF-8, LF on both sides". Text on the clipboard has neither, so its side
  is named with those of the document.
- When exactly one side ends without a newline after its last line, the status text of the last change indicates it,
  for example "No newline at the end of the file on disk".
- The text has the editor's font, tab width and theme, and syntax colours determined individually by each side's
  file name, or by the document's beside the clipboard; lines never wrap, and you can select text but not type.
- Identical texts still open the window, and the status line reports "The two texts are identical."

## Taking changes into the document
Whenever the right side is a document in a tab, or a selection in one, small buttons stand beside every change, and the
bar holds the same buttons for the current change:
- **Use Left** (Alt+L, the arrow) replaces the document's lines with the left side's; for a green change, which only the
  document has, it removes those lines.
- **Use Both** (Alt+B, the plus) keeps the document's lines and inserts the left side's directly below them.
- **Keep Mine** (Alt+K, the tick) changes nothing and marks the place as decided; it is only available after a Merge
  (see [Files changed on disk](files-changed-on-disk.md)).

What happens then:
- A choice modifies the document in its tab and nothing else: no file changes until you save.
- After every choice the window compares again by itself and proceeds to the next change, so a single key per change
  takes you through the whole text.
- **Ctrl+Z** in the Compare window takes the latest choice back, and pressed again the one before it, up to a hundred.
  Once you have typed in the document, use Undo there instead, where each choice is likewise a single step.
- If the document has changed since the comparison, or is busy saving, nothing is chosen: the window compares again and
  the status line says so.
- The buttons are unavailable for a read-only document, and absent with `--diff` and for a recovery copy.

## A snapshot
The window displays the two texts as they were at the moment of comparison, which the time in the titles records; it
does not follow your typing or subsequent modifications to the file, but a line above the two sides tells you as soon
as one of them has changed. **Refresh** (F5) compares again, using the texts as they currently are, and meanwhile both
sides are empty and the status line displays "Comparing...". It compares the
same two documents again, whichever tab is active by then, and for a selection the same passage as you have since
edited it, even after the selection is gone. After a compared document has closed, Refresh reports "Cannot compare
again: the document was closed.", and without text on the clipboard "Cannot compare: there is no text on the
clipboard."

## Moving between changes
- The window opens on the first change, which carries stronger colours than every other and is therefore the current
  change.
- **Next Change** (F3) and **Previous Change** (Shift+F3) move to the following and the preceding change, wrapping
  around beyond the last or the first, which the status line indicates; both buttons are unavailable when there is no
  change.
- After a Merge that left places to decide, the window opens on the first of them, both buttons visit only those
  places until each is decided, and the status line counts them: "Undecided 1 of 2: line 6 on disk, line 6 in the
  editor".
- The status line identifies the current change, for example "Change 3 of 12: lines 118 to 124 on disk, lines 118 to
  127 in the editor".
- Both sides scroll together, vertically and horizontally.
- Escape, or the window's close button, closes the window immediately.

## Unchanged lines
- An uninterrupted run of unchanged lines is folded behind a grey row, for example "52 unchanged lines", on both
  sides, and three lines remain visible before and after every change, whereas a run that would hide fewer than ten
  lines is never folded.
- Clicking a grey row reveals its lines on both sides simultaneously, and the pointer becomes a hand above it.
- **Show All** (F4) reveals every folded run, and the button then reads **Fold Unchanged**, so F4 folds every run
  again; the button is unavailable when there is nothing to fold.
- Refresh, and every new comparison, start folded again, except while the Find window is visible (see below). A
  comparison after a choice keeps every fold open if you had revealed them all.

## Find
- **Find** in the bar, or Ctrl+F, opens a Find window for the Compare window, with Match case, Match whole word only
  and Regular expression as in the editor (see [Find, Replace and Go to Line](search-and-replace.md)), but without
  Replace.
- It searches exactly one side, the one you last clicked in, or the right side before you have clicked in either, and
  clicking in the opposite side moves the search there.
- Find cannot see folded lines, so opening it reveals every folded run automatically, and so does a new comparison
  while it is open. Folding with F4 while Find is open restarts the search on the lines still visible, and the count
  decreases to the matches visible there; F4 again reveals everything and restores every match.
- Closing the Find window, with Close or Escape, removes every highlight, and reopening it restores the identical text
  and its matches, unless you have selected text within one line of that side, which then becomes what Find searches
  for. Escape in the Compare window closes both windows simultaneously.

## When it cannot compare
Both sides remain empty and the status line explains the reason, which is invariably one of the following:
- a side over 10 MB, for example "Too large to compare: the file on disk is over 10 MB.";
- a file that resembles a binary file, or whose bytes are invalid in its encoding;
- a line longer than the Long line limit in Settings, 350,000 characters by default (see [Settings](settings.md));
- a side of more than 1,000,000 lines ("Too many lines to compare");
- a file that is missing or unreadable.

Wherever more than 10,000 lines differ in one place, that place appears as one modified block, and the status text of
that change ends with "More than 10,000 lines differ here: shown as one replaced block". A comparison may also perform
only a limited quantity of work, and the places it has not reached by then appear identically, as one modified block.
