"""Exercise read-only discovery against real JVMs hosting owned native windows."""
from pathlib import Path
import json
import os
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
CHECK = ROOT / "build" / "discovery-check"
SOURCE = CHECK / "source"
SOURCE.mkdir(parents=True, exist_ok=True)

vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
installation = subprocess.check_output([str(vswhere), "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"], text=True).strip()
cmake = Path(installation) / "Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
java_homes = [Path(os.environ["JAVA_HOME"])] if os.environ.get("JAVA_HOME") else []
java_homes += sorted((Path.home() / ".jdks").glob("*"))
jdk = next((path for path in java_homes if (path / "bin/javac.exe").is_file() and (path / "include/jni.h").is_file()), None)
assert jdk, "A local JDK is required for the owned JVM discovery fixture"

probe_cpp = r'''
#include "client_discovery.hpp"
#include <windows.h>
#include <iostream>
#include <iomanip>

static std::string utf8(const std::wstring& value) {
 int size=WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
 std::string result(size,'\0');
 WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),result.data(),size,nullptr,nullptr);
 return result;
}
int wmain(int argc,wchar_t** argv) {
 if(argc==5 && std::wstring(argv[1])==L"--validate") {
  std::string error;
  bool valid=vape::ValidateClientIdentity(std::stoul(argv[2]),std::stoull(argv[3]),argv[4],error);
  std::cout<<"{\"valid\":"<<(valid?"true":"false")<<",\"error\":"<<std::quoted(error)<<"}\n";
  return valid?0:3;
 }
 vape::DiscoveryStats stats;
 auto clients=vape::DiscoverClients(&stats);
 std::cout<<"{\"java_processes\":"<<stats.javaProcesses<<",\"candidates\":"<<stats.candidateWindows<<",\"unavailable_modules\":"<<stats.unavailableModuleLists<<",\"clients\":[";
 bool first=true;
 for(const auto& client:clients) {
  if(!first)std::cout<<',';first=false;
  std::cout<<"{\"pid\":"<<client.pid<<",\"creation_time\":"<<client.creationTime
    <<",\"java\":"<<std::quoted(utf8(client.javaExecutable.native()))
    <<",\"title\":"<<std::quoted(client.title)<<",\"version\":"<<std::quoted(client.version)
    <<",\"runtime\":"<<std::quoted(client.runtimeLabel)
    <<",\"architecture64\":"<<(client.architecture64?"true":"false")
    <<",\"architecture_known\":"<<(client.architectureKnown?"true":"false")
    <<",\"jvm\":"<<(client.jvmConfirmed?"true":"false")
    <<",\"loaded\":"<<(client.loaded?"true":"false")<<'}';
 }
 std::cout<<"]}\n";
}
'''
window_cpp = r'''
#include <windows.h>
#include <jni.h>
#include <atomic>
#include <string>
static std::atomic<HWND> fixtureWindow{nullptr};
static LRESULT CALLBACK WindowProcedure(HWND window,UINT message,WPARAM first,LPARAM second) {
 if(message==WM_DESTROY) {fixtureWindow.store(nullptr);PostQuitMessage(0);return 0;}
 return DefWindowProcW(window,message,first,second);
}
static std::wstring stringValue(JNIEnv* env,jstring value) {
 const jchar* data=env->GetStringChars(value,nullptr);
 std::wstring result(reinterpret_cast<const wchar_t*>(data),env->GetStringLength(value));
 env->ReleaseStringChars(value,data);return result;
}
extern "C" JNIEXPORT void JNICALL Java_DiscoveryFixture_runWindow(JNIEnv* env,jclass,jstring classValue,jstring titleValue) {
 auto className=stringValue(env,classValue);auto title=stringValue(env,titleValue);
 WNDCLASSW definition{};definition.lpfnWndProc=WindowProcedure;definition.hInstance=GetModuleHandleW(nullptr);definition.lpszClassName=className.c_str();
 RegisterClassW(&definition);
 HWND window=CreateWindowExW(WS_EX_TOOLWINDOW,definition.lpszClassName,title.c_str(),WS_POPUP,-30000,-30000,120,40,nullptr,nullptr,definition.hInstance,nullptr);
 if(!window)return;
 ShowWindow(window,SW_SHOWNOACTIVATE);fixtureWindow.store(window);
 MSG message;while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}
}
extern "C" JNIEXPORT jboolean JNICALL Java_DiscoveryFixture_windowReady(JNIEnv*,jclass) {return fixtureWindow.load()!=nullptr;}
extern "C" JNIEXPORT void JNICALL Java_DiscoveryFixture_stopWindow(JNIEnv*,jclass) {PostMessageW(fixtureWindow.load(),WM_CLOSE,0,0);}
'''
fixture_java = r'''
import java.io.BufferedReader;
import java.io.InputStreamReader;
public final class DiscoveryFixture {
 private static native void runWindow(String className,String title);
 private static native boolean windowReady();
 private static native void stopWindow();
 public static void main(String[] arguments) throws Exception {
  System.load(arguments[0]);
  Thread window=new Thread(()->runWindow(arguments[2],arguments[3]),"Discovery fixture window");
  window.start();
  for(int attempt=0;attempt<1000 && !windowReady();attempt++)Thread.sleep(10);
  if(!windowReady())throw new IllegalStateException("Owned fixture window could not be created");
  System.out.println("READY");System.out.flush();
  BufferedReader input=new BufferedReader(new InputStreamReader(System.in));
  for(String command;(command=input.readLine())!=null;) {
   if(command.equals("marker")) {System.load(arguments[1]);System.out.println("MARKER");System.out.flush();}
   else if(command.equals("quit"))break;
  }
  stopWindow();window.join(5000);
 }
}
'''
(SOURCE / "probe.cpp").write_text(probe_cpp, encoding="utf-8")
(SOURCE / "window.cpp").write_text(window_cpp, encoding="utf-8")
(SOURCE / "marker.cpp").write_text('#include <windows.h>\nBOOL WINAPI DllMain(HINSTANCE,DWORD,LPVOID){return TRUE;}\n', encoding="utf-8")
(SOURCE / "DiscoveryFixture.java").write_text(fixture_java, encoding="utf-8")
(SOURCE / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.20)
project(DiscoveryCheck LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
add_executable(DiscoveryProbe probe.cpp "{(ROOT / 'src/client_discovery.cpp').as_posix()}")
target_include_directories(DiscoveryProbe PRIVATE "{(ROOT / 'src').as_posix()}")
add_library(DiscoveryWindow SHARED window.cpp)
target_include_directories(DiscoveryWindow PRIVATE "{(jdk / 'include').as_posix()}" "{(jdk / 'include/win32').as_posix()}")
add_library(VapeLauncherAgent SHARED marker.cpp)
''', encoding="utf-8")
for command in ([str(cmake), "-S", str(SOURCE), "-B", str(CHECK / "compiled"), "-G", "Visual Studio 17 2022", "-A", "x64"],
                [str(cmake), "--build", str(CHECK / "compiled"), "--config", "Release"],
                [str(jdk / "bin/javac.exe"), "--release", "8", "-d", str(CHECK), str(SOURCE / "DiscoveryFixture.java")]):
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
    assert result.returncode == 0, (command, result.stdout, result.stderr)

binary = CHECK / "compiled/Release"
probe = binary / "DiscoveryProbe.exe"

def discover():
    return json.loads(subprocess.check_output([str(probe)], text=True, encoding="utf-8", timeout=10))

def fixture(class_name, title):
    process = subprocess.Popen([str(jdk / "bin/java.exe"), "-cp", str(CHECK), "DiscoveryFixture", str(binary / "DiscoveryWindow.dll"), str(binary / "VapeLauncherAgent.dll"), class_name, title], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8")
    assert process.stdout.readline().strip() == "READY", process.stderr.read()
    return process

def stop(process):
    try:
        if process.poll() is None:
            process.stdin.write("quit\n")
            process.stdin.flush()
            process.wait(timeout=8)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=8)

def selected(process):
    return next((client for client in discover()["clients"] if client["pid"] == process.pid), None)

baseline = discover()
results = []
process = fixture("GLFW30", "Minecraft 1.8.9 - Discovery Fixture")
try:
    client = selected(process)
    assert client and client["version"] == "1.8.9" and client["jvm"] and client["architecture64"] and client["architecture_known"] and not client["loaded"], client
    identity = [str(probe), "--validate", str(process.pid), str(client["creation_time"]), client["java"]]
    assert subprocess.run(identity, capture_output=True, timeout=10).returncode == 0
    changed_time = identity.copy();changed_time[3] = str(client["creation_time"] + 1)
    assert subprocess.run(changed_time, capture_output=True, timeout=10).returncode == 3
    changed_path = identity.copy();changed_path[4] = str(CHECK / "different-java.exe")
    assert subprocess.run(changed_path, capture_output=True, timeout=10).returncode == 3
    process.stdin.write("marker\n");process.stdin.flush()
    assert process.stdout.readline().strip() == "MARKER"
    assert selected(process)["loaded"]
    results.append("real JVM, GLFW client window, version, architecture, module marker and identity validation")
finally:
    stop(process)
assert subprocess.run(identity, capture_output=True, timeout=10).returncode == 3
assert selected(process) is None
results.append("exited process identity rejected")

for class_name, title, expected in [("GLFW30", "Other Java application", False), ("SunAwtFrame", "Minecraft 1.8.9 - Not a game window", False), ("LWJGL", "Badlion Client - Minecraft 1.8.9", True)]:
    process = fixture(class_name, title)
    try:
        client = selected(process)
        assert bool(client) == expected, (class_name, title, client)
        if client:
            assert client["runtime"] == "Badlion Client" and client["version"] == "1.8.9", client
    finally:
        stop(process)
results.append("non-game windows rejected; LWJGL branded client recognized")

report = {"tests": results, "baseline_java_processes": baseline["java_processes"], "baseline_detected_game_clients": len(baseline["clients"]), "used_privilege_elevation": False, "read_process_command_lines": False, "injected_into_any_process": False}
destination = ROOT / "verification/discovery.json"
destination.parent.mkdir(exist_ok=True)
destination.write_text(json.dumps(report, indent=2), encoding="utf-8")
print(json.dumps(report, indent=2))
