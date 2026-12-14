"""Local release transport for the sandbox installer. Never binds to a LAN address."""
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from pathlib import Path
import hashlib, json, subprocess, threading
build = Path(__file__).resolve().parents[1] / '.build'
packages = {}
index = []
for version in ['v4.0.0', 'v4.0.0-preview.1', 'AeroResolutionSwitcher-v1.0.0','AeroResolutionSwitcher-v1.0.1-preview.1']:
    name = f'AeroPanel-{version}-Setup.exe' if version.startswith('v') else version+'-win-x64.zip'
    file = build/(f'SandboxSetup-{version}.exe' if version.startswith('v') else name)
    data = file.read_bytes()
    packages[f'/github.com/Drinkwater10086/aeropanel/releases/download/{version}/{name}'] = data
    index.append(dict(tag_name=version, prerelease='preview' in version, draft=False,
                      assets=[dict(name=name,digest='sha256:'+hashlib.sha256(data).hexdigest())]))

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith('/repos/Drinkwater10086/aeropanel/releases'):
            data = json.dumps(index[0] if self.path.endswith('/latest') else index).encode()
            mime = 'application/json'
        elif self.path in packages:
            data = packages[self.path]
            mime = 'application/octet-stream'
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header('Content-Type',mime)
        self.send_header('Content-Length',str(len(data)))
        self.end_headers()
        self.wfile.write(data)

with ThreadingHTTPServer(('127.0.0.1',0),Handler) as srv:
    threading.Thread(target=srv.serve_forever,daemon=True).start()
    try:
        subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',
                    str(Path(__file__).with_name('HttpSetup.ps1')),str(srv.server_port)],check=True)
    finally:
        srv.shutdown()
