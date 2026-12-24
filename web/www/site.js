"use strict";
// The line at the top of every page.
(() => {
  const PAGES = [["index.html", "Guide"], ["online.html", "Online"], ["install.html", "Install"], ["manual.html", "Manual"], ["credits.html", "Credits"]];
  const stem = (name) => name.replace(/\.html$/, "");   // (some hosts drop the .html)
  const here = stem(location.pathname.split("/").pop() || "index");
  const bar = document.getElementById("bar");
  if (bar) bar.innerHTML = `<a class="logo" href="index.html">Folly</a><nav aria-label="Pages">` +
    PAGES.map(([href, label]) => `<a href="${href}"${stem(href) === here ? ' aria-current="page"' : ""}>${label}</a>`).join("") + `</nav><span class="aside">Beta 2</span>`;

  // A phone set to larger text makes every word wider inside an app, whatever the page asks for. Reading text may grow; a label in a drawing, a name in a
  // column and this line have a place to fit in, so they keep their size: --k is what undoes it. (664.7 is how wide RESONATOR is in 100 px Mansalva.)
  document.fonts.load("100px Mansalva").then((loaded) => {
    if (!loaded.length) return;
    const ruler = document.body.appendChild(document.createElement("span"));
    ruler.style.cssText = "position:absolute;visibility:hidden;white-space:nowrap;font:400 100px Mansalva;letter-spacing:0";
    ruler.textContent = "RESONATOR";
    const larger = ruler.getBoundingClientRect().width / 664.7;
    ruler.remove();
    if (larger < 1.03) return;
    document.documentElement.style.setProperty("--k", 1 / larger);
    for (const t of document.querySelectorAll(".guide svg text")) t.style.fontSize = parseFloat(t.getAttribute("font-size")) / larger + "px";
  }).catch(() => {});
})();
