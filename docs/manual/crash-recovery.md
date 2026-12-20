# Crash recovery

Vermilion maintains a recovery copy of every document with unsaved modifications, so that a crash, a power failure or
a terminated process never costs you your text.

## What is copied
- Every document with unsaved modifications, untitled documents included, is copied approximately 5 seconds after you
  stop typing, and at the latest 30 seconds after the first unsaved modification since the previous copy; Vermilion
  writes the copies in the background, without interrupting your editing.
- A document that is currently loading receives no copy, and neither does a read-only document or a document of more
  than 100,000,000 characters, for which the status bar reports "Too large for recovery copies".
- Vermilion deletes a copy immediately when you save its document or close it without saving, and every remaining copy
  whenever you quit normally.
- If a copy cannot be written (the disk is full, the folder is unusable), the status bar reports "Could not write a
  recovery copy." once, and "Recovery copies are working again." as soon as copying functions properly again.

## Where the copies are kept
- The copies reside in your state folder, under `~/.local/state/vermilion/recovery/light/` (or under `$XDG_STATE_HOME`
  when that variable is set); every copy is a file with a random name, so that the name reveals nothing about what you
  were editing, and its permissions let only you read it.
- The folders `recovery` and `light` must be real folders: when a link has taken the place of either, Vermilion refuses
  to use it, so that your unsaved text cannot be redirected elsewhere, and the status bar reports that it could not
  write a copy. A link further up, such as a `~/.local/state` that you keep on another disk, works normally.
- Vermilion does not encrypt the copies: a document from an encrypted or removable drive also receives an ordinary
  copy in your home folder, which remains until Vermilion deletes it as described above, and a copy kept by Decide
  Later remains indefinitely.

## The question at the next start
- When the previous run did not end normally, Vermilion asks about every copy it finds, one at a time, once the window
  is visible. The question names the document, displays "(2 of 3)" when several are waiting, indicates when the copy
  was made and, for a document that belongs to a file, identifies that file and whether it has changed since.
- **Recover** opens the recovered text in a new tab, already marked as modified, so that the following Save writes it.
- **Compare** displays the copy beside its file in the Compare window (see [Comparing with the file on
  disk](comparing-with-disk.md)). The question waits while the window is open and returns, about the identical copy,
  when you close it, without Compare if the file has disappeared by then. Compare is available exclusively for a copy
  of a file that still exists: not for an untitled document, and not for a damaged copy. Quitting while the window is
  open keeps every copy that you have not answered for, and the next start asks about them again.
- **Discard** first asks "Delete this copy?": Delete removes the copy permanently, and Cancel returns to the original
  question.
- **Decide Later** (also Escape) keeps the copy unaltered and asks about it again at the following start.
- **Recover All** appears when two or more copies are waiting, and recovers every readable copy, in order, without
  additional questions.
- A copy that cannot be read is called damaged, and for it the only alternatives are Discard and Decide Later.
- A copy of a file that lies inside an open LUKS2 disk image is neither recovered nor compared, by Recover, Compare and
  Recover All alike: it stays for Vermilion IDE, and the status bar says so (see [Opening and saving
  files](open-and-save.md)).
- When the last question is answered and some copies were kept, the status bar indicates the number of copies that
  remain.
- When On start in Settings is Reopen last tabs, the tabs of the previous quit open after the last question (see [The
  window and tabs](window-and-tabs.md)), and a file that you have just recovered is not opened a second time.

## A recovered document
- It opens under its own name when it had one; if that file is already open in another tab, the text opens as an
  untitled document instead, and the status bar indicates it.
- The blank "Untitled 1" with which Vermilion starts closes automatically when the first copy is recovered, provided
  that you have not typed in it.
- A recovered document has no undo history; its recovery copy remains, and is renewed continually as you type, until
  you save the document or close it without saving.
- The first Save of a recovered file document examines the file: if the file changed on disk after the copy's text was
  based on it, Vermilion asks "Save Anyway" or "Cancel", as described in [Opening and saving files](open-and-save.md).
