"""Check maintained source naming and the included native bridge snapshot."""
from pathlib import Path
import hashlib,json,re
root=Path(__file__).resolve().parents[1]
marker=re.compile(r'\b(?:sub_[0-9A-Fa-f]+|v\d+|a\d+|qword_[0-9A-Fa-f]+|dword_[0-9A-Fa-f]+|JUMPOUT|__int64|Recovered\w*)\b|0x140[0-9A-Fa-f]{6,}')
literal=re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|//[^\n]*|/\*.*?\*/',re.S)
files=[]
for folder in ['src','native']:
 for path in (root/folder).rglob('*'):
  if path.suffix not in ['.c','.cpp','.h','.hpp'] or path.name=='ui_assets.hpp':continue
  assert not re.search(r'(?:0x140|export-|typed-)',path.name),str(path)
  code=literal.sub('',path.read_text(encoding='utf-8'))
  assert not marker.search(code),(str(path),marker.search(code)[0] if marker.search(code) else '')
  files.append(str(path.relative_to(root)))
manifest=json.loads((root/'native/bridge-sources.json').read_text(encoding='utf-8'))
for record in manifest:
 path=root/record['snapshot']
 assert hashlib.sha256(path.read_bytes()).hexdigest().lower()==record['snapshot_sha256'].lower(),str(path)
report={'maintained_sources':files,'compiler_generated_identifiers':'none found',
 'native_bridge_snapshot':'hash-verified','snapshot_files':len(manifest)}
(root/'verification').mkdir(exist_ok=True)
(root/'verification/source-names.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
