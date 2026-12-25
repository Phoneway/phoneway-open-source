import hashlib
import datetime
import http.server
import ipaddress
import pathlib
import shutil
import ssl
import subprocess
import sys
import threading
import time
import uuid
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.x509.oid import NameOID

PAYLOAD = bytes(range(256)) * 4096
ETAG = '"phoneway-fixture-1"'
requests = []
interruptions = 0
retries = 0
changed = 0
parallel_active = set()
parallel_overlap = False
parallel_lock = threading.Lock()


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        pass

    def do_GET(self):
        global interruptions, retries, changed, parallel_overlap
        path = self.path
        range_header = self.headers.get('Range', '')
        requests.append((path, range_header, self.headers.get('If-Range', '')))
        if path == '/missing':
            self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers(); return
        if path == '/retry.bin' and retries == 0:
            retries += 1
            self.send_response(503); self.send_header('Content-Length', '0'); self.end_headers(); return
        if path == '/redirect.bin':
            self.send_response(302); self.send_header('Location', '/range.bin'); self.send_header('Content-Length', '0'); self.end_headers(); return
        if path == '/html':
            self.send_response(200); self.send_header('Content-Type', 'text/html'); self.send_header('Content-Length', '0'); self.end_headers(); return
        payload = b'' if path == '/zero.bin' else PAYLOAD
        tag = ETAG
        if path == '/change.bin':
            changed += 1
            if changed > 1:
                payload = payload[::-1]
                tag = '"phoneway-fixture-2"'
        count = len(payload) * (32 if path == '/large.bin' else 1)
        start = 0
        finish=count-1
        if path.startswith('/segment-') and range_header.startswith('bytes=') and not range_header.endswith('-'):
            first,last=range_header[6:].split('-',1)
            if self.headers.get('If-Range') in ('',tag,None):
                start=int(first);finish=min(int(last),count-1)
                self.send_response(206)
                wrong=start+1 if path=='/segment-invalid.bin' and finish!=0 else start
                self.send_header('Content-Range',f'bytes {wrong}-{finish}/{count}')
            else:
                self.send_response(200)
                start=0;finish=count-1
        elif range_header.startswith('bytes=') and path != '/ignore.bin' and self.headers.get('If-Range') == tag:
            start = int(range_header[6:-1])
            self.send_response(206)
            self.send_header('Content-Range', f'bytes {start + (1 if path == "/malformed.bin" else 0)}-{count-1}/{count}')
        else:
            self.send_response(200)
        self.send_header('Content-Type', 'application/octet-stream')
        self.send_header('ETag', tag)
        if path == '/unknown.bin':
            self.send_header('Connection', 'close'); self.close_connection = True
        else:
            self.send_header('Content-Length', str(finish-start+1))
        self.end_headers()
        try:
            if path == '/interrupt.bin' and interruptions == 0:
                interruptions += 1
                self.wfile.write(payload[:262144]); self.wfile.flush(); self.close_connection = True; return
            if path == '/large.bin':
                for _ in range(32): self.wfile.write(payload)
            elif path.startswith('/segment-'):
                for offset in range(start,finish+1,16384):
                    self.wfile.write(payload[offset:min(offset+16384,finish+1)])
                    self.wfile.flush()
                    time.sleep(.014)
            elif path.startswith('/parallel-'):
                with parallel_lock:
                    parallel_active.add(path)
                    parallel_overlap = parallel_overlap or len(parallel_active) == 2
                try:
                    for offset in range(start, len(payload), 16384):
                        self.wfile.write(payload[offset:offset+16384])
                        self.wfile.flush()
                        time.sleep(.025)
                finally:
                    with parallel_lock:
                        parallel_active.discard(path)
            elif path in ('/slow.bin', '/cancel-slow.bin', '/queue.bin', '/persist.bin', '/active-close.bin', '/batch-a.bin', '/batch-b.bin'):
                for offset in range(start, len(payload), 16384):
                    self.wfile.write(payload[offset:offset+16384]); self.wfile.flush(); time.sleep(.02)
            else:
                self.wfile.write(payload[start:])
        except (ConnectionError, OSError):
            pass


class FixtureServer(http.server.ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        # Pausing/cancelling closes a live client socket; this is expected.
        if isinstance(sys.exc_info()[1], (ConnectionResetError, ConnectionAbortedError, BrokenPipeError)):
            return
        super().handle_error(request, client_address)


def tls_context(root):
    # Deliberately untrusted, ephemeral loopback certificate. No trust store is changed.
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'Phoneway test fixture')])
    now = datetime.datetime.now(datetime.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name)
            .public_key(key.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now - datetime.timedelta(minutes=1)).not_valid_after(now + datetime.timedelta(hours=1))
            .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address('127.0.0.1'))]), critical=False)
            .sign(key, hashes.SHA256()))
    key_file = root / 'tls-fixture-key.pem'
    cert_file = root / 'tls-fixture-cert.pem'
    try:
        key_file.write_bytes(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
        cert_file.write_bytes(cert.public_bytes(serialization.Encoding.PEM))
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert_file, key_file)
        return context
    finally:
        key_file.unlink(missing_ok=True)
        cert_file.unlink(missing_ok=True)


def main():
    root = pathlib.Path.cwd() / ('loopback-' + uuid.uuid4().hex)
    root.mkdir()
    digest = hashlib.sha256(PAYLOAD).hexdigest().upper()
    with FixtureServer(('127.0.0.1', 0), Handler) as server, FixtureServer(('127.0.0.1', 0), Handler) as tls_server:
        tls_server.socket = tls_context(root).wrap_socket(tls_server.socket, server_side=True)
        tls_thread = threading.Thread(target=tls_server.serve_forever, daemon=True)
        tls_thread.start()
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f'http://127.0.0.1:{server.server_port}'
        tls_base = f'https://127.0.0.1:{tls_server.server_port}'
        changed_hash = hashlib.sha256(PAYLOAD[::-1]).hexdigest().upper()
        ret = subprocess.run([sys.argv[1], base, digest, str(root), tls_base, changed_hash], check=False).returncode
        if ret == 0:
            ui_root = root / 'ui'; ui_root.mkdir()
            powershell = shutil.which('pwsh.exe') or shutil.which('powershell.exe')
            ret = subprocess.run([powershell, '-NoProfile', '-File', sys.argv[3], '-Executable', sys.argv[2], '-BaseUrl', base, '-Destination', str(ui_root), '-Hash', digest], check=False).returncode
        server.shutdown()
        tls_server.shutdown()
    resumed = any(path == '/range.bin' and range_header and validator == ETAG for path, range_header, validator in requests)
    recovered = any(path == '/interrupt.bin' and range_header for path, range_header, _ in requests)
    print('DM-NET-01 actual Range / If-Range request ' + ('PASS' if resumed else 'FAIL'), flush=True)
    print('DM-NET-02 interrupted network actually resumed ' + ('PASS' if recovered else 'FAIL'), flush=True)
    print('DM-NET-03 simultaneously active HTTP connections ' + ('PASS' if parallel_overlap else 'FAIL'), flush=True)
    bounded=[(span,validator) for path,span,validator in requests if path=='/segment-success.bin' and span and span!='bytes=0-0']
    segment_verified=len({span for span,validator in bounded if validator==ETAG})>=3 and not any(path=='/segment-success.bin' and not span for path,span,_ in requests)
    print('DM-NET-04 distinct validated bounded Range requests ' + ('PASS' if segment_verified else 'FAIL'),flush=True)
    queue_resumed=all(any(path==endpoint and span.startswith('bytes=') and validator==ETAG for path,span,validator in requests) for endpoint in ('/persist.bin','/active-close.bin'))
    print('DM-NET-05 restored partial issued validated Range request ' + ('PASS' if queue_resumed else 'FAIL'),flush=True)
    return 0 if ret == 0 and resumed and recovered and parallel_overlap and segment_verified and queue_resumed else 1


if __name__ == '__main__':
    sys.exit(main())
