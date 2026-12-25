# Printing

## From the document to the paper
File → Print… (Ctrl+P) prints the active document exactly as it stands at that moment, unsaved modifications
included, through the print dialog of GTK, which every GTK 4 application displays. The dialog chooses the printer or,
as Print to File, a PDF file; besides that it offers the paper and its orientation, the range of pages, the number of
copies, printing on both sides, and, under Selection, only the text that was selected.

- The status bar reports the end of a print together with its number of pages. Vermilion remains usable meanwhile,
  and whatever you type during a print changes nothing on the paper.
- Closing the window while pages are still on their way first completes the print and closes the window afterwards;
  closing it a second time abandons the print immediately.

## What a page looks like
- The text appears in the editor's font at 9 points, with margins of 20 mm (wider where the printer itself requires
  that), and a line too long for the paper continues on the following row.
- The colours are always those of the light theme, because the pale colours of a dark theme are barely legible on
  white paper.
- The **Text** tab of the dialog contains three boxes, which Vermilion remembers: **Colours** and **Header with the
  name and the page**, both on by default, and **Line numbers**, off by default. The numbers are those of the
  document, even when only a selection is printed.

## Print Preview
File → Print Preview (Ctrl+Shift+P) displays the pages in a window of its own, drawn by the same code that prints
them, and writes nothing to the disk. The Preview button of the print dialog opens the same window.

| Key | What it does |
|---|---|
| Page Down, Page Up | Next page, previous page |
| Ctrl+Home, Ctrl+End | First page, last page |
| Ctrl++, Ctrl+- | Zoom in, zoom out |
| Ctrl+0 | The whole page |
| Ctrl+P | Print… |
| Escape | Close the preview |

The three boxes above the page are those of the Text tab, and the page follows them immediately. The paper is the one
of the last print, or at first the usual paper of your country; the dialog's Page Setup tab changes it.

## Page breaks
Edit → Insert Page Break (Ctrl+Enter) inserts a form feed at the cursor, the character with which text files have
marked the end of a page ever since line printers. The editor displays it as a small box containing 000C; when
printed, the text behind it begins a new page and the box itself disappears. Backspace or Delete removes it like any
other character.

## What Vermilion remembers
The three boxes, the paper with its orientation, the printer, and the choices for both sides, colour and quality are
stored in `~/.config/vermilion/print.ini` (or under `$XDG_CONFIG_HOME`). The page range, the number of copies and the
name of a PDF file apply to one print only.
