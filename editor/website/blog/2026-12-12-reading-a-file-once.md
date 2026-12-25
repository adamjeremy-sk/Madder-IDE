<!-- time: 22:00 -->
# Reading a file once

Until version 0.1.5, someone able to write to a file you had open in Vermilion could change it at just the right moment and the editor would never notice: no banner, no reload, and every later look at the file reported nothing.

## Three reads where one was enough

Opening a file took three separate reads: first a check read every byte to find the encoding, the line endings and the hash; then GtkSourceView, the library that holds the text, opened the file by its name a second time and loaded it. Last, the editor looked at the file a third time and remembered what it found there as its baseline, the time, the size and the hash that every later look compares with. Reloads went the same way, and so did saves, which also took their baseline from a fresh look after writing.

A pre-release review on 12 December, by a subagent of Claude that had not seen how the code was written, timed a write between those reads: it waited for the editor to finish loading, rewrote the file, and the third read took the rewritten file as the baseline. The tab went on showing the old text, and since the disk now matched the baseline, nothing ever looked changed. It worked three times out of three, at open and at reload. The keyed hash of 0.1.4 could not help, because the forged bytes were simply what got hashed.

## One read, kept

In 0.1.5 the check keeps every byte it reads, together with the time the file had when it was opened, and the tab loads exactly those bytes from memory, so their time, size and hash become the baseline and nothing reads the file a second time. A change made while the file loads now shows up at the next look, like any other change. Encoding → Reopen as goes through the same check, so a named pipe or a device put in the file's place is refused at once instead of hanging the tab.

After a save, Vermilion now reads the file back once and compares it with the text it wrote, decoded in the document's own encoding, and if they match, that becomes the baseline. If something wrote over the file in between, the baseline is one that no file can match, so the next look reports a change, and the next save asks before it overwrites anything.

## Two things we learned about GtkSourceView

Loading from memory in GtkSourceView 5.12 logs two critical warnings at the end of every load unless the library is also given the file's location, which it expects even when the bytes come from elsewhere. Vermilion therefore gives it the location alongside the bytes, and the warnings never appear.

The read-back after a save also turned up a bug in the library itself: when a text holds the rarely used paragraph separator, U+2029, GtkSourceView 5.12 writes two stray bytes from memory into the file right after it, and we are reporting it upstream. Meanwhile, the read-back sees that the file is not what was saved, so the next look reloads it and shows what is really on disk.

## Also in 0.1.5

- The large-file question of 0.1.4 now comes before File → Reload from Disk, the change bar's Reload and Encoding → Reopen as too, not only before File → Open.
- Searches with a regular expression that grows too costly now say so ("Search stopped: the pattern is too costly here"), in the editor and in the Help window, instead of reporting no match.
- Installing from the PPA with `add-apt-repository`, as the README describes, now limits the PPA to Vermilion's own packages, as the package's own installer already did.
