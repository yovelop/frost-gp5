"""Serve web/ for the local editor: python tools/serve_web.py [port] [--no-open].

localhost is a secure context, so the page's Web MIDI and audio work there; opening
index.html as a file does not provide a supported connection (see web/README.md).
The server binds to 127.0.0.1 only and sends no-cache headers so the editor always
runs the source in the tree (the ?v= queries keep the entry points aligned anyway)."""
import argparse, functools, http.server, mimetypes, socketserver, sys, webbrowser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WEB = ROOT / 'web'

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('port', nargs='?', type=int, default=8000)
p.add_argument('--no-open', action='store_true', help='do not open a browser')
a = p.parse_args()

mimetypes.add_type('text/javascript', '.mjs')     # the site's modules; some systems map .mjs to octet-stream
mimetypes.add_type('image/webp', '.webp')

class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      '.mjs': 'text/javascript', '.webp': 'image/webp'}
    def end_headers(self):
        self.send_header('Cache-Control', 'no-store')   # the editor iterates; never serve a stale module
        super().end_headers()
    def log_message(self, fmt, *args):                  # one line per request, no timestamps
        sys.stderr.write('%s %s\n' % (self.address_string(), fmt % args))

socketserver.ThreadingTCPServer.allow_reuse_address = True
handler = functools.partial(Handler, directory=str(WEB))
with socketserver.ThreadingTCPServer(('127.0.0.1', a.port), handler) as httpd:
    url = 'http://localhost:%d/' % a.port
    print('serving %s at %s (Ctrl+C to stop)' % (WEB, url))
    if not a.no_open:
        webbrowser.open(url)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print('\nstopped')