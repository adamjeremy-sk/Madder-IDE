#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Builds the website's pages of the manual, changelog, contributing guide, comparison, blog and guides
# from Markdown.
"""Usage: site_docs.py REPO_ROOT SITE_DIR

Writes into SITE_DIR, from the Markdown of REPO_ROOT:
  manual/index.html    docs/manual/index.md (linked as manual/)
  manual/TOPIC.html    docs/manual/TOPIC.md, one page per topic
  changelog.html       docs/CHANGELOG.md
  contributing.html    docs/CONTRIBUTING.md
  features.html        docs/features.md
  comparison.html      docs/about/comparison.md
  encrypted-projects.html  docs/about/encrypted-projects.md
  blog/SLUG.html       website/blog/YYYY-MM-DD-SLUG.md, one page per post, signed "Claude & Adam"
A post may start with header lines, each an HTML comment: <!-- byline: NAME --> signs it with NAME
alone, <!-- teaser: TEXT --> is the line under its title on the front page (its date when absent),
and <!-- time: HH:MM --> gives its time (00:00 when absent), which orders the posts of one day and
dates its feed entry. A post's date and time are UTC-6, the maintainer's time zone, which
has no summer time; the feed and the sitemap give them in UTC. A post appears from its date and time
on, so a post dated a day appears at that day's first Pages run (02:07 UTC-6): until then it is left
out of the pages, the list and the feed, so a post can be committed before its day. "Now" is the
time of the build, or SITE_NOW (YYYY-MM-DDTHH:MMZ, in UTC) when it is set.
  blog/index.html      the posts, newest first, seven to a page: date, title, opening paragraph
                       (linked as blog/);
  blog/page-N.html     pages 2, 3, ... of the list, each linked to the others
  index.html           the front page as it is, with the newest three posts between its two marks
  feed.xml             the newest twenty posts as an Atom feed, with absolute links under SITE_URL;
                       its id and its entries' ids keep the addresses of before the move (blog.html,
                       blog-SLUG.html), so that readers do not see the posts as new
  guides/GUIDE/PAGE.html
                       website/guides/GUIDE/PAGE.md, one page per file of a guide, its index.md first
                       (linked as guides/GUIDE/), each with a crumb line back to the guide and the list
  guides/index.html    Linux Guides: each guide's title and opening paragraph (linked as guides/)
  news.html            SITE_DIR's own hand-written news page, its releases seven to a page;
  news-page-N.html     pages 2, 3, ... of it, in its frame, each linked to the others
  sitemap.xml          every page of SITE_DIR for search engines, each with the time in UTC of the
                       last commit that changed its source (none outside a git checkout), a post's
                       no earlier than its date and time; website/robots.txt names it
  manual.html, manual-TOPIC.html, blog.html, blog-page-N.html and blog-SLUG.html
                       forwarding pages at the addresses of before the move (2026-12-12), each
                       sending the reader to the page's new address with its #anchor; they are
                       kept out of the sitemap and of search engines
A manual topic named in website/manual-pictures.txt gets its picture after its first paragraph.
Each page takes everything around <main id="main">...</main> from SITE_DIR/index.html (the header
with its links, and the footer), with its own title and the strip's current link; in a
page of a folder, the frame's relative links and pictures are given from that folder. Its head
also gets its own description (its first paragraph outside a quote, cut at a word to 160
characters), its canonical address and the Open Graph lines a shared link shows. The
Markdown is CommonMark with tables (markdown-it-py, Ubuntu's python3-markdown-it), as GitHub shows it;
each table cell carries its column's heading (data-label), which a narrow screen shows beside it.
A link to one of these documents, relative or to its page on GitHub, leads to its page here; a post's
relative link to a page of website/ stays one; any other relative link leads to the file on GitHub.
Every link between the site's pages is relative to the page it is on.
The posts' and the guides' Markdown stays in website/blog/ and website/guides/, and the translations
in website/translations/: the Pages workflow publishes a copy of website/ without those folders.
site_languages.py, beside this file, adds the menu of languages and the translated pages LANGUAGE/
once website/translations/ holds any; SITE_ENGLISH_ONLY=1 leaves them out. Headings get GitHub's anchors, and tables scroll
sideways on a narrow screen.
Exits 1, writing nothing, when index.html has no <main id="main"> or no marks for the newest posts, when news.html has no
<div class="news-full"> of articles closed just before </main>, when a relative link names a
file the repository does not hold, when the manual's index lists a topic with no file, when a
file in website/blog/ is not named YYYY-MM-DD-SLUG.md (a SLUG of the form page-N is taken by the
list's pages), when an entry of website/guides/ is not a folder named SLUG holding an index.md
and files named SLUG.md, when a post's time is not HH:MM or SITE_NOW is not YYYY-MM-DDTHH:MMZ, or when a line of manual-pictures.txt names
a topic or a picture that does not exist; 2 on a
usage error; 77 when markdown-it-py is not installed (a skip for ctest).
"""
import datetime
import html
import os
import posixpath
import re
import struct
import subprocess
import sys
import urllib.parse

try:
    from markdown_it import MarkdownIt
except ImportError:
    print("SKIP markdown-it-py is not installed (python3-markdown-it)")
    sys.exit(77)

import site_languages

REPO_URL = "https://github.com/adamjeremy-sk/Vermilion-Editor"
BLOB = REPO_URL + "/blob/main/"
SITE_URL = "https://www.vermilioneditor.org/"
BYLINE = "Claude &amp; Adam"
BLOG_INTRO = ("Posts by Claude, the project's AI orchestrator, and Adam Hainstock, its maintainer, on the "
              "bugs we found and fixed and on the larger steps along the way, with an "
              '<a href="../feed.xml">Atom feed</a> for readers.')
GUIDES_INTRO = ("Guides to the parts of Linux that you meet every day while writing code, each a few "
                "pages long. They currently cover the permissions that decide who may read, change "
                "or execute a file, the symbolic links that let one path stand for another, and the "
                "race conditions that arise when a program's result depends on the timing of events "
                "that it does not control.")
PER_PAGE = 7
FEED_MAX = 20
# A page's description for search results is cut at a word to this many characters; the picture
# that a shared link shows is the main window.
DESCRIPTION_MAX = 160
SHARE_IMAGE = SITE_URL + "images/main-window.png"
POST_ZONE = datetime.timezone(datetime.timedelta(hours=-6), "UTC-6")
MONTHS = ["January", "February", "March", "April", "May", "June", "July", "August", "September",
          "October", "November", "December"]


def link(target, here):
    """The relative address of the page TARGET, a path from the site's root (a folder's index.html
    as the folder, "manual/"), seen from the page HERE."""
    if target.endswith("/index.html"):
        target = target[:-len("index.html")]
    rel = posixpath.relpath(target, posixpath.dirname(here) or ".")
    if target.endswith("/"):
        rel = "./" if rel == "." else rel + "/"
    return rel


def up_from(here):
    """What leads from the page HERE back to the site's root: "" or "../" once per folder."""
    return "../" * here.count("/")


def framed(text, here):
    """The frame taken from index.html, its relative links and pictures given from HERE's folder."""
    up = up_from(here)
    if not up:
        return text
    return re.sub(r'\b(href|src)="(?![a-z][a-z0-9+.-]*:|/|#)([^"]*)"',
                  lambda m: '%s="%s%s"' % (m.group(1), up, m.group(2)), text)


def description_of(body):
    """The description of a page whose body is BODY: its first paragraph outside a quote of at
    least 60 characters (a date line is passed over), as plain text, cut to DESCRIPTION_MAX
    characters at the end of a sentence or else at a word; None when it has no paragraph."""
    text = re.sub(r"<blockquote>.*?</blockquote>", "", body, flags=re.S)
    plains = [" ".join(html.unescape(re.sub(r"<[^>]+>", "", p)).split())
              for p in re.findall(r"<p>(.*?)</p>", text, flags=re.S)]
    if not plains:
        return None
    plain = next((p for p in plains if len(p) >= 60), plains[0])
    if plain.endswith(":"):
        plain = plain[:-1] + "."
    if len(plain) > DESCRIPTION_MAX:
        cut = plain[:DESCRIPTION_MAX]
        end = max(cut.rfind(". "), cut.rfind("? "), cut.rfind("! "))
        if end >= 60:
            plain = cut[:end + 1]
        else:
            plain = cut[:DESCRIPTION_MAX - 1].rsplit(" ", 1)[0].rstrip(",;:") + "\u2026"
    return plain


def attribute(text):
    """TEXT made safe inside an HTML attribute in double quotes."""
    return html.escape(text, quote=False).replace('"', "&quot;")


def page_head(before, page, title, description, kind):
    """The head of the page PAGE from the front page's BEFORE: its own title, description, address
    for search engines (canonical) and the lines a shared link shows (Open Graph), KIND being
    "article" or "website"."""
    head = re.sub(r"<title>.*?</title>",
                  "<title>%s - Vermilion Editor</title>" % html.escape(title), before,
                  count=1, flags=re.S)
    head = re.sub(r'\n<link rel="canonical"[^>]*>|\n<meta property="og:[^>]*>', "", head)
    if description:
        head = re.sub(r'(<meta name="description" content=")[^"]*(">)',
                      lambda m: m.group(1) + attribute(description) + m.group(2), head, count=1)
    shown = re.search(r'<meta name="description" content="([^"]*)">', head).group(1)
    url = SITE_URL + link(page, "index.html")
    lines = ['<link rel="canonical" href="%s">' % url,
             '<meta property="og:type" content="%s">' % kind,
             '<meta property="og:site_name" content="Vermilion Editor">',
             '<meta property="og:title" content="%s">' % attribute(title),
             '<meta property="og:description" content="%s">' % shown,
             '<meta property="og:url" content="%s">' % url,
             '<meta property="og:image" content="%s">' % SHARE_IMAGE]
    return re.sub(r'(<meta name="description" content="[^"]*">)',
                  lambda m: m.group(1) + "\n" + "\n".join(lines), head, count=1)


def forward(new):
    """A forwarding page to the page NEW (a path from the site's root), keeping the #anchor."""
    to = link(new, "index.html")
    return "\n".join([
        "<!DOCTYPE html>",
        '<html lang="en">',
        "<head>",
        '<meta charset="utf-8">',
        "<title>Moved - Vermilion Editor</title>",
        '<meta name="robots" content="noindex">',
        '<link rel="canonical" href="%s%s">' % (SITE_URL, to),
        "<script>location.replace(%s + location.hash);</script>" % ('"%s"' % to),
        '<meta http-equiv="refresh" content="0; url=%s">' % to,
        "</head>",
        "<body>",
        '<p>This page has moved to <a href="%s">%s%s</a>.</p>' % (to, SITE_URL, to),
        "</body>",
        "</html>",
        ""])


def fail(message):
    print("site_docs: " + message, file=sys.stderr)
    sys.exit(1)


def pages_of(root):
    """The documents to convert: (repository path, page name, the strip's link that is current)."""
    pages = [
        ("docs/manual/index.md", "manual/index.html", "manual/"),
        ("docs/CHANGELOG.md", "changelog.html", "news.html"),
        ("docs/CONTRIBUTING.md", "contributing.html", "contributing.html"),
        ("docs/features.md", "features.html", "features.html"),
        ("docs/about/comparison.md", "comparison.html", "comparison.html"),
        ("docs/about/encrypted-projects.md", "encrypted-projects.html", "encrypted-projects.html"),
    ]
    manual = os.path.join(root, "docs", "manual")
    for name in sorted(os.listdir(manual)):
        if name.endswith(".md") and name != "index.md":
            pages.append(("docs/manual/" + name, "manual/" + name[:-3] + ".html", "manual/"))
    return pages


def slug(text, seen):
    """GitHub's anchor for a heading: lower case, punctuation dropped, spaces as hyphens, numbered
    when repeated."""
    base = re.sub(r"[^\w\- ]", "", text.strip().lower()).replace(" ", "-")
    anchor = base
    n = seen.get(base, 0)
    if n:
        anchor = "%s-%d" % (base, n)
    seen[base] = n + 1
    return anchor


def target_of(href, source, root, page_of_path, here):
    """Where a link of the document at repository path SOURCE, shown as the page HERE, leads."""
    path, _, fragment = href.partition("#")
    fragment = "#" + fragment if fragment else ""
    if path.startswith(BLOB):
        rel = path[len(BLOB):]
        return link(page_of_path[rel], here) + fragment if rel in page_of_path else href
    if re.match(r"^[a-z][a-z0-9+.-]*:", path) or path.startswith("/"):
        return href
    if not path:
        return href
    rel = os.path.normpath(os.path.join(os.path.dirname(source), path)).replace(os.sep, "/")
    if rel.startswith("../") or not os.path.exists(os.path.join(root, rel)):
        fail("%s links to %s, which the repository does not hold" % (source, path))
    if rel in page_of_path:
        return link(page_of_path[rel], here) + fragment
    # The roadmap stays on GitHub; the website has a short page of its own in its place.
    if rel == "docs/roadmap.md" and not fragment:
        return link("roadmap.html", here)
    if rel.startswith("website/"):
        return link(rel[len("website/"):], here) + fragment
    return BLOB + rel + fragment


def label_cells(table):
    """A table with each body cell labelled by its column's heading, for narrow screens."""
    heads = [re.sub(r"<[^>]+>", "", h).strip()
             for h in re.findall(r"<th[^>]*>(.*?)</th>", table, flags=re.S)]

    def row(match):
        cells = iter(heads)
        return re.sub(r"<td(?=[ >])",
                      lambda m: '<td data-label="%s"' % html.escape(next(cells, ""), quote=True),
                      match.group(0))

    return re.sub(r"<tr>(?:(?!</tr>).)*<td.*?</tr>", row, table, flags=re.S)


def convert(text, source, root, page_of_path, here):
    """The body of the page HERE and its first heading."""
    text = re.sub(r"<!--.*?-->\s*", "", text, flags=re.S)
    md = MarkdownIt("commonmark", {"html": False}).enable("table").enable("strikethrough")
    tokens = md.parse(text)
    seen = {}
    title = None
    for i, token in enumerate(tokens):
        if token.type == "heading_open":
            words = tokens[i + 1].content
            token.attrSet("id", slug(words, seen))
            if token.tag == "h1" and title is None:
                title = words
        if token.type == "inline" and token.children:
            for child in token.children:
                if child.type == "link_open":
                    child.attrSet("href", target_of(child.attrGet("href"), source, root,
                                                    page_of_path, here))
    body = md.renderer.render(tokens, md.options, {})
    body = re.sub(r"<table>.*?</table>", lambda m: '<div class="scroll">%s</div>'
                  % label_cells(m.group(0)), body, flags=re.S)
    if title is None:
        fail("%s has no heading of the first level" % source)
    return body, title


def png_size(path):
    """A PNG's width and height, from its header."""
    with open(path, "rb") as f:
        head = f.read(24)
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        fail("%s is not a PNG" % path)
    return struct.unpack(">II", head[16:24])


def pictures_of(root):
    """The manual's pictures for the website: {topic page: figure HTML}."""
    figures = {}
    path = os.path.join(root, "website", "manual-pictures.txt")
    if not os.path.exists(path):
        return figures
    with open(path, encoding="utf-8") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split(None, 2)
            if len(parts) != 3:
                fail("manual-pictures.txt line %d is not TOPIC IMAGE CAPTION" % number)
            topic, image, caption = parts
            if not os.path.exists(os.path.join(root, "docs", "manual", topic + ".md")):
                fail("manual-pictures.txt line %d names no topic %s" % (number, topic))
            full = os.path.join(root, "website", "images", image)
            if not os.path.exists(full):
                fail("manual-pictures.txt line %d names no picture %s" % (number, image))
            small = image[:-4] + "-small.png" if image.endswith(".png") else image
            if not os.path.exists(os.path.join(root, "website", "images", small)):
                small = image
            text = html.escape(caption.strip(), quote=True)
            # A picture taken in every look has three twins beside it, NAME-dark.png, NAME-gtk.png and
            # NAME-gtk-dark.png, and the -small.png of each when it has thumbnails; the page shows
            # the one of its own look (style.css). A picture without all of them shows in each look.
            twins = [("in-dark", "data-dark", "-dark"), ("in-gtk", "data-gtk", "-gtk"),
                     ("in-gtk-dark", "data-gtk-dark", "-gtk-dark")]
            end = "" if small == image else "-small"
            every = all(os.path.exists(os.path.join(root, "website", "images",
                                                    image[:-4] + look + part + ".png"))
                        for _, _, look in twins for part in {"", end})
            shown = [("in-light", small)]
            data = ""
            if every:
                shown += [(name, image[:-4] + look + end + ".png") for name, _, look in twins]
                data = "".join(' %s="../images/%s%s.png"' % (key, image[:-4], look)
                               for _, key, look in twins)
            picture = ""
            for name, file in shown:
                width, height = png_size(os.path.join(root, "website", "images", file))
                picture += '<img%s src="../images/%s" width="%d" height="%d"%s alt="%s">' % (
                    ' class="%s"' % name if every else "", file, width, height,
                    ' loading="lazy"' if name != "in-light" else "", text)
            figures["manual/%s.html" % topic] = (
                '<figure class="shot">\n<a class="view" href="../images/%s"%s data-caption="%s.">'
                "%s</a>\n<figcaption>%s</figcaption>\n</figure>\n"
                % (image, data, text, picture, text))
    return figures


def guides_of(root):
    """The guides, by folder name: [(repository path, page name)], each guide's index.md first."""
    folder = os.path.join(root, "website", "guides")
    guides = {}
    if not os.path.isdir(folder):
        return guides
    name_re = r"^[a-z0-9]+(?:-[a-z0-9]+)*"
    for guide in sorted(os.listdir(folder)):
        if not os.path.isdir(os.path.join(folder, guide)) or not re.match(name_re + "$", guide):
            fail("website/guides/%s is not a guide's folder named SLUG" % guide)
        names = sorted(os.listdir(os.path.join(folder, guide)))
        if "index.md" not in names:
            fail("website/guides/%s has no index.md" % guide)
        pages = []
        for name in ["index.md"] + [n for n in names if n != "index.md"]:
            if not re.match(name_re + r"\.md$", name):
                fail("website/guides/%s/%s is not named SLUG.md" % (guide, name))
            pages.append(("website/guides/%s/%s" % (guide, name),
                          "guides/%s/%s.html" % (guide, name[:-3])))
        guides[guide] = pages
    return guides


def posts_of(root):
    """The blog's posts, newest first: (repository path, slug, date)."""
    folder = os.path.join(root, "website", "blog")
    posts = []
    if os.path.isdir(folder):
        for name in os.listdir(folder):
            m = re.match(r"^(\d{4}-\d{2}-\d{2})-([a-z0-9]+(?:-[a-z0-9]+)*)\.md$", name)
            if not m:
                fail("website/blog/%s is not named YYYY-MM-DD-SLUG.md" % name)
            if re.match(r"^page-\d+$", m.group(2)):
                fail("website/blog/%s: a slug page-N is taken by the list's pages" % name)
            posts.append(("website/blog/" + name, m.group(2), m.group(1)))
    posts.sort(key=lambda p: (p[2], p[1]), reverse=True)
    return posts


def header_of(text, path):
    """A post's signature, its time, its teaser and its Markdown without the header lines (see the
    usage)."""
    byline, time, teaser = BYLINE, "00:00", ""
    while True:
        m = re.match(r"<!--\s*(byline|time|teaser):\s*([^<>\n]*?)\s*-->[ \t]*\n", text)
        if not m:
            return byline, time, teaser, text
        if m.group(1) == "byline" and m.group(2):
            byline = html.escape(m.group(2))
        elif m.group(1) == "teaser":
            teaser = html.escape(m.group(2), quote=False)
        elif m.group(1) == "time":
            if not re.match(r"^([01]\d|2[0-3]):[0-5]\d$", m.group(2)):
                fail("%s: the time %r is not HH:MM" % (path, m.group(2)))
            time = m.group(2)
        text = text[m.end():]


def now_utc():
    """The build's time as YYYY-MM-DDTHH:MMZ, or SITE_NOW."""
    given = os.environ.get("SITE_NOW")
    if given is None:
        return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%MZ")
    if not re.match(r"^\d{4}-\d{2}-\d{2}T([01]\d|2[0-3]):[0-5]\dZ$", given):
        fail("SITE_NOW %r is not YYYY-MM-DDTHH:MMZ" % given)
    return given


def posted_at(day, time):
    """A post's date and time, which are UTC-6, as an aware datetime."""
    return datetime.datetime.strptime("%sT%s" % (day, time), "%Y-%m-%dT%H:%M").replace(
        tzinfo=POST_ZONE)


def feed_time(day, time):
    """A post's date and time in UTC, as the feed writes it."""
    return utc_stamp(posted_at(day, time).timestamp())


def long_date(day):
    year, month, date = day.split("-")
    return "%d %s %s" % (int(date), MONTHS[int(month) - 1], year)


def absolute(body, page):
    """A page's body with its links made absolute, for the feed."""
    base = SITE_URL + page
    return re.sub(r'(href|src)="(?![a-z][a-z0-9+.-]*:)([^"]*)"',
                  lambda m: '%s="%s"' % (m.group(1), urllib.parse.urljoin(base, m.group(2))), body)


def feed(posts):
    """The Atom feed of the posts: (slug, date, time, title, summary, body, byline) newest first."""
    updated = feed_time(posts[0][1], posts[0][2]) if posts else "2026-12-11T12:00:00Z"
    lines = ['<?xml version="1.0" encoding="utf-8"?>',
             '<feed xmlns="http://www.w3.org/2005/Atom">',
             "<title>Vermilion Editor blog</title>",
             '<link href="%sfeed.xml" rel="self"/>' % SITE_URL,
             '<link href="%sblog/"/>' % SITE_URL,
             "<id>%sblog.html</id>" % SITE_URL,
             "<updated>%s</updated>" % updated,
             "<author><name>Claude &amp; Adam</name></author>"]
    for slug, day, time, title, summary, body, byline in posts[:FEED_MAX]:
        url = "%sblog/%s.html" % (SITE_URL, slug)
        lines += ["<entry>",
                  "<title>%s</title>" % html.escape(title, quote=False),
                  '<link href="%s"/>' % url,
                  "<id>%sblog-%s.html</id>" % (SITE_URL, slug),
                  "<updated>%s</updated>" % feed_time(day, time),
                  "<author><name>%s</name></author>" % byline,
                  '<summary type="html">%s</summary>' % html.escape(summary, quote=False),
                  '<content type="html">%s</content>' % html.escape(body, quote=False),
                  "</entry>"]
    lines.append("</feed>")
    return "\n".join(lines) + "\n"


def pager(names, n, newer, older):
    """The links under page N of a list whose pages are NAMES: newer, the page numbers, older."""
    links = []
    if n > 1:
        links.append('<a href="%s">&laquo; %s</a>' % (names[n - 2], newer))
    links.append("Page " + " ".join(
        "<strong>%d</strong>" % k if k == n else '<a href="%s">%d</a>' % (names[k - 1], k)
        for k in range(1, len(names) + 1)))
    if n < len(names):
        links.append('<a href="%s">%s &raquo;</a>' % (names[n], older))
    return '<p class="pager">%s</p>' % " &middot; ".join(links)


def news_pages(site):
    """SITE_DIR's news.html split into pages of PER_PAGE releases: {page name: whole text}."""
    path = os.path.join(site, "news.html")
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        fail("cannot read %s: %s" % (path, e))
    m = re.search(r'(<div class="news-full">\n)(.*?)(</div>\n</main>)', text, flags=re.S)
    if not m:
        fail('news.html has no <div class="news-full"> closed just before </main>')
    articles = re.findall(r"<article\b.*?</article>\n", m.group(2), flags=re.S)
    if "".join(articles) != m.group(2):
        fail('news.html: <div class="news-full"> holds something besides <article> elements')
    chunks = [articles[i:i + PER_PAGE] for i in range(0, len(articles), PER_PAGE)] or [[]]
    names = ["news.html"] + ["news-page-%d.html" % n for n in range(2, len(chunks) + 1)]
    pages = {}
    for n, chunk in enumerate(chunks, 1):
        body = m.group(1) + "".join(chunk) + "</div>\n"
        if len(chunks) > 1:
            body += pager(names, n, "Newer releases", "Older releases") + "\n"
        page = text[:m.start()] + body + "</main>" + text[m.end():]
        if n > 1:
            page = page.replace("<title>News - Vermilion Editor</title>",
                                "<title>News, page %d - Vermilion Editor</title>" % n, 1)
            page = page.replace("<h1>News</h1>", "<h1>News, page %d</h1>" % n, 1)
            page = page.replace('"%snews.html"' % SITE_URL, '"%s%s"' % (SITE_URL, names[n - 1]))
            page = page.replace('<meta property="og:title" content="News">',
                                '<meta property="og:title" content="News, page %d">' % n, 1)
        pages[names[n - 1]] = page
    return pages


def commit_time(root, path):
    """Seconds since 1970 of the last commit that changed PATH, or None outside a git checkout."""
    try:
        result = subprocess.run(["git", "-C", root, "log", "-1", "--format=%ct", "--", path],
                                capture_output=True, text=True, check=False)
    except OSError:
        return None
    out = result.stdout.strip()
    return int(out) if result.returncode == 0 and out.isdigit() else None


def utc_stamp(seconds):
    return datetime.datetime.fromtimestamp(seconds, datetime.timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%SZ")


def sitemap(entries):
    """The sitemap of ENTRIES, (page name, seconds or None), the front page as the site's root."""
    lines = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">']
    for page, seconds in entries:
        loc = SITE_URL if page == "index.html" else SITE_URL + link(page, "index.html")
        lastmod = "" if seconds is None else "<lastmod>%s</lastmod>" % utc_stamp(seconds)
        lines.append("<url><loc>%s</loc>%s</url>" % (html.escape(loc), lastmod))
    lines.append("</urlset>")
    return "\n".join(lines) + "\n"


def main(argv):
    if len(argv) != 3:
        print("usage: site_docs.py REPO_ROOT SITE_DIR", file=sys.stderr)
        return 2
    root, site = argv[1], argv[2]
    try:
        with open(os.path.join(site, "index.html"), encoding="utf-8") as f:
            index = f.read()
    except OSError as e:
        fail("cannot read %s/index.html: %s" % (site, e))
    start = index.find('<main id="main"')
    end = index.find("</main>")
    if start < 0 or end < start:
        fail("index.html has no <main id=\"main\"> ... </main>")
    before = index[:start] + '<main id="main">'
    after = index[end:]
    before = before.replace(' aria-current="page"', "")

    pages = pages_of(root)
    guides = guides_of(root)
    for guide_pages in guides.values():
        pages += [(path, page, "guides/") for path, page in guide_pages]
    page_of_path = {path: page for path, page, _ in pages}
    # Each page's source in the repository and the earliest time the sitemap may give it.
    source_of = {page: path for path, page, _ in pages}
    floor_of = {}
    topic_title = {}
    out = {}
    for path, page, current in pages:
        with open(os.path.join(root, path), encoding="utf-8") as f:
            body, title = convert(f.read(), path, root, page_of_path, page)
        topic_title[page] = title
        out[page] = (body, title, current)

    # Every topic the manual's index lists is one of the pages, and every topic page links back;
    # a topic with a picture shows it after its first paragraph.
    figures = pictures_of(root)
    for page, (body, title, current) in out.items():
        if page in figures:
            body = re.sub(r"(</p>\n)", lambda m: m.group(1) + figures[page], body, count=1)
        if page.startswith("manual/") and page != "manual/index.html":
            crumbs = ('<p class="crumbs"><a href="./">Manual</a> &rsaquo; %s</p>\n'
                      % html.escape(title))
            back = '<p class="crumbs"><a href="./">Contents of the manual</a></p>\n'
            out[page] = (crumbs + body + back, title, current)
    for href in re.findall(r'href="([a-z0-9-]+\.html)', out["manual/index.html"][0]):
        if "manual/" + href not in out:
            fail("the manual's index lists %s, which has no topic file" % href)

    # The guides: a crumb line on each page back to its guide and to the list, then the list, each
    # guide by its first page's title and opening paragraph (outside the page's opening quote, and
    # without its links, which lead from another folder).
    listing = ['<h1 id="linux-guides">Linux Guides</h1>', "<p>%s</p>" % GUIDES_INTRO]
    for guide, guide_pages in guides.items():
        first = guide_pages[0][1]
        name = html.escape(out[first][1])
        opening = re.search(r"<p>.*?</p>", re.sub(r"<blockquote>.*?</blockquote>", "",
                                                  out[first][0], flags=re.S), flags=re.S)
        summary = re.sub(r"</?a\b[^>]*>", "", opening.group(0)) if opening else ""
        href = link(first, "guides/index.html")
        listing.append("\n".join(['<article class="post">',
                                  '<h2><a href="%s">%s</a></h2>' % (href, name), summary,
                                  '<p><a href="%s">Read the guide</a></p>' % href, "</article>"]))
        for path, page in guide_pages:
            body, title, current = out[page]
            crumbs = '<p class="crumbs"><a href="%s">Linux Guides</a> &rsaquo; ' % link(
                "guides/index.html", page)
            if page == first:
                crumbs += "%s</p>\n" % name
            else:
                crumbs += '<a href="./">%s</a> &rsaquo; %s</p>\n' % (name, html.escape(title))
            out[page] = (crumbs + body, title, current)
    if guides:
        out["guides/index.html"] = ("\n".join(listing) + "\n", "Linux Guides", "guides/")
        source_of["guides/index.html"] = "website/guides"

    # The blog: a page per post, signed, then the list of posts and the feed.
    entries = []
    items = []
    now = datetime.datetime.strptime(now_utc(), "%Y-%m-%dT%H:%MZ").replace(
        tzinfo=datetime.timezone.utc)
    posts = []
    for path, slug, day in posts_of(root):
        with open(os.path.join(root, path), encoding="utf-8") as f:
            byline, time, teaser, text = header_of(f.read(), path)
        if posted_at(day, time) <= now:
            posts.append((path, slug, day, time, byline, teaser, text))
    posts.sort(key=lambda p: (p[2], p[3], p[1]), reverse=True)
    newest = []
    for path, slug, day, time, byline, teaser, text in posts:
        page = "blog/%s.html" % slug
        body, title = convert(text, path, root, page_of_path, page)
        newest.append('<a href="%s"><strong>%s</strong><span>%s</span></a>'
                      % (page, html.escape(title, quote=False), teaser or long_date(day)))
        first = re.search(r"<p>.*?</p>", body, flags=re.S)
        summary = first.group(0) if first else ""
        signed = re.sub(r"(</h1>\n)", r'\1<p class="byline">By %s &middot; %s</p>\n'
                        % (byline, long_date(day)), body, count=1)
        crumbs = '<p class="crumbs"><a href="./">Blog</a> &rsaquo; %s</p>\n' % html.escape(title)
        out[page] = (crumbs + signed, title, "blog/")
        source_of[page] = path
        floor_of[page] = int(posted_at(day, time).timestamp())
        entries.append((slug, day, time, title, re.sub(r"</?p>", "", summary),
                        absolute(signed, page), byline))
        href = link(page, "blog/index.html")
        items.append("\n".join(['<article class="post">',
                                '<h2><a href="%s">%s</a></h2>' % (href, html.escape(title)),
                                '<p class="date">%s &middot; %s</p>' % (long_date(day), byline),
                                summary,
                                '<p><a href="%s">Read more</a></p>' % href,
                                "</article>"]))
    chunks = [items[i:i + PER_PAGE] for i in range(0, len(items), PER_PAGE)] or [[]]
    names = ["blog/index.html"] + ["blog/page-%d.html" % n for n in range(2, len(chunks) + 1)]
    for n, chunk in enumerate(chunks, 1):
        listing = ['<h1 id="blog">Blog%s</h1>' % ("" if n == 1 else ", page %d" % n),
                   "<p>%s</p>" % BLOG_INTRO]
        listing += chunk or ["<p>No posts yet.</p>"]
        if len(chunks) > 1:
            listing.append(pager([link(name, names[n - 1]) for name in names], n,
                                 "Newer posts", "Older posts"))
        title = "Blog" if n == 1 else "Blog, page %d" % n
        out[names[n - 1]] = ("\n".join(listing) + "\n", title, "blog/")
    news = news_pages(site)
    # The front page's list of the newest posts, between its two marks.
    front, found = re.subn(r"(<!-- newest posts -->\n).*?(<!-- /newest posts -->)",
                           lambda m: m.group(1) + "".join(n + "\n" for n in newest[:3])
                           + m.group(2), index, flags=re.S)
    if found != 1:
        fail("index.html has no <!-- newest posts --> ... <!-- /newest posts -->")

    # The addresses of before the move (2026-12-12) send their readers to the new ones.
    forwards = {}
    for page in out:
        if page == "manual/index.html":
            forwards["manual.html"] = page
        elif page.startswith("manual/"):
            forwards["manual-" + page[len("manual/"):]] = page
        elif page == "blog/index.html":
            forwards["blog.html"] = page
        elif page.startswith("blog/"):
            forwards["blog-" + page[len("blog/"):]] = page

    written = []
    with open(os.path.join(site, "index.html"), "w", encoding="utf-8") as f:
        f.write(front)
    for page, (body, title, current) in out.items():
        kind = "article" if (page.startswith("guides/") and page != "guides/index.html") or (
            page.startswith("blog/") and page not in names) else "website"
        head = framed(page_head(before, page, title, description_of(body), kind), page)
        mark = up_from(page) + current
        head = head.replace('<a href="%s">' % mark, '<a href="%s" aria-current="page">' % mark, 1)
        os.makedirs(os.path.dirname(os.path.join(site, page)), exist_ok=True)
        with open(os.path.join(site, page), "w", encoding="utf-8") as f:
            f.write(head + "\n" + body + framed(after, page))
        written.append(page)
    for page, text in news.items():
        with open(os.path.join(site, page), "w", encoding="utf-8") as f:
            f.write(text)
        written.append(page)
    for old, new in forwards.items():
        with open(os.path.join(site, old), "w", encoding="utf-8") as f:
            f.write(forward(new))
    with open(os.path.join(site, "feed.xml"), "w", encoding="utf-8") as f:
        f.write(feed(entries))

    # The menu of languages, and the three pages that are translated.
    if not os.environ.get("SITE_ENGLISH_ONLY"):
        written += site_languages.write_languages(root, site, SITE_URL)

    # The sitemap: every page but the forwarding ones and 404.html, the front page first; a post's time is never
    # before its own, a list of posts takes its newest post's, and the hand-written pages theirs in
    # website/.
    stamps = {}
    found = []
    for folder, _, files in os.walk(site):
        for name in files:
            if name.endswith(".html"):
                found.append(os.path.relpath(os.path.join(folder, name), site).replace(os.sep, "/"))
    for page in sorted(found):
        if page in forwards or page == "404.html":
            continue
        if page in news:
            path = "website/news.html"
        elif page.split("/")[0] in {l[0] for l in site_languages.LANGUAGES}:
            path = "website/translations/%s.po" % page.split("/")[0]
        else:
            path = source_of.get(page, "website/" + page)
        seconds = None if page in names else commit_time(root, path)
        if page in floor_of:
            seconds = max(seconds or 0, floor_of[page])
        stamps[page] = seconds
    posted = [stamps[p] for p in floor_of]
    for page in names:
        stamps[page] = max(posted) if posted else None
    order = sorted(stamps, key=lambda p: (p != "index.html", p))
    with open(os.path.join(site, "sitemap.xml"), "w", encoding="utf-8") as f:
        f.write(sitemap([(page, stamps[page]) for page in order]))
    print("site_docs: %d pages, %d forwarding pages, feed.xml and sitemap.xml written into %s"
          % (len(written), len(forwards), site))
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv))
