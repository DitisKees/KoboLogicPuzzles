"""Loopback-only TLS fixture for the KOReader transport integration tests."""
import argparse
import http.server
import ssl

parser = argparse.ArgumentParser()
parser.add_argument("cert")
parser.add_argument("key")
parser.add_argument("--port", type=int, default=9443)
args = parser.parse_args()


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass  # Never log authorization headers or request data.

    def do_GET(self):
        if self.path != "/api/v2/progress":
            self.send_error(404)
            return
        if self.headers.get("Authorization") != "Bearer " + "a" * 64:
            self.send_error(401)
            return
        body = b'{"boards":[]}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.minimum_version = ssl.TLSVersion.TLSv1_2
context.load_cert_chain(args.cert, args.key)
server.socket = context.wrap_socket(server.socket, server_side=True)
server.serve_forever()
