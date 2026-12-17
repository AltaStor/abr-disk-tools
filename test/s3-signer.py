#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
#
# Stand-in for an S3 endpoint, for tests of how a tool takes its credentials. It denies every request and appends the
# access key the request is signed with to a file, one per line.
#
#   s3-signer.py PORT_FILE KEYS_FILE
#
# It listens on a free port of 127.0.0.1, which it writes to PORT_FILE, and runs until it is stopped.

import os
import re
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

port_file, keys_file = sys.argv[1:]
DENIED = b"<Error><Code>AccessDenied</Code><Message>Access Denied</Message></Error>"


class Handler(BaseHTTPRequestHandler):
    def deny(self):
        signed = re.search(r"Credential=([^/]*)/", self.headers.get("Authorization", ""))
        with open(keys_file, "a", encoding="utf-8") as keys:
            keys.write((signed.group(1) if signed else "unsigned") + "\n")
        self.send_response(403)
        self.send_header("Content-Type", "application/xml")
        self.send_header("Content-Length", str(len(DENIED)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(DENIED)

    do_GET = do_HEAD = do_PUT = do_POST = do_DELETE = deny

    def log_message(self, *_):
        pass


server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
with open(port_file + ".new", "w", encoding="utf-8") as file:
    file.write(str(server.server_address[1]))
os.rename(port_file + ".new", port_file)
server.serve_forever()
