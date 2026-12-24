"""Run the actual A4 FTP client on loopback with a small scripted FTP server."""
from pathlib import Path
import socket
import socketserver
import subprocess
import tempfile
import threading
import unittest

HERE = Path(__file__).resolve().parent
PAYLOAD = b"book bytes " * 1200
class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        listener = None
        authenticated = False
        path = "/"
        def send(s):
            self.wfile.write((s + "\r\n").encode())
        def passive():
            nonlocal listener
            if listener:
                listener.close()
            listener = socket.socket()
            listener.bind(("127.0.0.1", 0))
            listener.listen(1)
            listener.settimeout(4)
            return listener.getsockname()[1]
        try:
            send("220-scripted server")
            send("220 Ready")
            while raw := self.rfile.readline():
                command, _, arg = raw.decode().strip("\r\n").partition(" ")
                if command == "USER":
                    send("331 Password required")
                elif command == "PASS":
                    authenticated = arg == "test-pass"
                    send("230 Logged in" if authenticated else "530 Bad password")
                    if not authenticated:
                        break
                elif not authenticated:
                    send("530 Login required")
                elif command == "TYPE":
                    send("200 Binary")
                elif command == "PWD":
                    send(f'257 "{path}"')
                elif command == "CWD" and arg == "Series":
                    path = "/Series"
                    send("250 Changed")
                elif command == "CDUP":
                    path = "/"
                    send("200 Parent")
                elif command == "EPSV":
                    if self.server.fallback:
                        send("502 EPSV unsupported")
                    else:
                        send(f"229 Entering Extended Passive Mode (|||{passive()}|)")
                elif command == "PASV":
                    p = passive()
                    # Deliberately advertise a different IP; the client must
                    # connect only to the actual control peer.
                    send(f"227 Entering Passive Mode (192,0,2,1,{p // 256},{p % 256})")
                elif command in ("MLSD", "LIST", "RETR"):
                    assert listener is not None
                    data, _ = listener.accept()
                    with data:
                        if command == "MLSD" and self.server.fallback:
                            send("502 MLSD unsupported")
                            continue
                        send("150 Opening data")
                        if command == "MLSD":
                            data.sendall(b"type=dir; Series\r\ntype=file;size=123; Book title.epub\r\ntype=file; ../private\r\n")
                        elif command == "LIST":
                            data.sendall(b"drwxr-xr-x 1 user group 0 Jan 01 2026 Series\r\n-rw-r--r-- 1 user group 123 Jan 01 2026 Book title.epub\r\n")
                        else:
                            data.sendall(PAYLOAD)
                    send("426 Interrupted" if command == "RETR" and self.server.interrupted else "226 Complete")
                else:
                    send("502 Unsupported")
        finally:
            if listener:
                listener.close()

class FtpTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.binary = Path(cls.temp.name) / "ftp"
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-I", str(HERE / "ftp_stubs"), str(HERE / "ftp_driver.cpp"),
                        str(HERE.parent / "overlay/FtpClient.cpp"), "-o", str(cls.binary)], check=True)
    def run_client(self, fallback=False, interrupted=False, password="test-pass", name="Book title.epub"):
        with socketserver.TCPServer(("127.0.0.1", 0), Handler) as server:
            server.fallback, server.interrupted = fallback, interrupted
            server.timeout = 5
            thread = threading.Thread(target=server.handle_request, daemon=True)
            thread.start()
            result = subprocess.run([str(self.binary), str(server.server_address[1]), password, name],
                                    capture_output=True, timeout=12)
            thread.join(6)
            self.assertFalse(thread.is_alive())
            return result
    def test_epsv_and_mlsd(self):
        result = self.run_client()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, b"D Series\nF Book title.epub\n" + PAYLOAD)
    def test_pasv_and_list(self):
        result = self.run_client(fallback=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(PAYLOAD, result.stdout)
    def test_interrupted_and_invalid_login(self):
        self.assertEqual(self.run_client(interrupted=True).returncode, 4)
        self.assertEqual(self.run_client(password="wrong").returncode, 1)
    def test_invalid_filename(self):
        self.assertEqual(self.run_client(name="../private").returncode, 4)

if __name__ == "__main__":
    unittest.main()
