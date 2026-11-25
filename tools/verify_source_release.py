"""Inspect a source-only release tree; never publish or contact a remote service."""
from pathlib import Path
import json, re

root=Path(__file__).resolve().parents[1]
blocked={'.exe','.dll','.lib','.a','.so','.dylib','.pdb','.obj','.o','.ilk','.exp','.jar','.class','.pyc','.i64','.id0','.id1','.id2','.nam','.til'}
cache_directories={'build','bin','publish','verification','__pycache__','.vs','.vapeclient'}
files=[]
for path in root.rglob('*'):
    relative=path.relative_to(root)
    if '.git' in relative.parts:continue
    assert not (path.is_dir() and path.name in cache_directories),f'Generated directory: {relative}'
    if not path.is_file():continue
    assert path.suffix.lower() not in blocked,f'Compiled artifact: {relative}'
    data=path.read_bytes()
    assert data[:2]!=b'MZ' and data[:4]!=b'\x7fELF',f'Executable content: {relative}'
    try:text=data.decode('utf-8-sig')
    except UnicodeError:continue
    assert ('bit'+'it.cn') not in text, f'Original download host: {relative}'
    assert not re.search(r'[A-Za-z]:[/\\]Users[/\\]',text),f'Workstation path: {relative}'
    if path==root/'src/bridge_download.hpp':
        assert 'https://example.com/download/VapeLauncherAgent.dll' in text
        urls=re.findall(r'https://[^"\s]+',text)
        assert urls==['https://example.com/download/VapeLauncherAgent.dll'],urls
    files.append(str(relative))
assert (root/'LICENSE').is_file()
assert (root/'third_party/glfw/src/win32_window.c').is_file()
assert (root/'imgui-1.61/imgui.cpp').is_file()
print(json.dumps({'status':'passed','text_files_checked':len(files),
                  'compiled_artifacts':0,'workstation_paths':0,
                  'bridge_url':'https://example.com/download/VapeLauncherAgent.dll'},indent=2))
