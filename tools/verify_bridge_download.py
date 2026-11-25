"""Check WinHTTP downloads and temporary files without loading any remote code."""
from pathlib import Path
import ctypes, hashlib, http.server, json, os, re, runpy, struct, subprocess, tempfile, threading, time

root=Path(__file__).resolve().parents[1]
suite=runpy.run_path(str(root/'tools/verify_discovery.py'))
out=root/'build/download-check';out.mkdir(exist_ok=True)
source=out/'source';source.mkdir(exist_ok=True)
(source/'CMakeLists.txt').write_text(f'''cmake_minimum_required(VERSION 3.20)
project(BridgeDownloadCheck LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
add_executable(BridgeDownloadProbe "{(root/'tools/bridge_download_probe.cpp').as_posix()}" "{(root/'src/bridge_download.cpp').as_posix()}")
target_include_directories(BridgeDownloadProbe PRIVATE "{(root/'src').as_posix()}")
target_compile_definitions(BridgeDownloadProbe PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(BridgeDownloadProbe PRIVATE winhttp bcrypt)
''',encoding='utf-8')
for command in [[str(suite['cmake']),'-S',str(source),'-B',str(out/'compiled'),'-G','Visual Studio 17 2022','-A','x64'],
                [str(suite['cmake']),'--build',str(out/'compiled'),'--config','Release']]:
    result=subprocess.run(command,capture_output=True,text=True,errors='replace',timeout=120)
    assert result.returncode==0,(result.stdout,result.stderr)
probe=out/'compiled/Release/BridgeDownloadProbe.exe'
payload=(suite['binary']/'VapeLauncherAgent.dll').read_bytes()

class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self,*args):pass
    def do_GET(self):
        body=payload;declared=len(body);code=200
        if self.path=='/missing':code=404;body=b'not found';declared=len(body)
        elif self.path=='/html':body=b'<html>upstream error</html>';declared=len(body)
        elif self.path=='/truncated':body=payload[:len(payload)//2]
        elif self.path=='/oversize':declared=256*1024*1024+1;body=b''
        elif self.path=='/empty':declared=0;body=b''
        elif self.path=='/redirect':code=302;body=b'';declared=0
        elif self.path=='/x86':
            body=bytearray(payload);offset=struct.unpack_from('<I',body,0x3c)[0]
            struct.pack_into('<H',body,offset+4,0x14c);body=bytes(body)
        self.send_response(code)
        if self.path!='/no-length':self.send_header('Content-Length',str(declared))
        self.send_header('Location','/valid')
        self.end_headers()
        try:self.wfile.write(body)
        except (BrokenPipeError,ConnectionResetError):pass

server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Handler)
threading.Thread(target=server.serve_forever,daemon=True).start()
tests=[]
try:
    with tempfile.TemporaryDirectory(prefix='download-fixture-',dir=out) as cache:
        cache=Path(cache)
        url=f'http://127.0.0.1:{server.server_port}'
        def fetch(endpoint,*args,allowed=True):
            command=[str(probe),url+endpoint,str(cache)]
            if allowed:command+=['--loopback']
            return subprocess.run(command+list(args),capture_output=True,text=True,encoding='utf-8',timeout=25)
        valid=fetch('/valid');assert valid.returncode==0,(valid.stdout,valid.stderr)
        first=json.loads(valid.stdout);path=Path(first['path'])
        assert path.parent==cache and re.fullmatch(r'tmp[0-9a-f]{32}\.tmp',path.name),first
        assert path.read_bytes()==payload and first['sha256']==hashlib.sha256(payload).hexdigest(),first
        assert first['bytes']==first['total']==len(payload) and first['progress_calls']>=2,first
        second=fetch('/valid');assert second.returncode==0,second.stderr
        assert json.loads(second.stdout)['path']!=str(path)
        unknown=fetch('/no-length');assert unknown.returncode==0,unknown.stderr
        assert json.loads(unknown.stdout)['bytes']==len(payload) and json.loads(unknown.stdout)['total']==0
        tests+=['exact streaming bytes and SHA-256','random .tmp names; no original DLL basename','monotonic progress with and without Content-Length']
        cases=[('/missing',[],True),('/html',[],True),('/truncated',[],True),('/oversize',[],True),
               ('/empty',[],True),('/redirect',[],True),('/x86',[],True),
               ('/valid',['--cancel-after','1'],True),('/valid',['--cancel-after','0'],True),('/valid',[],False)]
        for endpoint,args,allowed in cases:
            before=set(cache.iterdir());result=fetch(endpoint,*args,allowed=allowed)
            assert result.returncode==3,(endpoint,result.stdout,result.stderr)
            assert set(cache.iterdir())==before,(endpoint,'failed download left a partial file')
        tests+=['HTTP errors, HTML, truncation, size limit, empty response, redirect and x86 DLL rejected',
                'cancel before/during download removes partial bytes','HTTP disabled in production path']
        # Only stale cache files with the exact generated name pattern are removed.
        old=time.time()-49*3600
        os.utime(path,(old,old))
        keep=cache/'important.tmp';keep.write_text('keep');os.utime(keep,(old,old))
        active=Path(json.loads(second.stdout)['path']);os.utime(active,(old,old))
        kernel=ctypes.WinDLL('kernel32',use_last_error=True)
        kernel.LoadLibraryW.argtypes=[ctypes.c_wchar_p];kernel.LoadLibraryW.restype=ctypes.c_void_p
        kernel.FreeLibrary.argtypes=[ctypes.c_void_p]
        module=kernel.LoadLibraryW(str(active));assert module,ctypes.get_last_error()
        try:
            subprocess.run([str(probe),'--clean',str(cache)],check=True,timeout=10)
            assert not path.exists() and keep.exists() and active.exists()
        finally:kernel.FreeLibrary(module)
        subprocess.run([str(probe),'--clean',str(cache)],check=True,timeout=10)
        assert not active.exists()
        tests+=['stale-cache cleanup preserves unrelated and currently mapped files']
finally:
    server.shutdown();server.server_close()

report={'tests':tests,'remote_code_executed':False,'online_test':'omitted; example.com is a placeholder'}
(root/'verification/bridge-download.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2),flush=True)
