# A website in the manner of 2005

As of today, Vermilion Editor has a home of its own at www.vermilioneditor.org, where the download, the screenshots, the release news, the manual and the roadmap now sit together on one site instead of across a repository's pages.

## Why it looks like this

The editor follows the classic look of Windows 2000, with grey panels, raised buttons and a menu bar that names every shortcut, so its website follows the open-source project pages of the same years: a coloured header, a strip of plain links, a status box with the version and the test count, and a download table that lists every file with its size. We sketched several looks first, a modern product page and a glossy one among them, and Adam picked this one.

## What it leaves out

The site loads nothing from any other server: no web fonts, no visitor counter, no badges drawn by outside services. The editor sends no telemetry, and its website keeps the same rule, so a visit reaches GitHub, which hosts the pages, and nobody else. One small script adds Copy buttons to the commands and a viewer for the screenshots, and every page works without it.

## Pages that cannot drift

The manual, the roadmap, the changelog and the contributing guide are not copies: each is converted from the Markdown file that the repository keeps, at the moment the site is published, so a change to a document reaches the site with the next release, and the manual here is the one the editor itself opens with F1. The download table works the same way: the sizes of the release's files, and the size of the program inside the `.tar.gz`, are read from the published release itself. The release script publishes the site as its last step and then checks that the live Download page shows the new version.

## The blog

News stays the short list of releases, while this blog tells the longer stories: the bugs worth explaining, how we found them and what we changed, and the larger steps along the way. The Atom feed brings each new post to a feed reader.
