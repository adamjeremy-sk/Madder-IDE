// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Vermilion Editor's website: the switches for the dark palette and the classic look, the menus and
// looks of the picture on the front page, a Copy button on each command box, and a viewer that opens
// a screenshot over the page. Every page works without this file, in the light look.
(function () {
  "use strict";
  const root = document.documentElement;
  // The words that this file adds to a page: a translated page has its own in data-words on <body>.
  const words = Object.assign(
    { copy: "Copy", copied: "Copied", command: "Command", commands: "Commands",
      close: "Click or press Escape to close." },
    JSON.parse(document.body.dataset.words || "{}"));

  // The look of the page: the classes "gtk" and "dark" on <html>, kept in localStorage, which a
  // private window may refuse: the choice then lasts for the page only. A short script in each
  // page's head puts them on before it is drawn. Other open pages follow at once.
  const shown = [];
  function showLook() {
    shown.forEach(function (show) { show(root.classList.contains("dark"), root.classList.contains("gtk")); });
  }
  function setLook(dark, gtk) {
    root.classList.toggle("dark", dark);
    root.classList.toggle("gtk", gtk);
    try {
      localStorage.setItem("vermilion-theme", dark ? "dark" : "light");
      localStorage.setItem("vermilion-look", gtk ? "gtk" : "classic");
    } catch (e) {
      // Nothing to do: the page keeps the look until it is left.
    }
    showLook();
  }
  // The menu of languages closes at a click beside it and at Escape, as a menu does.
  const tongues = document.querySelector(".tongues");
  if (tongues) {
    document.addEventListener("click", function (event) {
      if (!tongues.contains(event.target)) { tongues.open = false; }
    });
    tongues.addEventListener("keydown", function (event) {
      if (event.key === "Escape" && tongues.open) {
        tongues.open = false;
        tongues.querySelector("summary").focus();
      }
    });
  }

  window.addEventListener("storage", function (event) {
    if (event.key === "vermilion-theme") {
      root.classList.toggle("dark", event.newValue === "dark");
    } else if (event.key === "vermilion-look") {
      root.classList.toggle("gtk", event.newValue !== "classic");
    }
    showLook();
  });

  // The two switches of the header.
  document.querySelectorAll(".mode").forEach(function (mode) {
    const isDark = mode.dataset.mode === "dark";
    mode.addEventListener("click", function () {
      const dark = root.classList.contains("dark");
      const gtk = root.classList.contains("gtk");
      setLook(isDark ? !dark : dark, isDark ? gtk : !gtk);
    });
    shown.push(function (dark, gtk) {
      mode.setAttribute("aria-checked", String(isDark ? dark : !gtk));
    });
    mode.parentElement.hidden = false;
  });

  // The front page's picture: a button for each look, which is the page's too, and one for each
  // menu; a click on a menu's name in the picture does the same. A second click closes the menu.
  document.querySelectorAll("[data-look]").forEach(function (button) {
    const wantsDark = button.dataset.look.indexOf("dark") >= 0;
    const wantsGtk = button.dataset.look.indexOf("gtk") >= 0;
    button.addEventListener("click", function () { setLook(wantsDark, wantsGtk); });
    shown.push(function (dark, gtk) {
      button.setAttribute("aria-pressed", String(dark === wantsDark && gtk === wantsGtk));
    });
    button.closest(".choices").hidden = false;
  });
  showLook();

  const screen = document.querySelector(".screen");
  if (screen) {
    const film = screen.querySelector(".film");
    const row = document.querySelector('[data-choose="menu"]');
    // Where each menu's name stands in the picture, from the left, and how wide it is, in percent.
    const places = JSON.parse(screen.dataset.places || "[[0.4,4.6],[5,5],[10,7.4],[17.4,5.8],[23.2,5.6],[28.8,5.4]]");
    let open = 5; // Tools, the fifth: the picture as it comes
    const buttons = [];
    const show = function (n) {
      open = open === n ? 0 : n;
      film.style.setProperty("--frame", String(open));
      buttons.forEach(function (button, i) { button.setAttribute("aria-pressed", String(i + 1 === open)); });
    };
    screen.dataset.names.split(", ").forEach(function (name, i) {
      const button = document.createElement("button");
      button.type = "button";
      button.textContent = name;
      button.setAttribute("aria-pressed", String(i + 1 === open));
      button.addEventListener("click", function () { show(i + 1); });
      buttons.push(button);
      row.lastElementChild.appendChild(button);
      const spot = document.createElement("button");
      spot.type = "button";
      spot.tabIndex = -1;
      spot.setAttribute("aria-hidden", "true");
      spot.style.left = places[i][0] + "%";
      spot.style.width = places[i][1] + "%";
      spot.addEventListener("click", function () { show(i + 1); });
      screen.appendChild(spot);
    });
    row.hidden = false;
  }

  // Copy buttons: one for each command box (<div class="cmd"><pre>...</pre></div>).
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
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = words.copy;
    button.addEventListener("click", function () {
      copyText(pre.textContent.replace(/\n+$/, "") + "\n", function () {
        button.textContent = words.copied;
        setTimeout(function () { button.textContent = words.copy; }, 2000);
      });
    });
    const bar = document.createElement("div");
    bar.className = "cmdbar";
    const label = document.createElement("span");
    label.textContent = box.dataset.title ||
      (pre.textContent.trim().indexOf("\n") >= 0 ? words.commands : words.command);
    bar.appendChild(label);
    bar.appendChild(button);
    box.insertBefore(bar, pre);
  });

  // The screenshot viewer: a link with class "view" opens its picture over the page; a click or
  // Escape closes it. Without the script the link opens the picture itself.
  let viewer = null;
  let opener = null;
  function close() {
    if (viewer) {
      viewer.remove();
      viewer = null;
      document.removeEventListener("keydown", onKey);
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
      viewer.tabIndex = -1;
      const img = document.createElement("img");
      // A link with data-dark, data-gtk and data-gtk-dark has the same picture in the other looks.
      const dark = root.classList.contains("dark");
      const gtk = root.classList.contains("gtk");
      const twin = gtk ? (dark ? link.dataset.gtkDark : link.dataset.gtk) : dark && link.dataset.dark;
      img.src = twin || link.getAttribute("href");
      const inner = link.querySelector("img");
      img.alt = inner ? inner.alt : "";
      viewer.setAttribute("aria-label", img.alt);
      const caption = document.createElement("p");
      caption.textContent = (link.dataset.caption || "") + " " + words.close;
      viewer.appendChild(img);
      viewer.appendChild(caption);
      viewer.addEventListener("click", close);
      document.body.appendChild(viewer);
      document.addEventListener("keydown", onKey);
      viewer.focus();
    });
  });
})();
