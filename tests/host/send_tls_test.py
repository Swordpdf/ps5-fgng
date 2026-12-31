#!/usr/bin/env python3
"""send_tls_test.py - loader/send_tls.c against a server on this PC.

  send_tls_test.py <send_tls_test> <folder for its files>

A certificate authority of the test's own signs the server's certificates. What must work: TLS 1.3 and 1.2, a big report,
a server that refuses early, a console clock before the certificate's first day. What must be refused before one byte of
the report goes out: an authority the loader does not know, another name, an expired certificate, a future one with a
clock that can be right. Then: no server, a server that never answers a handshake with TLS, a stop on the way.
The first request as the server got it stays in the folder (request.bin), for tools/log-relay/test.mjs.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import io
import os
import socket
import ssl
import subprocess
import sys
import threading
import time
import zipfile

prog, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
failed = 0


def expect(good, what):
    global failed
    failed += not good
    print(("ok      " if good else "FAILED  ") + what)


def p(name):
    return os.path.join(out, name)


def run(*args):
    subprocess.run(["openssl", *args], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def authority(name):
    run("req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-keyout", p(name + ".key"), "-out", p(name + ".pem"),
        "-subj", "/CN=FGNG test " + name, "-not_before", "20200101000000Z", "-not_after", "20400101000000Z",
        "-addext", "keyUsage=critical,keyCertSign")


def certificate(name, host, by, first="20260101000000Z", last="20380101000000Z", key=("ec", "-pkeyopt", "ec_paramgen_curve:P-256")):
    run("req", "-newkey", *key, "-nodes", "-keyout", p(name + ".key"), "-out", p(name + ".csr"), "-subj", "/CN=" + host)
    with open(p(name + ".ext"), "w") as f:
        f.write(f"subjectAltName=DNS:{host}\nbasicConstraints=CA:FALSE\n")
    run("x509", "-req", "-in", p(name + ".csr"), "-CA", p(by + ".pem"), "-CAkey", p(by + ".key"), "-out", p(name + ".pem"),
        "-not_before", first, "-not_after", last, "-extfile", p(name + ".ext"))


class Server:
    """one connection: takes a request whole (or refuses it early), answers `status`"""

    def __init__(self, cert, version=None, status=201, early=False, slow=0.0, tls=True):
        self.got, self.said, self.tls_version = b"", "", ""
        self.s = socket.create_server(("127.0.0.1", 0))
        self.port = self.s.getsockname()[1]
        self.a = (cert, version, status, early, slow, tls)
        self.t = threading.Thread(target=self.serve, daemon=True)
        self.t.start()

    def serve(self):
        cert, version, status, early, slow, tls = self.a
        try:
            c, _ = self.s.accept()
            c.settimeout(20)
            if not tls:
                c.recv(10)
                c.sendall(b"HTTP/1.1 400 no TLS here\r\n\r\n")
                c.close()
                return
            x = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            x.load_cert_chain(p(cert + ".pem"), p(cert + ".key"))
            if version:
                x.minimum_version = x.maximum_version = version
            c = x.wrap_socket(c, server_side=True)
            self.tls_version = c.version()
            while b"\r\n\r\n" not in self.got:
                d = c.recv(65536)
                if not d:
                    return
                self.got += d
            head, _, body = self.got.partition(b"\r\n\r\n")
            want = int(next(h for h in head.split(b"\r\n") if h.lower().startswith(b"content-length:")).split(b":")[1])
            while not early and len(body) < want:
                time.sleep(slow)
                d = c.recv(65536)
                if not d:
                    break
                body += d
            self.got = head + b"\r\n\r\n" + body
            c.sendall(f"HTTP/1.1 {status} Something\r\ncontent-type: application/json\r\n\r\n{{}}".encode())
            c.close()
        except (OSError, ssl.SSLError) as e:
            self.said = str(e)
        finally:
            self.s.close()


def send(server, ca="ca", report="report.zip", host="localhost", stop=None, clock=None):
    head = p("head.txt")
    with open(head, "wb") as f:
        f.write(b"POST /v1/reports HTTP/1.1\r\nHost: relay\r\nUser-Agent: FGNG\r\nConnection: close\r\nContent-Type: application/zip\r\n"
                b"Content-Length: %d\r\nx-fgng-console: 0123456789abcdef\r\nx-fgng-build: 1.0.1, release build\r\nx-fgng-kind: problem\r\n"
                b"x-fgng-number: 12\r\nx-fgng-model: PS5 Pro\r\nx-fgng-firmware: 13.00\r\nx-fgng-game: PPSA38500 01.003.001\r\n"
                b"x-fgng-why: a test\r\n\r\n" % os.path.getsize(p(report)))
    env = dict(os.environ, **({"NG_TEST_CLOCK": str(clock)} if clock else {}))
    r = subprocess.run([prog, host, str(server.port if server else 1), p(ca + ".pem") if ca else "-", head, p(report)] + ([str(stop)] if stop is not None else []),
                       capture_output=True, text=True, timeout=50, env=env)
    if server:
        server.t.join(25)
    status, _, why = r.stdout.strip().partition(" ")
    if r.returncode or r.stderr:
        expect(False, "the program: " + r.stderr[:1500])
        return 0, why
    return int(status), why


z = io.BytesIO()
with zipfile.ZipFile(z, "w") as f:
    f.writestr("report.txt", "ps5-fg-ng report: a test\n")
    f.writestr("status.txt", "state=stopped\n" * 3000)
with open(p("report.zip"), "wb") as f:
    f.write(z.getvalue())
with open(p("big.zip"), "wb") as f:
    f.write(z.getvalue() + os.urandom((8 << 20) - len(z.getvalue())))
authority("ca"), authority("other")
certificate("good", "localhost", "ca")
certificate("rsa", "localhost", "ca", key=("rsa:2048",))
certificate("name", "elsewhere.invalid", "ca")
certificate("old", "localhost", "ca", "20200101000000Z", "20210101000000Z")
certificate("future", "localhost", "ca", "20370101000000Z", "20380101000000Z")

s = Server("good", ssl.TLSVersion.TLSv1_3)
r = send(s)
body = open(p("report.zip"), "rb").read()
expect(r == (201, "") and s.tls_version == "TLSv1.3" and s.got.endswith(b"\r\n\r\n" + body), f"over TLS 1.3: {r}")
with open(p("request.bin"), "wb") as f:
    f.write(s.got)
s = Server("good", ssl.TLSVersion.TLSv1_2)
r = send(s)
expect(r == (201, "") and s.tls_version == "TLSv1.2" and s.got.endswith(body), f"over TLS 1.2: {r}")
s = Server("rsa")
r = send(s)
expect(r[0] == 201 and s.got.endswith(body), f"an RSA certificate: {r}")
s = Server("good", slow=0.002)
r = send(s, report="big.zip")
expect(r[0] == 201 and s.got.endswith(open(p("big.zip"), "rb").read()), f"8 MiB: {r}, {len(s.got)} bytes")
for status in (503, 429, 400):
    r = send(Server("good", status=status))
    expect(r[0] == status, f"the server answers {status}: {r}")
r = send(Server("good", status=413, early=True), report="big.zip")
expect(r[0] in (413, -1), f"refused before all of it was sent: {r}")

for cert, ca, what in (("good", None, "an authority the loader does not know"), ("good", "other", "another authority"), ("name", "ca", "another name"),
                       ("old", "ca", "an expired certificate"), ("future", "ca", "a certificate of the future")):
    s = Server(cert)
    r = send(s, ca=ca)
    expect(r[0] == -1 and "not accepted" in r[1] and s.got == b"", f"{what}: {r[1]}")
s = Server("good")
r = send(s, clock=1577836800 + 86400 * 200)
expect(r[0] == 201, f"the console's clock in 2020, the certificate from 2026: {r}")
for cert, clock, what in (("name", 1595000000, "another name with that clock"), ("good", 2240000000, "a clock after the certificate's last day")):
    s = Server(cert)
    r = send(s, clock=clock)
    expect(r[0] == -1 and "not accepted" in r[1] and s.got == b"", f"{what}: {r[1]}")

r = send(None)
expect(r[0] == -1 and "no connection to localhost" in r[1], f"no server: {r}")
r = send(None, host="no.such.host.invalid")
expect(r[0] == -1 and "no address for" in r[1], f"no such name: {r}")
r = send(Server("good", tls=False))
expect(r[0] == -1 and "no secure connection" in r[1], f"not TLS: {r}")
s = Server("good", slow=0.01)
t = time.time()
r = send(s, report="big.zip", stop=60)
expect(r[0] == -1 and "stopped" in r[1] and len(s.got) < 8 << 20 and time.time() - t < 15, f"stopped on the way: {r}, {len(s.got)} bytes out")

print(f"send_tls_test: {failed} FAILED" if failed else "send_tls_test ok")
sys.exit(failed != 0)
