#!/usr/bin/env python3
"""Serves the website (web/www) on http://localhost:8765.   python3 web/serve.py [port]"""
import functools, http.server, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm", ".js": "text/javascript", ".json": "application/json", ".woff": "font/woff"}

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def log_message(self, *a):
        pass


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    # the start page, the manual and the credits are made, not kept in git; if a chapter names something that is gone, say so and serve the rest
    subprocess.run([sys.executable, os.path.join(HERE, "tools", "make_manual_page.py")])
    subprocess.run(["node", os.path.join(HERE, "tools", "make_start_page.mjs")])
    print("Folly's website: http://localhost:%d" % port)
    http.server.ThreadingHTTPServer(("127.0.0.1", port), functools.partial(Handler, directory=os.path.join(HERE, "www"))).serve_forever()
