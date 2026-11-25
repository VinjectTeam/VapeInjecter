"""Exercise the production selection controller without scanning or loading a game."""
from pathlib import Path
import json, os, subprocess

root=Path(__file__).resolve().parents[1]
out=root/'build/client-selection-check'
source=out/'source';source.mkdir(parents=True,exist_ok=True)
vswhere=Path(os.environ.get('ProgramFiles(x86)',r'C:\Program Files (x86)'))/'Microsoft Visual Studio/Installer/vswhere.exe'
installation=subprocess.check_output([str(vswhere),'-latest','-products','*','-requires','Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip()
cmake=Path(installation)/'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
(source/'CMakeLists.txt').write_text(f'''cmake_minimum_required(VERSION 3.20)
project(ClientSelectionCheck LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
add_executable(ClientSelectionCheck "{(root/'tools/client_selection_check.cpp').as_posix()}" "{(root/'src/client_selection.cpp').as_posix()}")
target_include_directories(ClientSelectionCheck PRIVATE "{(root/'src').as_posix()}" "{(root/'imgui-1.61').as_posix()}")
target_compile_options(ClientSelectionCheck PRIVATE /W3 /utf-8)
''',encoding='utf-8')
for command in [[str(cmake),'-S',str(source),'-B',str(out/'compiled'),'-G','Visual Studio 17 2022','-A','x64'],
                [str(cmake),'--build',str(out/'compiled'),'--config','Release']]:
    result=subprocess.run(command,capture_output=True,text=True,errors='replace',timeout=120)
    assert result.returncode==0,(result.stdout,result.stderr)
result=subprocess.run([str(out/'compiled/Release/ClientSelectionCheck.exe')],capture_output=True,text=True,encoding='utf-8',timeout=10)
assert result.returncode==0,(result.stdout,result.stderr)
report=json.loads(result.stdout)
(root/'verification/client-selection.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
