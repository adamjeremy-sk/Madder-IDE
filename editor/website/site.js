// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Vermilion Editor's website: the dark mode switch, a Copy button on each command box, a viewer
// that opens a screenshot over the page, and the Menu button on a phone. Every page works without
// this file, in its light palette.
(function () {
  "use strict";

  // The dark mode switch at the top right of the header. A short script in each page's <head> puts
  // the class "dark" on <html> before the page is drawn when this browser chose it; the switch
  // changes the class and keeps the choice in localStorage ("vermilion-theme"), which a private
  // window may refuse: the choice then lasts for the page only. Other open pages follow at once.
  const root = document.documentElement;
  const header = document.querySelector(".top");
  if (header) {
    const mode = document.createElement("button");
    mode.type = "button";
    mode.className = "mode";
    mode.setAttribute("role", "switch");
    const name = document.createElement("span");
    name.textContent = "Dark";
    const wide = document.createElement("span");
    wide.className = "wide";
    wide.textContent = " mode";
    name.appendChild(wide);
    // The switch itself: a square knob in a track, at the left when off and the right when on.
    const track = document.createElement("span");
    track.className = "track";
    track.setAttribute("aria-hidden", "true");
    const knob = document.createElement("span");
    knob.className = "knob";
    track.appendChild(knob);
    mode.appendChild(name);
    mode.appendChild(track);
    const show = function () {
      mode.setAttribute("aria-checked", root.classList.contains("dark") ? "true" : "false");
    };
    mode.addEventListener("click", function () {
      const dark = root.classList.toggle("dark");
      try {
        localStorage.setItem("vermilion-theme", dark ? "dark" : "light");
      } catch (e) {
        // Nothing to do: the page keeps the palette until it is left.
      }
      show();
    });
    window.addEventListener("storage", function (event) {
      if (event.key === "vermilion-theme") {
        root.classList.toggle("dark", event.newValue === "dark");
        show();
      }
    });
    show();
    header.appendChild(mode);
  }

  // Copy buttons: one per command box (<div class="cmd"><pre>...</pre></div>).
  function copyText(text, done) {
    if (navigator.clipboard && window.isSecureContext) {
      navigator.clipboard.writeText(text).then(done, function () {});
      return;
    }
    const area = document.createElement("textarea");
    area.value = text;
    area.setAttribute("readonly", "");
    area.style.position = "absolute";
    area.style.left = "-9999px";
    document.body.appendChild(area);
    area.select();
    try {
      if (document.execCommand("copy")) {
        done();
      }
    } catch (e) {
      // Nothing to do: the text can still be selected by hand.
    }
    document.body.removeChild(area);
  }

  document.querySelectorAll(".cmd").forEach(function (box) {
    const pre = box.querySelector("pre");
    if (!pre) {
      return;
    }
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = "Copy";
    button.setAttribute("aria-label", "Copy these commands");
    button.addEventListener("click", function () {
      copyText(pre.textContent.replace(/\n+$/, "") + "\n", function () {
        button.textContent = "Copied";
        setTimeout(function () {
          button.textContent = "Copy";
        }, 2000);
      });
    });
    const bar = document.createElement("div");
    bar.className = "cmdbar";
    const label = document.createElement("span");
    label.textContent = pre.textContent.trim().indexOf("\n") >= 0 ? "Commands" : "Command";
    bar.appendChild(label);
    bar.appendChild(button);
    box.insertBefore(bar, pre);
  });

  // The screenshot viewer: a link with class "view" opens its picture over the page; a click or
  // Escape closes it. Without the script the link opens the picture itself.
  let viewer = null;
  let opener = null;

  function close() {
    if (!viewer) {
      return;
    }
    viewer.remove();
    viewer = null;
    document.removeEventListener("keydown", onKey);
    if (opener) {
      opener.focus();
    }
  }

  function onKey(event) {
    if (event.key === "Escape") {
      close();
    }
  }

  document.querySelectorAll("a.view").forEach(function (link) {
    link.addEventListener("click", function (event) {
      if (event.ctrlKey || event.metaKey || event.shiftKey || event.button !== 0) {
        return;
      }
      event.preventDefault();
      opener = link;
      viewer = document.createElement("div");
      viewer.className = "viewer";
      viewer.setAttribute("role", "dialog");
      viewer.setAttribute("aria-modal", "true");
      viewer.setAttribute("aria-label", "Screenshot");
      viewer.tabIndex = -1;
      const img = document.createElement("img");
      // A link with data-dark has a second picture, taken in the dark palette.
      const dark = root.classList.contains("dark") && link.dataset.dark;
      img.src = dark || link.getAttribute("href");
      const inner = link.querySelector("img");
      img.alt = inner ? inner.alt : "";
      const caption = document.createElement("p");
      caption.textContent = (link.dataset.caption || "") + " Click or press Escape to close.";
      viewer.appendChild(img);
      viewer.appendChild(caption);
      viewer.addEventListener("click", close);
      document.body.appendChild(viewer);
      document.addEventListener("keydown", onKey);
      viewer.focus();
    });
  });

  // The Menu button: on a phone the links fold behind a bar that names the current page. The
  // stylesheet shows the bar on narrow screens only; without the script the links stay open.
  const strip = document.querySelector(".strip");
  const links = strip ? strip.querySelector("ul") : null;
  if (links) {
    links.id = "site-links";
    const current = links.querySelector('a[aria-current="page"]');
    const bar = document.createElement("div");
    bar.className = "menubar";
    const here = document.createElement("span");
    here.className = "here";
    here.textContent = current ? current.textContent : "";
    const menu = document.createElement("button");
    menu.type = "button";
    menu.className = "menu";
    menu.textContent = "Menu ▾";
    menu.setAttribute("aria-controls", "site-links");
    menu.setAttribute("aria-expanded", "false");
    menu.addEventListener("click", function () {
      const open = strip.classList.toggle("open");
      menu.setAttribute("aria-expanded", open ? "true" : "false");
      menu.textContent = open ? "Menu ▴" : "Menu ▾";
    });
    bar.appendChild(here);
    bar.appendChild(menu);
    strip.insertBefore(bar, links);
    strip.classList.add("foldable");
  }
})();
