# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# A registry over HTTP for tests/orchard.sh: serves DIR on 127.0.0.1 and
# prints "port N" once it listens. Each request is logged to LOG as
# "PATH AUTH" or "PATH NOAUTH", by whether it carried an Authorization
# header. With TOKEN other than "-", a request without
# "Authorization: Bearer TOKEN" gets 401. With REDIRECT other than "-",
# /moved/REST answers 302 to REDIRECT/REST, after the token check.
#
# Usage: python3 serve.py DIR TOKEN LOG REDIRECT

import functools
import http.server
import sys

root, token, log, redirect = sys.argv[1:5]


class Handler(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        auth = self.headers.get("Authorization")
        with open(log, "a") as f:
            f.write(f"{self.path} {'AUTH' if auth else 'NOAUTH'}\n")
        if token != "-" and auth != "Bearer " + token:
            self.answer(401)
            return
        if redirect != "-" and self.path.startswith("/moved/"):
            self.answer(302, redirect + self.path[len("/moved"):])
            return
        super().do_GET()

    def answer(self, status, location=None):
        self.send_response(status)
        if location is not None:
            self.send_header("Location", location)
        self.send_header("Content-Length", "0")
        self.send_header("Connection", "close")
        self.end_headers()

    def log_message(self, *args):
        pass


server = http.server.ThreadingHTTPServer(
    ("127.0.0.1", 0), functools.partial(Handler, directory=root)
)
print("port", server.server_address[1], flush=True)
server.serve_forever()
