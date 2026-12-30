"""Time-limited, read-only Pilot SD log viewer on this PC's Tailscale IPv4."""
import argparse
import datetime
import ipaddress
import json
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
import secrets
import subprocess
import time
if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths

FILES = {'Pilot': 'log.txt', 'Fuse': 'fuse.log'}
for name in ('raw','looks','videomodel','opengate','burst','fan','cardspeed','checks','playback','menu_ui','fwverify'):
    FILES[name] = f'modules/pilot_{name}/module.log'
LIMIT = 128 * 1024


def read_logs(root):
    if root.is_symlink() or root.is_junction() or not root.is_dir():
        raise OSError('not mounted')
    base = root.resolve(strict=True)
    def read(rel, size):
        path = base / rel
        if path.resolve(strict=True) != path or not path.is_file():
            raise OSError('not a regular log')
        with path.open('rb') as stream:
            stream.seek(0, 2)
            stream.seek(max(0, stream.tell() - size))
            return stream.read(size).decode('utf-8', 'replace')
    if 'pilot_menu_ui.so' not in json.loads(read('modules.json', 16384))['modules']:
        raise OSError('not a Pilot card')
    logs = {}
    for label, rel in FILES.items():
        try:
            logs[label] = read(rel, LIMIT)
        except FileNotFoundError:
            continue
    if 'Pilot' not in logs:
        raise OSError('no main log')
    return {'read': datetime.datetime.now().astimezone().isoformat(timespec='seconds'), 'logs':logs}


def network():
    info = json.loads(subprocess.check_output(['tailscale','status','--json'],timeout=8))
    me=info['Self']
    if info['BackendState']!='Running' or not me.get('UserID'):
        raise RuntimeError('Tailscale not active')
    def ipv4(node):
        return next(ip for ip in node['TailscaleIPs'] if ipaddress.ip_address(ip) in ipaddress.ip_network('100.64.0.0/10'))
    address=ipv4(me)
    allowed={address}
    for peer in info['Peer'].values():
        if peer.get('UserID')==me['UserID'] and not peer.get('Tags'):
            allowed.update(peer.get('TailscaleIPs') or [])
    return address, allowed


PAGE='''<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>FX30 · Pilot</title>
<style>body{background:#11161c;color:#dfebf1;font:16px system-ui;margin:4vw}b{color:#eda962}input,select,button{background:#243141;color:white;border:1px solid #557;padding:9px;border-radius:5px;margin:4px}pre{white-space:pre-wrap;overflow-wrap:anywhere;font:14px/1.6 monospace}small{color:#93c9ca}</style>
<h2>FX30 · Pilot <b>只读日志</b></h2><small id="state">输入电脑上的访问码</small><p><input type=password id="pin" placeholder="访问码"><button id="go">连接</button><select id="source"></select><input id="filter" placeholder="筛选关键词"><label><input id="follow" type=checkbox checked>跟随</label></p><pre id="view"></pre>
<script>
const el=id=>document.getElementById(id),src=el('source');let logs={},timer,key='';
function render(){const q=el('filter').value.toLowerCase();el('view').textContent=(logs[src.value]||'').split('\\n').filter(t=>t.toLowerCase().includes(q)).join('\\n');if(el('follow').checked)window.scrollTo(0,document.body.scrollHeight)}
async function refresh(){clearTimeout(timer);try{const r=await fetch('/logs',{headers:{Authorization:'Bearer '+key}});if(r.status===403){el('state').textContent='访问码错误';return}if(!r.ok)throw Error();const data=await r.json();el('state').textContent=(data.online?'G 盘已挂载':'离线快照')+' · 最后读取 '+data.read+' · 每份最近 128 KiB';if(JSON.stringify(logs)!==JSON.stringify(data.logs)){logs=data.logs;const old=src.value;src.replaceChildren(...Object.keys(logs).map(k=>new Option(k,k)));if(old in logs)src.value=old;render()}}catch{el('state').textContent='连接断开，显示上次内容'}timer=setTimeout(refresh,5000)}
el('go').onclick=()=>{key=el('pin').value;refresh()};src.onchange=el('filter').oninput=render;
</script>'''.encode()


class Viewer(BaseHTTPRequestHandler):
    def log_message(self,*args): pass
    def do_GET(self):
        srv=self.server
        if self.headers.get('Host')!=f'{srv.server_address[0]}:{srv.server_port}' or self.client_address[0] not in srv.allowed:
            return self.send_error(403)
        if self.path=='/':
            body,mime=PAGE,'text/html'
        elif self.path=='/logs':
            if not secrets.compare_digest(self.headers.get('Authorization','').encode(),srv.auth):
                return self.send_error(403)
            if time.monotonic()>=srv.next_read:
                srv.next_read=time.monotonic()+3
                try:
                    srv.snapshot=read_logs(srv.root)
                    srv.online=True
                except (OSError,ValueError,KeyError,TypeError,RuntimeError):
                    srv.online=False
            body=json.dumps(dict(srv.snapshot,online=srv.online),ensure_ascii=False).encode()
            mime='application/json'
        else:
            return self.send_error(404)
        self.send_response(200)
        self.send_header('Content-Type',mime+'; charset=utf-8')
        self.send_header('Content-Length',str(len(body)))
        self.send_header('Cache-Control','no-store')
        self.send_header('X-Content-Type-Options','nosniff')
        self.send_header('Content-Security-Policy',"default-src 'none'; connect-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; frame-ancestors 'none'")
        self.end_headers();self.wfile.write(body)


class Server(HTTPServer):
    def get_request(self):
        conn,addr=super().get_request();conn.settimeout(3);return conn,addr


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--root',type=Path,default=Path('G:/pilot'))
    args=ap.parse_args();address,allowed=network()
    card=read_logs(args.root)
    token=secrets.token_urlsafe(12)
    with Server((address,8766),Viewer) as srv:
        srv.root=args.root;srv.snapshot=card;srv.online=True;srv.next_read=0
        srv.allowed=allowed;srv.auth=('Bearer '+token).encode();srv.timeout=1
        end=time.monotonic()+7200
        ticket=paths.allocate_run(paths.log_dir('viewer'))/'log_access.txt'
        expires=(datetime.datetime.now().astimezone()+datetime.timedelta(hours=2)).isoformat(timespec='seconds')
        ticket.write_text(f'http://{address}:8766/\nAccess code: {token}\nExpires: {expires}\n',encoding='utf-8')
        print(f'Access ticket: {ticket}', flush=True)
        try:
            while time.monotonic()<end:srv.handle_request()
        finally:
            ticket.unlink(missing_ok=True)
            ticket.parent.rmdir()

if __name__=='__main__':main()
