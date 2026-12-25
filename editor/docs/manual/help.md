# Using the manual
The manual opens from Help → Index or with F1, presents one concise page for every topic, and initially displays the
list of topics, with the Contents tab of the side pane in front.

## The window
The manual occupies a window of its own, and only one exists: choosing Help → Index again brings the open window
forward immediately, and the editor remains usable meanwhile. The manual closes with its close button, and
automatically whenever the editor closes.

The buttons **Hide**, **Back** and **Forward** occupy the top; beneath them the side pane sits on the left and the
page on the right, and dragging the divider between them adjusts their relative widths. A status line at the bottom
displays the search counts and every message, and immediately after the editor starts, the page may briefly display
"Loading..." before the manual is available.

The page uses the system monospace font and the editor's colours, light or dark, whichever the editor currently
displays; text and tables follow the window's width, and a table that cannot become any narrower scrolls horizontally.

## Moving around
- Clicking a link opens another page; links are not underlined, but the pointer becomes a hand whenever it is
  positioned above one.
- **Back**, or Alt+Left, returns to the previous page, and is unavailable (greyed out) on the first page.
- **Forward**, or Alt+Right, revisits the page that Back left, and is unavailable whenever there is none.
- The mouse wheel and the scroll bar scroll the page vertically, and a page opened by a link always starts at the top.
- Ctrl+= enlarges the text, Ctrl+- reduces it, and Ctrl+0 restores its original size; the +, - and 0 keys of the
  numeric keypad work identically together with Ctrl.

## Contents
The first row of the Contents tab represents the list of topics, and the topics follow in the identical order, each
with its headings beneath it. The topic of the page currently displayed is expanded and its row is marked; clicking a
row opens its page, clicking a heading scrolls directly to it, and a topic that you expand or collapse manually stays
exactly as you left it.

## Search
- Ctrl+F reveals the side pane, activates the Search tab and places the cursor in the search box; type the text and
  press Enter to search every page.
- Match case, Whole word and Regex behave identically to Match case, Match whole word only and Regular expression in
  the Find window ([Find, Replace and Go to Line](search-and-replace.md)), and an invalid pattern produces a message
  on the status line.
- The results list contains one row for every page that matches, with its number of matches and a brief excerpt of its
  text; the status line indicates how many matches appear on how many pages, and clicking a row opens that page at its
  first match.
- Every page that you subsequently open displays the matches of the most recent search, and the current match carries
  the selection colours.
- F3 or **Next** advances to the following match on the page, Shift+F3 or **Previous** to the preceding one; the
  status line identifies the current match, for example "2 of 7 matches", and indicates whenever the search wraps
  around the page.
- Clearing the box and pressing Enter removes every highlight, whereas modifying the box without pressing Enter has no
  effect.

## Hide and Show
**Hide** conceals the side pane and gives its space to the page, and the button then reads **Show** and restores the
pane; the window retains its dimensions throughout. Ctrl+F also reveals a hidden pane, and every newly opened window
displays the pane.
