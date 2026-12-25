# Comparing with the file on disk

The Compare window displays two texts side by side and colours every line that differs: the text in the editor beside
its file on disk, a recovery copy beside its file, or two files named on the command line. It is exclusively a viewer:
nothing that you do in it modifies a text or a file.

## Opening it
- **Tools → Compare with Disk** (Ctrl+D) compares the active document with its file, and is unavailable (greyed out)
  for an untitled document, for a file that was deleted or moved on disk, while the document loads or saves, and
  during a Replace All.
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

The window initially opens tall enough for 36 lines and wide enough for two sides of 80 characters; you can make it
smaller, and its size is not remembered.

## What it shows
- The left side displays the file on disk and the right side the text you currently hold: the editor's text, or the
  recovered copy. With `--diff`, FILE1 occupies the left and FILE2 the right, and the title above each side names it
  and gives the time of the comparison, for example "On disk: main.cpp (12:04:31)" and "In the editor: main.cpp
  (12:04:31)".
- Lines present exclusively on the left are red, lines present exclusively on the right are green, and modified lines
  are yellow on both sides; a grey row stands opposite every line that the other side does not have, so the two sides
  remain level.
- Spaces and tabs count exactly, whereas the encoding and the line endings are not compared: the right end of the
  status line identifies them, for example "UTF-8, LF on both sides".
- When exactly one side ends without a newline after its last line, the status text of the last change indicates it,
  for example "No newline at the end of the file on disk".
- The text has the editor's font, tab width and colour mode, and syntax colours determined individually by each side's
  file name; there are no line numbers, lines never wrap, and you can select text but not type.
- Identical texts still open the window, and the status line reports "The two texts are identical."

## A snapshot
The window displays the two texts as they were at the moment of comparison, which the time in the titles records; it
does not follow your typing or subsequent modifications to the file. **Refresh** (F5) compares again, using the texts
as they currently are, and meanwhile both sides are empty and the status line displays "Comparing...". After the
document has closed, Refresh reports "Cannot compare again: the document was closed."

## Moving between changes
- The window opens on the first change, which carries stronger colours than every other and is therefore the current
  change.
- **Next Change** (F3) and **Previous Change** (Shift+F3) move to the following and the preceding change, wrapping
  around beyond the last or the first, which the status line indicates; both buttons are unavailable when there is no
  change.
- The status line identifies the current change, for example "Change 3 of 12: lines 118 to 124 on disk, lines 118 to
  127 in the editor".
- Both sides scroll together, vertically and horizontally.
- Escape, or the window's close button, closes the window immediately.

## Unchanged lines
- An uninterrupted run of unchanged lines is folded behind a grey row, for example "52 unchanged lines", on both
  sides, and three lines remain visible before and after every change.
- Clicking a grey row reveals its lines on both sides simultaneously, and the pointer becomes a hand above it.
- **Show All** (F4) reveals every folded run, and the button then reads **Fold Unchanged**, so F4 folds every run
  again; the button is unavailable when there is nothing to fold.
- Refresh, and every new comparison, start folded again, except while the Find window is visible (see below).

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
