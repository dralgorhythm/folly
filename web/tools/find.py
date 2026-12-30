#!/usr/bin/env python3
"""Tells search engines and link previews about a copy of the site: each page's one address and its preview card, from its own title and description, and sitemap.xml.

    python3 web/tools/find.py DIR      DIR: a copy of web/www, never web/www itself (tools/make_site_zip.sh)
    python3 web/tools/find.py --self-test"""
import glob, os, re, sys, tempfile

SITE = "https://fouronthefjord.org/folly/"   # robots.txt at the domain's root, in another repository, names the sitemap here
IMAGE, WIDTH, HEIGHT = "img/folly.png", 960, 540
SHOWN = "Folly's name in stone letters by a moonlit pond, under an arch of lit stones, one for each World"
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))


def tags(text, name):
    """What goes before </head>. A page needs a title and a description of its own, short enough to be shown whole."""
    title, about = re.search(r"<title>([^<]+)</title>", text), re.search(r'<meta name="description" content="([^"]+)">', text)
    if not title or not about or len(title[1]) > 60 or len(about[1]) > 160:
        sys.exit(f"FAILED: {name} needs a <title> of up to 60 characters and a description of up to 160")
    address = SITE + ("" if name == "index.html" else name)
    card = {"og:type": "website", "og:site_name": "Folly", "og:url": address, "og:title": title[1], "og:description": about[1],
            "og:image": SITE + IMAGE, "og:image:width": WIDTH, "og:image:height": HEIGHT, "og:image:alt": SHOWN}
    return address, f'<link rel="canonical" href="{address}">\n' + "".join(f'<meta property="{k}" content="{v}">\n' for k, v in card.items()) + '<meta name="twitter:card" content="summary_large_image">\n'


def tell(folder):
    addresses = []
    for path in sorted(glob.glob(os.path.join(glob.escape(folder), "*.html"))):
        with open(path, encoding="utf-8") as f:
            text = f.read()
        address, more = tags(text, os.path.basename(path))
        addresses.append(address)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text.replace("</head>", more + "</head>", 1))
    with open(os.path.join(folder, "sitemap.xml"), "w", encoding="utf-8") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
                + "".join(f"<url><loc>{a}</loc></url>\n" for a in sorted(addresses)) + "</urlset>\n")
    return addresses


def self_test():
    real = {"index.html": "web/guide/page.html", "online.html": "web/www/online.html", "install.html": "web/www/install.html"}
    with tempfile.TemporaryDirectory() as d:
        for name, source in real.items():
            with open(f"{ROOT}/{source}", encoding="utf-8") as f, open(f"{d}/{name}", "w", encoding="utf-8") as to:
                to.write(f.read())
        tell(d)
        text = {n: open(f"{d}/{n}", encoding="utf-8").read() for n in (*real, "sitemap.xml")}
    good = all(text[n].count(f'<link rel="canonical" href="{SITE}{"" if n == "index.html" else n}">') == 1 for n in real)
    good = good and text["sitemap.xml"].count("<loc>") == 3 and "index.html" not in text["sitemap.xml"] and os.path.exists(f"{ROOT}/web/www/{IMAGE}")
    print("find self-test:", "ok" if good else "FAILED")
    return not good


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    print(f"{len(tell(sys.argv[1]))} pages in sitemap.xml")
