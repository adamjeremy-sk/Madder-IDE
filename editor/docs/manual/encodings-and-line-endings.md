# Encodings and line endings

## Encoding
- Before a file loads, Vermilion determines its encoding: UTF-8 if every byte is valid UTF-8; UTF-16 LE or BE if the
  file begins with that byte-order mark (BOM); otherwise Windows-1252, or Latin-1 when the file contains one of the
  five bytes that only Latin-1 defines.
- The Encoding panel in the status bar permanently displays it, as UTF-8, UTF-8 with BOM, UTF-16 LE, UTF-16 BE,
  Windows-1252 or Latin-1, and clicking the panel opens its menu.
- **Reopen as** reads the file again from disk in the encoding you select (UTF-8, UTF-16 LE, UTF-16 BE, Windows-1252,
  Latin-1), which corrects an inaccurate guess. A file over the Large file limit (see [Settings](settings.md)) first
  asks "Reopen Anyway" or "Cancel", as opening it does, and a document with unsaved modifications then asks: Save and
  Reopen (which saves in the current encoding, then reloads), Discard Changes and Reopen, or Cancel. The file is read
  exactly as an open reads it, so when a folder, a named pipe or a device has replaced it, the document stays
  unaltered and Vermilion explains why it could not reopen the file, and a file whose bytes are invalid in the selected
  encoding opens read-only.
- A part of a file that is invalid in its encoding appears as escapes, for example `\FF`. Half of a surrogate pair in
  UTF-16 is such a part, and so is each of the five bytes that Windows-1252 leaves undefined. The document then opens
  read-only, so that a save never alters the original bytes.
- **Save as** determines the encoding that the following save writes: UTF-8, UTF-8 with BOM, UTF-16 LE, UTF-16 BE,
  Windows-1252 or Latin-1. The document counts as modified, so Save writes it, and a character that the encoding
  cannot represent makes the save report an error.
- A byte-order mark remains at the beginning of the text as an invisible character and is written back, and UTF-16
  always carries one; Save as → UTF-8 with BOM adds the mark, and Save as → UTF-8 removes it.

## Line endings
- The Line Ending panel displays LF, CRLF or CR, and every new document uses LF.
- A file that mixes several kinds of line ending displays Mixed, and the status bar identifies the ending that the
  following save will write on every line: the one that most lines already have.
- Clicking the panel and selecting Convert to → LF, CRLF or CR makes the following save write that ending on every
  line.
