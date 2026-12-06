"""Minimal controllable HTTPS server for Stage 6 tests (asyncio, per-connection TLS).

The response code is read from code.txt on every request.
Use "close" in code.txt to accept the request but close without a response
(network error), or "hang" to stall before replying (timeout).
"""

import asyncio
import http
import os
import ssl
import time

BASE = os.path.dirname(os.path.abspath(__file__))
CODE_FILE = os.path.join(BASE, "code.txt")
CERT_FILE = os.path.join(BASE, "cert.pem")
KEY_FILE = os.path.join(BASE, "key.pem")


def ensure_certificates():
    """Generate the local self-signed certificate if it is missing."""
    if os.path.exists(CERT_FILE) and os.path.exists(KEY_FILE):
        return
    try:
        import generate_cert
    except ImportError as exc:
        raise SystemExit(
            "cert.pem/key.pem not found. Install test dependencies first:\n"
            "  python -m pip install -r test/requirements.txt"
        ) from exc
    generate_cert.main()


def read_mode():
    try:
        with open(CODE_FILE, "r", encoding="ascii") as handle:
            return handle.read().strip().lower()
    except OSError:
        return "200"


async def handle(reader, writer):
    try:
        request = await reader.readline()
        while True:
            line = await reader.readline()
            if line in (b"\r\n", b"\n", b""):
                break

        parts = request.decode("latin1").split()
        method = parts[0] if parts else "GET"
        path = parts[1] if len(parts) > 1 else "/"
        mode = read_mode()

        print(f"{time.strftime('%H:%M:%S')} {method} {path} mode={mode}", flush=True)

        if mode == "close":
            writer.close()
            return
        if mode == "hang":
            await asyncio.sleep(10)

        try:
            code = int(mode)
            reason = http.HTTPStatus(code).phrase
        except ValueError:
            code = 200
            reason = "OK"
        body = b"OK" if code < 400 else b"ERR"

        writer.write(
            f"HTTP/1.1 {code} {reason}\r\n"
            f"Content-Type: text/plain\r\n"
            f"Content-Length: {len(body)}\r\n"
            f"Connection: close\r\n"
            f"\r\n".encode("ascii")
        )
        if method != "HEAD":
            writer.write(body)
        await writer.drain()
    except Exception as exc:  # noqa: BLE001 - test server
        print(f"connection error: {exc!r}", flush=True)
    finally:
        try:
            writer.close()
            await writer.wait_closed()
        except Exception:  # noqa: BLE001
            pass


async def main():
    ensure_certificates()
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(CERT_FILE, KEY_FILE)
    server = await asyncio.start_server(handle, "0.0.0.0", 8443, ssl=context)
    print("HTTPS test server on 0.0.0.0:8443 (asyncio)", flush=True)
    async with server:
        await server.serve_forever()


if __name__ == "__main__":
    asyncio.run(main())
