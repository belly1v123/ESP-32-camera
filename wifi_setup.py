"""Serve only the USB setup page on this computer. No credential endpoint."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import webbrowser


class SetupPage(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path not in ("/", "/wifi-setup.html"):
            self.send_error(404)
            return
        page = Path(__file__).with_name("wifi-setup.html").read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(page)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Referrer-Policy", "no-referrer")
        self.end_headers()
        self.wfile.write(page)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    with ThreadingHTTPServer(("127.0.0.1", 0), SetupPage) as server:
        url = f"http://127.0.0.1:{server.server_port}/"
        print(f"Open in Chrome or Edge: {url}\nPress Ctrl+C to stop setup.")
        webbrowser.open(url)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass

