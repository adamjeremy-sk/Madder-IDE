# Opening and saving files

## Opening
- File → Open… (Ctrl+O) displays the file dialog, which starts in your home folder, and opens the selected file in a
  new tab; a file that is already open merely becomes the active tab.
- Files that you drag from a file manager and drop anywhere on Vermilion's window open in the same way, each in its own
  tab and in the order in which they arrive. A dragged piece of text, or a link from a web browser, is inserted into
  the document instead.
- In a file manager, "Open With" → Vermilion Editor opens the selected files exactly as File → Open… does, and when
  Vermilion is already running they open as new tabs in its window, which comes forward. Vermilion is offered for plain
  text, which includes most source and configuration files, and for empty files; whether it becomes the default
  application for these is your decision in the file manager.
- Before a file loads, Vermilion reads it once from beginning to end ("Checking “name”… 40%" in the status bar) to
  determine its encoding, its line endings and whether it resembles a text file. Only then does it load what it read
  ("Loading “name”… 40%"), without reading the file a second time: the tab shows exactly the text that was checked, and
  a change made to the file meanwhile is noticed later like any other (see [Files changed on
  disk](files-changed-on-disk.md)). The tab is not editable until the load ends, and syntax colouring begins
  afterwards, which keeps enormous files responsive.
- A file larger than 100 MB (Large file limit, a setting; see [Settings](settings.md)) can take several times its size
  in memory, so Vermilion asks "Open Anyway" or "Cancel" before it reads such a file at all, and Cancel leaves it
  unread.
- Only regular files open: a folder, a named pipe, a device or a missing path is refused with a message, from File →
  Open… just as from the command line or Open Recent.
- A network share or a disk that does not answer holds up neither the window nor the other files: they open meanwhile,
  and after 5 seconds the status bar names the file, for example "Waiting for “notes.txt”: its disk or network share
  does not answer yet." Such a file opens once it is answered for, at its own place among the tabs and behind the
  active one, so that it does not interrupt you.
- A file that contains NUL characters resembles a binary file, and a file with a line longer than 350,000 characters
  (Long line limit, a setting; see [Settings](settings.md)) can make any text editor slow or unresponsive. For either,
  Vermilion first asks "Open Anyway" or "Cancel", and a binary file opened anyway is read-only.
- A file with bytes that cannot be displayed as text in the encoding it was read in also opens read-only, and the
  status bar indicates this; a read-only document cannot be saved, so File → Save is unavailable (greyed out).
- When the file is not plain UTF-8, the status bar indicates how it was interpreted, for example "Opened “name” as
  Windows-1252"; see [Encodings and line endings](encodings-and-line-endings.md).
- File → Reload from Disk (Ctrl+R) reads the active document's file again; see [Files changed on
  disk](files-changed-on-disk.md).
- View → Word Wrap switches word wrap on or off for the active document, and every document opens without it.

## Open Recent
- File → Open Recent, directly beneath File → Open…, lists the six most recently opened files, the newest at the top;
  every entry displays the file's name only, so two identically named files from different folders look identical.
- A file moves to the top of the list whenever it opens in a tab, whether through File → Open…, Open Recent, the
  command line or "Open with", or after the command line has created it. A save that gives a document a new name (Save
  As, or the first save of an untitled document) places the new name at the top, and the previous name stays where it
  was.
- Nothing else modifies the list. Asking for a file that is already open merely displays its tab, and the tabs
  reopened at a start, recovered documents, files displayed only in the Compare window, reloads and a save under the
  document's own name leave the list unaltered. A file that fails to load, or that you cancel at the "Open Anyway"
  question, is not added.
- Selecting an entry opens the file exactly as File → Open… does: a file that is already open merely becomes the
  active tab, and a binary file or a file with an excessively long line asks first.
- If the file no longer exists, the status bar names it in full, for example "/home/me/notes.txt does not exist", and
  the entry leaves the list. Every other problem (missing permission, Cancel at a question) keeps the entry, and
  Vermilion does not verify the entries when the menu opens.
- **Clear Recent**, at the bottom of the submenu, empties the list immediately; an empty list displays an unavailable
  "No recent files", and Clear Recent is likewise unavailable.
- Open Recent has no access letter: press Alt+F, then Down twice, then Right or Enter.
- The list belongs to Vermilion, independently of the desktop's list of recent files, and is saved immediately after
  every modification, so it survives a crash; see [Settings](settings.md), "What Vermilion remembers".

## Saving
- File → Save (Ctrl+S) writes the document back to its file, and for an untitled document asks for a name, exactly
  like Save As.
- File → Save As… (Ctrl+Shift+S) asks for a name (an untitled document is offered in your home folder) and saves
  there; the tab then displays the new name, and the syntax colouring follows the new file type. If the name belongs
  to a file that is open in another tab, Vermilion refuses and says so.
- The status bar displays "Saving “name”… 40%" and then "Saved “name”.", and the document is not editable while it
  loads or saves.
- Vermilion writes exactly what you see: a file without a line break at its end does not acquire one, and a byte-order
  mark is kept. The text goes into a new file beside the original, which then replaces it, so an unsuccessful save
  leaves the previous file intact. A symbolic link stays a link, and the file it points to is the one replaced; only a
  file with several names (hard links) is written in place, so that all of them keep the same contents. Vermilion then
  reads the file back to verify it, and a bar above the text appears if it does not hold what you saved (see [Files
  changed on disk](files-changed-on-disk.md)).
- If the file changed on disk since you opened it or last saved it, Vermilion asks "Save Anyway" or "Cancel", and Save
  Anyway replaces the version on disk with yours; Vermilion also reports such a modification as soon as it notices it
  (see [Files changed on disk](files-changed-on-disk.md)).
- If saving fails (the disk is full, the folder is read-only), the document remains unsaved and a message explains the
  reason. When a save in place fails halfway and leaves the file incomplete, the document counts as unsaved even without
  modifications of your own, and Vermilion keeps a recovery copy of it.
- A text that contains a paragraph separator (U+2029), an invisible character that sometimes arrives with pasted text,
  cannot be saved, and the message explains how to find it with Search → Find.

## Closing and quitting
- Closing a tab with unsaved modifications asks Save, Close Without Saving or Cancel: Save saves first and then closes
  (for an untitled document it asks for a name, and cancelling that cancels the close), whereas Cancel, Escape or
  Enter keeps the tab.
- Quitting (File → Quit, Ctrl+Q, or the window's close button) asks about every modified document in turn, displaying
  its tab; Save and Close Without Saving proceed to the next one, and Cancel stops the quit.
- Before either question, Vermilion checks whether the document's file has changed or vanished on disk, which decides
  how the question is worded; when that check takes longer than 5 seconds, as on a network drive that has stopped
  responding, it asks the usual question without waiting for the result.
