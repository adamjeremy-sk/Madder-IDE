# The window and tabs

## The window
From top to bottom the window contains the menu bar (File, Edit, Search, View, Tools, Help), the document tabs with
the editor, and the status bar; there is no toolbar, because every command resides in a menu that displays its
shortcut. Holding Alt reveals the underlined access letters in the menu bar. Tools → Compare with Disk (Ctrl+D)
displays the active document beside its file, Compare with Clipboard beside the clipboard's text, and Rearview Diff
(Ctrl+Shift+D) beside the document of the last tab you were in (see [Comparing texts](comparing-with-disk.md)), while
Tools → Settings… (Ctrl+Comma) opens the Settings window (see [Settings](settings.md)). Tools → Check Spelling turns
spell checking on or off for the active document, whose misspelt words Next Misspelt Word (F7) and Previous Misspelt
Word (Shift+F7) select in turn (see [Spell checking](spell-checking.md)). Help → Index (F1) opens this
manual, and Help → About displays the application's icon, version and licence. When a menu closes, whether after a
command or with Escape, the keyboard returns to the text.

## Size and position
- The window opens at the size that the two number boxes beside Start maximized in Settings specify, 1100 x 700 pixels
  unless you change it, or maximized whenever Start maximized is on (see [Settings](settings.md)); a size larger than
  the screen is automatically reduced to fit it. Un-maximizing returns to that size, and modifications of these two
  settings take effect only at the following start.
- Vermilion remembers neither the size at which you leave the window nor its position; to keep a particular size,
  press Use current size in Settings, then OK.
- The desktop, not Vermilion, determines where the window appears, because a GTK 4 application cannot position its own
  window. On Xfce, Window Manager Tweaks (in the Settings Manager) decides on its Placement tab: with "Minimum size of
  windows to trigger smart placement" at Large and "At the center of the screen" selected, every window opens in the
  middle of the screen.

## Starting
- Vermilion starts with one new document, "Untitled 1", unless On start in Settings is Reopen last tabs (see below);
  File → New File (Ctrl+N) creates another, and every new untitled document takes the lowest number not already in
  use.
- With Reopen last tabs, the files that occupied tabs at the previous quit (File → Quit, Ctrl+Q or the window's close
  button) open again in the identical order, with the same tab active; untitled tabs do not return, except one that
  you saved while quitting.
- At most 50 tabs return. With more, the first ones in tab order return, the active tab always among them, and the
  status bar counts the remainder after "Not reopened:", for example "70 files over the limit of 50".
- Each file opens exactly as File → Open opens it, so a binary file or a file with an excessively long line asks
  first. A file that no longer exists, or a name that now denotes a folder or anything other than a regular file, is
  skipped, and the status bar names it in full after "Not reopened:" (a message too long for the status bar loses its
  end).
- A file on a network share or a disk that does not answer delays none of the others: it returns to its place among the
  tabs once it answers, behind the active tab, or in front when it was the active one and you have neither typed nor
  changed tabs since. If you quit before then, it stays among the tabs to reopen (see [Opening and saving
  files](open-and-save.md)).
- If Vermilion did not end normally, the question about recovery copies comes first (see [Crash
  recovery](crash-recovery.md)) and the tabs follow; after a crash, the tabs of the previous normal quit return.
- Files named on the command line, or opened with "Open with", open instead of the previous tabs (see [Command-line
  options](command-line-options.md)), and starting Vermilion again without files while it is already running merely
  brings its window forward.

## Documents and tabs
- Every tab has an identical width; a long name is abbreviated with "…", and hovering over the tab displays it
  completely.
- A `*` before the name indicates that the document has unsaved modifications, and a small folded corner marks the
  last tab you were in, the one that Rearview Diff compares with.
- Its × button, a middle click on the tab, or File → Close Tab (Ctrl+W) closes a tab.
- When the active tab closes, the tab to its left becomes active (or the one to its right if it was the first),
  whereas closing any other tab leaves the active tab unaffected.
- View → Next Tab (Ctrl+Page Down) and View → Previous Tab (Ctrl+Page Up) activate the neighbouring tab, going round
  from the last tab to the first and back.
- Dragging a tab moves it to another position; when there are more tabs than fit, the arrows at either end of the tab
  strip and the mouse wheel over the tabs scroll through them.
- Vermilion never closes a tab on its own initiative.

## Larger and smaller text
View → Zoom In (Ctrl++) and Zoom Out (Ctrl+-), or the mouse wheel together with Ctrl, change the size of the text in
every tab and in the Compare window, from 50 % to 300 %, and View → Normal Size (Ctrl+0) restores it. The zoom lasts
until Vermilion closes; the permanent size of the text is the font in [Settings](settings.md).

## Closing with changes
Closing a tab or quitting with modified documents asks Save, Close Without Saving or Cancel; see [Opening and saving
files](open-and-save.md).

When the last tab closes, the window remains open and empty, and every command that requires a document is unavailable
(greyed out) until you open another. Quitting from the empty window leaves no tabs to reopen, so the following start
displays a blank page.

## The status bar
The left side displays messages, and the right side displays, for the active document, the language, what the
Tab key inserts with the tab width ("Spaces: 4" or "Tabs: 4"; see [Edit commands](edit-commands.md)), the encoding and the line ending (clicking either one opens its menu; see [Encodings and line
endings](encodings-and-line-endings.md)), the line and column of the cursor (a tab counts as every column it covers),
and INS or OVR, between which the Insert key alternates (inserting or overwriting).
