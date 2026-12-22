"use strict";
// The line at the top of every page.
(() => {
  const PAGES = [["index.html", "Guide"], ["online.html", "Online"], ["install.html", "Install"], ["manual.html", "Manual"], ["credits.html", "Credits"]];
  const stem = (name) => name.replace(/\.(html|php)$/, "");   // (some hosts drop the .html, and the PHP version of the site has .php)
  const here = stem(location.pathname.split("/").pop() || "index");
  const bar = document.getElementById("bar");
  if (bar) bar.innerHTML = `<a class="logo" href="index.html">Folly</a><nav aria-label="Pages">` +
    PAGES.map(([href, label]) => `<a href="${href}"${stem(href) === here ? ' aria-current="page"' : ""}>${label}</a>`).join("") + `</nav><span class="aside">Beta 2</span>`;
})();
