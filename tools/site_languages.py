#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The website's languages: the menu of languages on every page, and the translated front page,
# Download and Features, made from the English pages and website/translations/LANGUAGE.po.
"""Usage: site_languages.py --template REPO_ROOT
       site_languages.py --check [--complete] REPO_ROOT

tools/site_docs.py uses the functions of this file, and this file runs it to get the English pages.
--template prints every text of the three pages as a .pot file. After a change of the pages:
  python3 tools/site_languages.py --template . > /tmp/website.pot
  msgmerge --update --no-wrap website/translations/de.po /tmp/website.pot
--check prints what is wrong in the translations (a tag, a {word} or a bracket that the English text
does not have) and what is missing, and exits 1 when something is wrong, or with --complete when
something is missing.

A text is the words of one paragraph, heading, list item, table cell, button or link that stands
alone, or an attribute that a reader sees or hears (ATTRIBUTES). In it, a tag with attributes is
written <1>...</1>, <2>...</2> in the order of the English text, so that no address is translated; a
translation may leave one out, and then has no link there. {version} is the newest version,
{percent} a number before a percent sign and {date} a date, written in the language's own way. What stands in <pre> is a command, and stays.
An element with data-only="en" is on the English pages only, one with data-only="translated" on the
translated ones only. A link to one of the three pages leads to the one of the same language, any
other to the English page. A picture that website/images/LANGUAGE/ holds under the same name takes
the English one's place.
"""
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

# The folder, the language for a browser, the language's own name for itself, the way it writes a
# date with the day, the month and the year, and its months.
LANGUAGES = [
    ("de", "de", "Deutsch", "{d}. {m} {y}",
     "Januar Februar März April Mai Juni Juli August September Oktober November Dezember"),
    ("es", "es", "Español", "{d} de {m} de {y}",
     "enero febrero marzo abril mayo junio julio agosto septiembre octubre noviembre diciembre"),
    ("fr", "fr", "Français", "{d} {m} {y}",
     "janvier février mars avril mai juin juillet août septembre octobre novembre décembre"),
    ("id", "id", "Bahasa Indonesia", "{d} {m} {y}",
     "Januari Februari Maret April Mei Juni Juli Agustus September Oktober November Desember"),
    ("pt-br", "pt-BR", "Português (Brasil)", "{d} de {m} de {y}",
     "janeiro fevereiro março abril maio junho julho agosto setembro outubro novembro dezembro"),
    ("ru", "ru", "Русский", "{d} {m} {y} г.",
     "января февраля марта апреля мая июня июля августа сентября октября ноября декабря"),
]
PAGES = ["index.html", "download.html", "features.html"]
MONTHS = ("January February March April May June July August September October November "
          "December").split()
DATE = re.compile(r"\b(\d{1,2}) (%s) (\d{4})\b" % "|".join(MONTHS))
INLINE = {"a", "abbr", "b", "br", "code", "em", "i", "kbd", "span", "strong", "wbr"}
SILENT = {"pre", "script", "style", "svg"}
ATTRIBUTES = ("alt", "aria-label", "data-label", "data-title", "data-caption", "data-names")
MARK = "<!-- languages -->"
# The words that site.js adds to a page, by their names in it.
SCRIPT_WORDS = {"copy": "Copy", "copied": "Copied", "command": "Command", "commands": "Commands",
                "close": "Click or press Escape to close."}
TAG = re.compile(r"(<!--.*?-->|<[^>]*>)", re.S)
# A text that is the same in every language: a file's name, a number, a sign.
SAME = re.compile(r"^(?:(?:[\W\d_]|&\w+;)*|\S+\.(?:gz|deb|asc|html)|SHA256SUMS)$")


def name_of(tag):
    """The name of the element that TAG opens or closes, "" for a comment."""
    m = re.match(r"</?([a-zA-Z][a-zA-Z0-9]*)", tag)
    return m.group(1).lower() if m else ""


def without(text, only):
    """TEXT without the elements that have data-only=ONLY, and without the attribute on others."""
    out, skipped, depth = [], None, 0
    for token in TAG.split(text):
        name = name_of(token) if token.startswith("<") else ""
        if skipped:
            if name == skipped:
                depth += -1 if token.startswith("</") else 1
                if depth == 0:
                    skipped = None
            continue
        if name and 'data-only="%s"' % only in token:
            skipped, depth = name, 1
            continue
        out.append(re.sub(r' data-only="[a-z]*"', "", token) if name else token)
    # A line that held nothing but the element is gone with it.
    return re.sub(r"\n[ \t]*\n(?=<)", "\n", "".join(out))


class Text:
    """One text of a page: its form in a .po file (ident) and its tags with attributes."""

    def __init__(self, raw, version):
        self.tags, open_tags, parts = [], [], []
        for token in TAG.split(" ".join(raw.split())):
            name = name_of(token) if token.startswith("<") else ""
            if token.startswith("</") and open_tags:
                number = open_tags.pop()
                parts.append("</%d>" % number if number else token)
            elif name and name not in ("br", "wbr"):
                if " " in token:
                    self.tags.append((token, name))
                    open_tags.append(len(self.tags))
                    parts.append("<%d>" % len(self.tags))
                else:
                    open_tags.append(0)
                    parts.append(token)
            else:
                parts.append(token)
        ident = "".join(parts)
        self.dates = [m.groups() for m in DATE.finditer(ident)]
        ident = DATE.sub("{date}", ident)
        self.percents = re.findall(r"\b(\d+)%", ident)
        ident = re.sub(r"\b\d+%", "{percent}%", ident)
        self.version = version
        if version:
            ident = re.sub(r"(?<![\w.-])%s(?![\w-]|\.\d)" % re.escape(version), "{version}", ident)
        self.ident = ident

    def said(self, translation, language):
        """The TRANSLATION with the page's own tags, version and dates in it."""
        def tag(m):
            opening, name = self.tags[int(m.group(2)) - 1]
            return "</%s>" % name if m.group(1) else opening
        text = re.sub(r"<(/?)(\d+)>", tag, translation).replace("{version}", self.version or "")
        dates, percents = list(self.dates), list(self.percents)
        text = re.sub(r"\{percent\}", lambda m: percents.pop(0), text)
        return re.sub(r"\{date\}", lambda m: date_in(dates.pop(0), language), text)


def date_in(date, language):
    day, month, year = date
    _, _, _, form, months = language
    return form.format(d=day, m=months.split()[MONTHS.index(month)], y=year)


def pieces(run):
    """The texts of RUN, words and inline elements between two other tags: (before, text, after)
    joined again they are RUN. Elements side by side with no words between them are texts each."""
    tokens = TAG.split(run)
    open_at, lone = [], set()
    for i, token in enumerate(tokens):
        name = name_of(token) if token.startswith("<") else ""
        if token.startswith("</"):
            if open_at:
                open_at.pop()
            else:
                lone.add(i)
        elif name and name not in ("br", "wbr"):
            open_at.append(i)
    # A tag without its other half here, as in a link that holds a picture and words, is not theirs.
    lone |= set(open_at)
    first, last = 0, len(tokens)
    while first < last and (first in lone or not tokens[first].strip()):
        first += 1
    while last > first and (last - 1 in lone or not tokens[last - 1].strip()):
        last -= 1
    m = re.match(r"^(\s*)(.*?)(\s*)$", "".join(tokens[first:last]), re.S)
    lead, body, tail = m.groups()
    lead, tail = "".join(tokens[:first]) + lead, tail + "".join(tokens[last:])
    if not body:
        return [(run, "", "")]
    tokens, depth, starts, words = TAG.split(body), 0, [], False
    at = 0
    for token in tokens:
        name = name_of(token) if token.startswith("<") else ""
        if not name:
            words = words or (depth == 0 and token.strip() and not token.startswith("<!--"))
        elif token.startswith("</"):
            depth -= 1
        elif name in ("br", "wbr"):
            words = True
        else:
            if depth == 0:
                starts.append(at)
            depth += 1
        at += len(token)
    if words or not starts:
        return [(lead, body, tail)]
    out = []
    for i, start in enumerate(starts):
        element = body[start:starts[i + 1]] if i + 1 < len(starts) else body[start:]
        opening = re.match(r"<[^>]*>", element).group(0)
        close = element.rfind("</")
        inner = pieces(element[len(opening):close])
        before = (lead + body[:start] if i == 0 else "") + opening
        after = element[close:] + (tail if i + 1 == len(starts) else "")
        first, last = inner[0], inner[-1]
        inner[0] = (before + first[0],) + first[1:]
        last = inner[-1]
        inner[-1] = (last[0], last[1], last[2] + after)
        out += inner
    return out


def walk(page, version, say):
    """PAGE with each of its texts replaced by SAY(Text), which gives None to leave it."""
    def one(raw, quoted=False):
        text = Text(raw, version)
        if SAME.match(re.sub(r"<[^>]*>|\{\w+\}", "", text.ident).strip()):
            return raw
        new = say(text)
        if new is None:
            return raw
        return new.replace('"', "&quot;") if quoted else new

    def attributes(tag):
        for name in ATTRIBUTES:
            tag = re.sub(r'(\s%s=")([^"]+)(")' % name,
                         lambda m: m.group(1) + one(m.group(2), True) + m.group(3), tag)
        if re.match(r'<meta (name="description"|property="og:(title|description)")', tag):
            tag = re.sub(r'(content=")([^"]+)(")',
                         lambda m: m.group(1) + one(m.group(2), True) + m.group(3), tag)
        return tag

    out, run, silent = [], [], None

    def flush():
        for before, text, after in pieces("".join(run)):
            out.append(before + (one(text) if text else "") + after)
        run.clear()

    for token in TAG.split(page):
        name = name_of(token) if token.startswith("<") else ""
        if silent:
            out.append(token)
            if token.startswith("</") and name == silent:
                silent = None
        elif token.startswith("<") and name not in INLINE:
            flush()
            out.append(attributes(token) if name else token)
            silent = name if name in SILENT and not token.startswith("</") else None
        else:
            run.append(attributes(token) if name else token)
    flush()
    return "".join(out)


def po_of(path):
    """The translations of the .po file PATH: {text: translation}, without the fuzzy ones."""
    entries, field, texts, fuzzy = {}, None, {}, False

    def done():
        if texts.get("msgid") and texts.get("msgstr") and not fuzzy:
            entries[texts["msgid"]] = texts["msgstr"]

    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            m = re.match(r'^(msgid|msgstr)\s+(".*")$', line)
            if line.startswith("#,") or (m and m.group(1) == "msgid"):
                if field == "msgstr":
                    done()
                    texts, field, fuzzy = {}, None, False
            if line.startswith("#,") and "fuzzy" in line:
                fuzzy = True
            if m:
                field = m.group(1)
                texts[field] = json.loads(m.group(2))
            elif line.startswith('"') and field:
                texts[field] += json.loads(line)
    done()
    return entries


def address(folder, page):
    """The page's path from the site's root as a link gives it: "de/", "de/download.html"."""
    path = (folder + "/" if folder else "") + page
    return path[:-len("index.html")] if path.endswith("index.html") else path


def menu(page, folder, up):
    """The menu of languages of PAGE in the language FOLDER ("" is English), UP leading from it to
    the site's root. A page that is not translated leads to the front page of the language."""
    here = [l for l in LANGUAGES if l[0] == folder]
    now = here[0] if here else ("", "en", "English")
    items = []
    for other in [("", "en", "English")] + LANGUAGES:
        to = page if page in PAGES else (page if not other[0] else "index.html")
        items.append('<li><a href="%s" lang="%s" hreflang="%s"%s>%s</a></li>' % (
            (up + address(other[0], to)) or "./", other[1], other[1],
            ' aria-current="true"' if other[0] == folder else "", other[2]))
    return ('<details class="tongues"><summary aria-label="Language: %s"><span class="globe" '
            'aria-hidden="true"></span><span class="tongue">%s</span></summary>\n<ul>\n%s\n</ul>'
            "</details>" % (now[2], now[2], "\n".join(items)))


def alternates(page, site_url):
    """The lines of PAGE's head that name the same page in each language."""
    lines = ['<link rel="alternate" hreflang="en" href="%s">' % (site_url + address("", page))]
    lines += ['<link rel="alternate" hreflang="%s" href="%s">' % (l[1], site_url + address(l[0], page))
              for l in LANGUAGES]
    lines.append('<link rel="alternate" hreflang="x-default" href="%s">' % (
        site_url + address("", page)))
    return "\n".join(lines)


def png_size(path):
    with open(path, "rb") as f:
        head = f.read(24)
    return int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big")


def translated(page, text, language, entries, site, version, site_url):
    """The English page PAGE, TEXT, in LANGUAGE, with the translations ENTRIES."""
    folder, tag = language[0], language[1]
    text = without(text, "en")

    def say(piece):
        words = entries.get(piece.ident)
        return piece.said(words, language) if words else None
    text = walk(text, version, say)

    def lead(m):
        name, to = m.group(1), m.group(2)
        path, _, anchor = to.partition("#")
        if name == "href" and path in PAGES:
            to = address("", path) or "./"
            return '%s="%s"' % (name, to + ("#" + anchor if anchor else ""))
        own = to.replace("images/", "images/%s/" % folder, 1)
        if to.startswith("images/") and os.path.exists(os.path.join(site, own)):
            to = own
        return '%s="../%s"' % (name, to)
    text = re.sub(r'\b(href|src)="(?![a-z][a-z0-9+.-]*:|/|#|\.\./)([^"]+)"', lead, text)

    def sized(m):
        path = re.search(r'src="\.\./(images/%s/[^"]*\.png)"' % folder, m.group(0))
        if not path:
            return m.group(0)
        width, height = png_size(os.path.join(site, path.group(1)))
        return re.sub(r'width="\d+" height="\d+"', 'width="%d" height="%d"' % (width, height),
                      m.group(0))
    text = re.sub(r"<img\b[^>]*>", sized, text)
    text = re.sub(r'<html lang="en"', '<html lang="%s"' % tag, text, count=1)
    here = site_url + address(folder, page)
    text = re.sub(r'(<link rel="canonical" href=")[^"]*(">)', r"\g<1>%s\g<2>" % here, text)
    text = re.sub(r'(<meta property="og:url" content=")[^"]*(">)', r"\g<1>%s\g<2>" % here, text)
    words = {key: entries[said] for key, said in SCRIPT_WORDS.items() if said in entries}
    return text.replace("<body>", '<body data-words="%s">' % html.escape(
        json.dumps(words, ensure_ascii=False), quote=True), 1)


def version_of(site):
    with open(os.path.join(site, "download.html"), encoding="utf-8") as f:
        m = re.search(r'data-release="v([^"]+)"', f.read())
    return m.group(1) if m else None


def catalogues(root):
    """The translations that the repository holds: {folder: {text: translation}}."""
    folder = os.path.join(root, "website", "translations")
    return {l[0]: po_of(os.path.join(folder, l[0] + ".po")) for l in LANGUAGES
            if os.path.exists(os.path.join(folder, l[0] + ".po"))}


def write_languages(root, site, site_url):
    """Gives every page of SITE its menu of languages, and writes the translated pages. Returns
    their names. Without any translation the menu is left out."""
    held = catalogues(root)
    known = [l for l in LANGUAGES if l[0] in held]
    LANGUAGES[:] = known
    version, written = version_of(site), []
    pages = [os.path.relpath(os.path.join(d, n), site).replace(os.sep, "/")
             for d, _, names in os.walk(site) for n in names if n.endswith(".html")]
    for page in sorted(pages):
        path = os.path.join(site, page)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        if MARK not in text:
            continue
        up = "/" if page == "404.html" else "../" * page.count("/")
        if known and page in PAGES:
            text = re.sub(r'(<link rel="canonical"[^>]*>)',
                          lambda m: m.group(1) + "\n" + alternates(page, site_url), text, count=1)
            for language in known:
                words = translated(page, text.replace(MARK, "<!---->"), language,
                                   held[language[0]], site, version, site_url)
                words = words.replace("<!---->", menu(page, language[0], "../"))
                name = "%s/%s" % (language[0], page)
                os.makedirs(os.path.join(site, language[0]), exist_ok=True)
                with open(os.path.join(site, name), "w", encoding="utf-8") as f:
                    f.write(words)
                written.append(name)
        text = without(text, "translated").replace(
            MARK, menu(page, "", up) if known else "")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
    return written


def texts_of(root):
    """The texts of the three pages: {text: [page]}, in their order."""
    with tempfile.TemporaryDirectory() as folder:
        site = os.path.join(folder, "site")
        shutil.copytree(os.path.join(root, "website"), site,
                        ignore=shutil.ignore_patterns("blog", "guides", "translations"))
        build = subprocess.run([sys.executable, os.path.join(root, "tools", "site_docs.py"), root,
                                site], env=dict(os.environ, SITE_ENGLISH_ONLY="1"),
                               stdout=subprocess.PIPE, universal_newlines=True)
        if build.returncode:
            sys.exit(build.returncode)
        version, found = version_of(site), {}

        def keep(page):
            def say(piece):
                pages = found.setdefault(piece.ident, [])
                if page not in pages:
                    pages.append(page)
            return say
        for page in PAGES:
            with open(os.path.join(site, page), encoding="utf-8") as f:
                walk(without(f.read(), "en"), version, keep(page))
    for words in SCRIPT_WORDS.values():
        found.setdefault(words, []).append("site.js")
    return found


def wrong_in(text, words):
    """What the translation WORDS has that its TEXT does not, or None."""
    marks = re.compile(r"</?[a-z0-9]+>|\{\w*\}")
    of_text = marks.findall(text)
    open_tags = []
    for mark in marks.findall(words):
        if mark not in of_text:
            return "%s is not in the English text" % mark
        if mark.startswith("</"):
            if not open_tags or open_tags.pop() != mark[2:]:
                return "%s closes nothing" % mark
        elif mark.startswith("<") and mark not in ("<br>", "<wbr>"):
            open_tags.append(mark[1:])
    if open_tags:
        return "<%s> is not closed" % open_tags[-1]
    for mark in ("{version}", "{percent}", "{date}"):
        if words.count(mark) != text.count(mark):
            return "%s is %d times in the English text" % (mark, text.count(mark))
    rest = marks.sub("", words)
    return "a lone < or >" if "<" in rest or ">" in rest else None


def main(argv):
    options = [a for a in argv[1:] if a.startswith("--")]
    paths = [a for a in argv[1:] if not a.startswith("--")]
    if len(paths) != 1 or options not in (["--template"], ["--check"], ["--check", "--complete"]):
        print("usage: site_languages.py --template REPO_ROOT | --check [--complete] REPO_ROOT",
              file=sys.stderr)
        return 2
    texts = texts_of(paths[0])
    if options == ["--template"]:
        print("# SPDX-License-Identifier: GPL-3.0-or-later\n"
              "# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)\n"
              'msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n'
              '"Content-Transfer-Encoding: 8bit\\n"\n')
        for text, pages in texts.items():
            print("#: %s\nmsgid %s\nmsgstr \"\"\n" % (" ".join(pages),
                                                       json.dumps(text, ensure_ascii=False)))
        return 0
    wrong = missing = 0
    held = catalogues(paths[0])
    for language in LANGUAGES:
        entries = held.get(language[0], {})
        for text in texts:
            if text not in entries:
                missing += 1
                if "--complete" in options:
                    print("%s: not translated: %s" % (language[0], text))
            elif wrong_in(text, entries[text]):
                wrong += 1
                print("%s: %s: %s" % (language[0], wrong_in(text, entries[text]), text))
    print("site_languages: %d texts in %d languages, %d wrong, %d missing"
          % (len(texts), len(LANGUAGES), wrong, missing))
    return 1 if wrong or (missing and "--complete" in options) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
