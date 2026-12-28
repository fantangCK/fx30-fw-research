"""FX30 outbound log receiver. Pairing requires cryptography; serving uses stdlib."""
import argparse
import datetime as dt
import hashlib
import hmac
import ipaddress
import secrets
import ssl
import threading
import time
from base64 import b64encode
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

NAMES = ('Pilot', 'Fuse', 'RAW', 'Looks', 'VideoModel', 'Burst', 'Fan', 'CardSpeed')
LIMIT = 256 + len(NAMES) * 8196


def pair(folder, address):
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization as ser
    from cryptography.hazmat.primitives.asymmetric import ec
    ip = ipaddress.IPv4Address(address)
    if not any(ip in ipaddress.ip_network(n) for n in ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '127.0.0.1/32')):
        raise ValueError('Specify the PC LAN IPv4 address')
    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, address)])
    cert = (x509.CertificateBuilder().issuer_name(name).subject_name(name)
            .public_key(key.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(dt.datetime(1970, 1, 1, tzinfo=dt.timezone.utc))
            .not_valid_after(dt.datetime.now(dt.timezone.utc) + dt.timedelta(days=365))
            .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ip)]), critical=False)
            .sign(key, hashes.SHA256()))
    public = key.public_key().public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo)
    pin = b64encode(hashlib.sha256(public).digest()).decode()
    folder.mkdir(mode=0o700, parents=True, exist_ok=False)
    pem = cert.public_bytes(ser.Encoding.PEM)
    (folder / 'server.pem').write_bytes(key.private_bytes(ser.Encoding.PEM, ser.PrivateFormat.PKCS8, ser.NoEncryption()) + pem)
    (folder / 'loglink.cfg').write_bytes(f'{ip}\n{secrets.token_hex(32)}\nsha256//{pin}\n'.encode() + pem)


def parse(data):
    header, sep, body = data.partition(b'\n')
    if not sep or len(header) >= 255 or not header.startswith(b'FX30L1 AP cached ') or not header.isascii() or not header.decode().isprintable():
        raise ValueError('header')
    lines = [header.decode()]
    for name in NAMES:
        size = int.from_bytes(body[:4], 'big')
        if size > 8192 or len(body) < size + 4:
            raise ValueError('length')
        lines.extend([f'\n--- {name} ---', body[4:4+size].decode('utf8', 'replace') or '(no data)'])
        body = body[4+size:]
    if body:
        raise ValueError('trailing bytes')
    return '\n'.join(lines)


class Server(HTTPServer):
    latest = None

    def get_request(self):
        sock, addr = super().get_request()
        sock.settimeout(4)
        if hasattr(self, 'tls'):
            sock = self.tls.wrap_socket(sock, server_side=True)
        return sock, addr


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        if self.path != '/pilot' or not hasattr(self.server, 'tls'):
            return self.send_error(404)
        auth = self.headers.get_all('Authorization', [])
        if len(auth) != 1 or not hmac.compare_digest(auth[0].encode(), self.server.auth):
            return self.send_error(403)
        lengths = self.headers.get_all('Content-Length', [])
        if ('Transfer-Encoding' in self.headers or len(lengths) != 1 or not lengths[0].isascii()
                or not lengths[0].isdigit() or len(lengths[0]) > 5 or not 0 < int(lengths[0]) <= LIMIT
                or self.headers.get_content_type() != 'application/octet-stream'):
            return self.send_error(400)
        size = int(lengths[0])
        data = self.rfile.read(size)
        try:
            if len(data) != size:
                raise ValueError('short packet')
            text = parse(data)
        except ValueError:
            return self.send_error(400)
        self.server.latest = time.monotonic(), time.ctime(), text
        self.send_response(204)
        self.end_headers()

    def do_GET(self):
        if self.path != '/' or not hasattr(self.server, 'source') or self.headers.get('Host') != '127.0.0.1:8767':
            return self.send_error(404)
        item = self.server.source.latest
        text = 'Waiting for FX30 Wi-Fi logs'
        if item:
            last, stamp, logs = item
            status = 'Live' if time.monotonic()-last < 16 else 'Disconnected (last snapshot)'
            text = f'{status} | {stamp}\n{logs}'
        self.send_response(200)
        self.send_header('Content-Type', 'text/plain; charset=utf-8')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Cache-Control', 'no-store')
        self.send_header('Refresh', '5')
        self.end_headers()
        self.wfile.write(text.encode())


def serve(folder):
    ip, token, _ = (folder / 'loglink.cfg').read_bytes().split(b'\n', 2)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(folder / 'server.pem')
    with Server((str(ipaddress.IPv4Address(ip.decode())), 8768), Handler) as inbox, Server(('127.0.0.1', 8767), Handler) as view:
        inbox.tls, inbox.auth = ctx, b'Bearer ' + token
        view.source = inbox
        threading.Thread(target=view.serve_forever, daemon=True).start()
        print('View: http://127.0.0.1:8767/', flush=True)
        inbox.serve_forever()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['pair', 'serve'])
    parser.add_argument('folder', type=Path)
    parser.add_argument('--ip')
    args = parser.parse_args()
    if args.action == 'pair':
        if not args.ip:
            parser.error('pair requires --ip')
        pair(args.folder, args.ip)
    else:
        serve(args.folder)
