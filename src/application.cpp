#define IMGUI_DEFINE_MATH_OPERATORS
#include "client_runtime.hpp"
#include "frame_clock.hpp"
#include "imgui.h"
#include "imgui_impl_glfw_gl2.h"
#include "imgui_internal.h"
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dwmapi.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include "composition_probe.hpp"
#include "launcher_ui.hpp"
#include "panel_renderer.hpp"
#include "text_audit.hpp"
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
namespace fs = std::filesystem;
namespace {
float fixedFrameTime = 0;
bool credentialScenario = false;
bool injectionScenario = false;
bool titleHoverScenario = false;
bool compositionScenario = false;
std::string chromeScenario;
bool chromeClick = false;
float chromeX = 0;
int inputFrame = 0;
std::vector<std::string> scenarioTrace;
} // namespace
void BeginUiFrame() {
  ImGuiIO &io = ImGui::GetIO();
  if (fixedFrameTime > 0)
    io.DeltaTime = fixedFrameTime;
  if (compositionScenario) {
    io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
    io.MouseDown[0] = false;
  }
  if (credentialScenario || injectionScenario || titleHoverScenario ||
      !chromeScenario.empty()) {
    io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
    io.MouseDown[0] = false;
    const int n = inputFrame++;
    if (!chromeScenario.empty()) {
      io.MousePos =
          chromeScenario == "minimize" ? ImVec2(750, 36) : ImVec2(782, 36);
      if (chromeX)
        io.MousePos.x = chromeX;
      io.MouseDown[0] = chromeClick && n == 2;
    } else if (titleHoverScenario) {
      io.MousePos = ImVec2(400, 225);
    } else if (injectionScenario) {
      if (n == 3 || n == 4) {
        io.MousePos = ImVec2(400, 278); // Already-injected row stays disabled.
        io.MouseDown[0] = n == 3;
      } else if (n == 7 || n == 8) {
        io.MousePos = ImVec2(400, 225);
        io.MouseDown[0] = n == 7;
      } else if (n == 155 || n == 156) {
        io.MousePos = ImVec2(340, 313); // Decline the simulated file cache.
        io.MouseDown[0] = n == 155;
      }
    } else if (n == 2 || n == 3) { // Login with credentials.
      io.MousePos = ImVec2(400, 348);
      io.MouseDown[0] = n == 2;
    } else if (n == 6 || n == 7 || n == 14 || n == 15) {
      io.MousePos = ImVec2(400, 320); // Disabled first, enabled after typing.
      io.MouseDown[0] = n == 6 || n == 14;
    } else if (n == 8 || n == 9) {
      io.MousePos = ImVec2(350, 201);
      io.MouseDown[0] = n == 8;
    } else if (n == 11 || n == 12) {
      io.MousePos = ImVec2(350, 247);
      io.MouseDown[0] = n == 11;
    } else if (n == 10) {
      io.AddInputCharactersUTF8("ui-test");
    } else if (n == 13) {
      io.AddInputCharactersUTF8("synthetic-test");
    }
  }
  ImGui::NewFrame();
}
[[noreturn]] void UiAssertion(const char *condition, const char *file,
                              int line) {
  std::fprintf(stderr, "ImGui assertion: %s (%s:%d)\n", condition, file, line);
  ExitProcess(91);
}
namespace {
bool headless = false;
bool desktopAlphaEnabled = false;
WNDPROC previousProc = nullptr;
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  if (msg == WM_NCHITTEST) {
    POINT p = {short(LOWORD(l)), short(HIWORD(l))};
    ScreenToClient(hwnd, &p);
    if (p.y < 60 && p.x < 720)
      return HTCAPTION;
  }
  return CallWindowProcW(previousProc, hwnd, msg, w, l);
}
void WindowStyle(HWND hwnd) {
  SetWindowLongW(hwnd, GWL_STYLE, GetWindowLongW(hwnd, GWL_STYLE) & 0xFFFEFFFF);
  // Per-pixel DWM alpha; content remains opaque through correct alpha blending.
  SetWindowLongW(hwnd, GWL_EXSTYLE,
                 GetWindowLongW(hwnd, GWL_EXSTYLE) &
                     ~(WS_EX_LAYERED | WS_EX_TRANSPARENT));
  BOOL composition = FALSE;
  if (FAILED(DwmIsCompositionEnabled(&composition)) || !composition)
    throw std::runtime_error("Desktop composition is unavailable");
  MARGINS margins = {-1, -1, -1, -1};
  const HRESULT frameResult = DwmExtendFrameIntoClientArea(hwnd, &margins);
  DWM_BLURBEHIND blur = {};
  blur.dwFlags = DWM_BB_ENABLE | DWM_BB_BLURREGION;
  blur.fEnable = TRUE;
  blur.hRgnBlur = CreateRectRgn(0, 0, -1, -1);
  const HRESULT alphaResult = DwmEnableBlurBehindWindow(hwnd, &blur);
  DeleteObject(blur.hRgnBlur);
  desktopAlphaEnabled = SUCCEEDED(frameResult) && SUCCEEDED(alphaResult);
  if (!desktopAlphaEnabled)
    throw std::runtime_error("Could not enable per-pixel desktop alpha");
  previousProc =
      (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)WindowProc);
  SetWindowPos(hwnd, nullptr, GetSystemMetrics(SM_CXSCREEN) / 2 - 400,
               GetSystemMetrics(SM_CYSCREEN) / 2 - 230, 0, 0, 0x225);
}
void SaveFrame(const fs::path &path, int width, int height) {
  std::vector<unsigned char> p(width * height * 4);
  glReadBuffer(GL_BACK);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_BGRA_EXT, GL_UNSIGNED_BYTE, p.data());
  BITMAPFILEHEADER f = {};
  f.bfType = 0x4D42;
  f.bfOffBits = sizeof(f) + sizeof(BITMAPINFOHEADER);
  f.bfSize = f.bfOffBits + DWORD(p.size());
  BITMAPINFOHEADER info = {};
  info.biSize = sizeof(info);
  info.biWidth = width;
  info.biHeight = height;
  info.biPlanes = 1;
  info.biBitCount = 32;
  info.biCompression = BI_RGB;
  std::ofstream out(path, std::ios::binary);
  out.write((char *)&f, sizeof(f));
  out.write((char *)&info, sizeof(info));
  out.write((char *)p.data(), p.size());
}
void Metrics(const fs::path &path, const vape::LauncherUI &ui) {
  auto *d = ImGui::GetDrawData();
  auto *ctx = ImGui::GetCurrentContext();
  GLint samples = 0;
  glGetIntegerv(0x80A9 /* GL_SAMPLES */, &samples);
  GLint sourceAlpha = 0, destinationAlpha = 0;
  glGetIntegerv(0x80CB /* GL_BLEND_SRC_ALPHA */, &sourceAlpha);
  glGetIntegerv(0x80CA /* GL_BLEND_DST_ALPHA */, &destinationAlpha);
  HWND hwnd = glfwGetWin32Window(glfwGetCurrentContext());
  const LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
  HRGN region = CreateRectRgn(0, 0, 0, 0);
  const int regionType = GetWindowRgn(hwnd, region);
  DeleteObject(region);
  std::ofstream o(path);
  o << "{\n  \"state\":\"" << vape::LauncherUI::PageName(ui.page)
    << "\",\n  \"imgui_version\":\"" << IMGUI_VERSION
    << "\",\n  \"sizeof_io\":" << sizeof(ImGuiIO)
    << ",\n  \"sizeof_style\":" << sizeof(ImGuiStyle)
    << ",\n  \"target_io\":5408,\n  \"target_style\":824,\n  \"font_count\":"
    << ImGui::GetIO().Fonts->Fonts.Size
    << ",\n  \"vertices\":" << d->TotalVtxCount
    << ",\n  \"indices\":" << d->TotalIdxCount
    << ",\n  \"draw_lists\":" << d->CmdListsCount
    << ",\n  \"msaa_samples\":" << samples << ",\n  \"anti_aliased_lines\":"
    << (ImGui::GetStyle().AntiAliasedLines ? "true" : "false")
    << ",\n  \"anti_aliased_fill\":"
    << (ImGui::GetStyle().AntiAliasedFill ? "true" : "false")
    << ",\n  \"desktop_alpha_enabled\":"
    << (desktopAlphaEnabled ? "true" : "false")
    << ",\n  \"alpha_blend_factors\":[" << sourceAlpha << ','
    << destinationAlpha << ']' << ",\n  \"click_through_window\":"
    << ((exStyle & WS_EX_TRANSPARENT) ? "true" : "false")
    << ",\n  \"custom_window_region\":"
    << (regionType != ERROR ? "true" : "false")
    << ",\n  \"close_requested\":" << (ui.close ? "true" : "false")
    << ",\n  \"minimize_requested\":" << (ui.minimize ? "true" : "false")
    << ",\n  \"test_injection\":" << (ui.testInjection ? "true" : "false")
    << ",\n  \"stage\":" << ui.stage << ",\n  \"progress\":" << ui.progress
    << ",\n  \"completion_active\":" << (ui.completionActive ? "true" : "false")
    << ",\n  \"completion_bar_width\":" << ui.completionBarWidth
    << ",\n  \"completion_panel_alpha\":" << ui.completionPanelAlpha
    << ",\n  \"completion_panel_offset\":" << ui.completionPanelOffset
    << ",\n  \"live_mode\":" << (ui.liveMode ? "true" : "false")
    << ",\n  \"chrome_hover\":[" << (ui.minimizeHovered ? "true" : "false")
    << "," << (ui.closeHovered ? "true" : "false") << "]"
    << ",\n  \"windows\":[";
  bool first = true;
  for (int i = 0; i < ctx->Windows.Size; ++i) {
    const ImGuiWindow *win = ctx->Windows[i];
    if (!win->Active)
      continue;
    if (!first)
      o << ",";
    first = false;
    o << "{\"name\":\"" << win->Name << "\",\"pos\":[" << win->Pos.x << ","
      << win->Pos.y << "],\"size\":[" << win->Size.x << "," << win->Size.y
      << "],\"vertex_count\":" << win->DrawList->VtxBuffer.Size;
    if (win->DrawList->VtxBuffer.Size) {
      ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
      for (const ImDrawVert &v : win->DrawList->VtxBuffer) {
        lo = ImMin(lo, v.pos);
        hi = ImMax(hi, v.pos);
      }
      o << ",\"vertex_bounds\":[" << lo.x << "," << lo.y << "," << hi.x << ","
        << hi.y << "]";
    }
    o << "}";
  }
  o << "],\n  \"username_length\":" << std::strlen(ui.username)
    << ",\n  \"password_length\":" << std::strlen(ui.password)
    << ",\n  \"scenario_trace\":[";
  for (size_t i = 0; i < scenarioTrace.size(); ++i) {
    if (i)
      o << ",";
    o << "\"" << scenarioTrace[i] << "\"";
  }
  auto quoted = [&](const std::string &s) {
    o << '"';
    for (unsigned char c : s) {
      if (c == '"' || c == '\\')
        o << '\\' << c;
      else if (c < 32)
        o << "\\u00" << "0123456789abcdef"[c >> 4]
          << "0123456789abcdef"[c & 15];
      else
        o << c;
    }
    o << '"';
  };
  o << "],\n  \"text_audit\":[";
  bool firstText = true;
  for (const auto &t : vape::GetTextAudit()) {
    if (!firstText)
      o << ',';
    firstText = false;
    o << "{\"text\":";
    quoted(t.text);
    o << ",\"window\":";
    quoted(t.window);
    o << ",\"bounds\":[" << t.bounds.x << ',' << t.bounds.y << ',' << t.bounds.z
      << ',' << t.bounds.w << "],\"clip\":[" << t.clip.x << ',' << t.clip.y
      << ',' << t.clip.z << ',' << t.clip.w
      << "],\"clipped\":" << (t.clipped ? "true" : "false")
      << ",\"clipped_x\":" << (t.clippedX ? "true" : "false")
      << ",\"clipped_y\":" << (t.clippedY ? "true" : "false")
      << ",\"scrollable_y\":" << (t.scrollableY ? "true" : "false")
      << ",\"input\":" << (t.input ? "true" : "false") << '}';
  }
  o << "]\n}\n";
}
int Run(int argc, char **argv) {
  vape::LauncherUI ui;
  std::string capture, metrics, compositionReport;
  int frames = 0;
  int completeAtFrame = 0;
  float fixed = 0;
  bool hidden = false, demo = false, testInjection = false,
       stateSpecified = false, layoutStress = false;
  bool scanOnly = false, forceLive = false;
  std::uint32_t injectPid = 0;
  std::uint32_t injectUiPid = 0;
  std::filesystem::path bridgeOverride;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto value = [&]() {
      return i + 1 < argc ? std::string(argv[++i]) : std::string();
    };
    if (a == "--state") {
      const std::string state = value();
      ui.page = vape::LauncherUI::ParsePage(state);
      stateSpecified = true;
      if (state == "injection")
        testInjection = true;
    } else if (a == "--capture")
      capture = value();
    else if (a == "--verify-composition")
      compositionReport = value();
    else if (a == "--metrics")
      metrics = value();
    else if (a == "--frames")
      frames = std::stoi(value());
    else if (a == "--complete-at-frame")
      completeAtFrame = std::stoi(value());
    else if (a == "--fixed-dt")
      fixed = std::stof(value());
    else if (a == "--stage")
      ui.stage = std::stoi(value());
    else if (a == "--elapsed")
      ui.elapsed = std::stod(value());
    else if (a == "--download")
      ui.download = std::stof(value());
    else if (a == "--hidden")
      hidden = true;
    else if (a == "--settled")
      ui.animate = false;
    else if (a == "--fallback")
      ui.fallback = true;
    else if (a == "--demo-games")
      demo = true;
    else if (a == "--test-injection")
      testInjection = true;
    else if (a == "--scan-clients")
      scanOnly = true;
    else if (a == "--live")
      forceLive = true;
    else if (a == "--inject")
      injectPid = std::stoul(value());
    else if (a == "--inject-ui")
      injectUiPid = std::stoul(value());
    else if (a == "--bridge")
      bridgeOverride = fs::u8path(value());
    else if (a == "--layout-stress")
      layoutStress = true;
    else if (a == "--browser-failed")
      ui.browserFailed = true;
    else if (a == "--browser-message")
      ui.browserMessage = value();
    else if (a == "--error")
      ui.error = value();
    else if (a == "--credential-error")
      ui.credentialError = value();
    else if (a == "--game-crashed")
      ui.gameCrashed = true;
    else if (a == "--scenario") {
      const std::string scenario = value();
      if (scenario == "credentials-roundtrip")
        credentialScenario = true;
      else if (scenario == "hover-game-title")
        titleHoverScenario = true;
      else if (scenario == "injection-roundtrip") {
        injectionScenario = true;
        testInjection = true;
      } else if (scenario == "hover-minimize")
        chromeScenario = "minimize";
      else if (scenario == "hover-close")
        chromeScenario = "close";
      else if (scenario == "click-minimize") {
        chromeScenario = "minimize";
        chromeClick = true;
      } else if (scenario == "click-close") {
        chromeScenario = "close";
        chromeClick = true;
      } else if (scenario == "click-seam-left" ||
                 scenario == "click-seam-right") {
        chromeScenario = scenario == "click-seam-left" ? "minimize" : "close";
        chromeX = scenario == "click-seam-left" ? 765.5f : 766.5f;
        chromeClick = true;
      } else
        throw std::runtime_error("Unknown input scenario");
    }
  }
  fixedFrameTime = fixed;
  if (!compositionReport.empty()) {
    compositionScenario = true;
    hidden = false;
    frames = 8;
    fixedFrameTime = .01f;
    ui.animate = false;
  }
  headless = hidden || compositionScenario;
  if (scanOnly) {
    vape::RuntimeSnapshot scan;
    scan.clients = vape::DiscoverClients(&scan.discovery);
    std::cout << vape::ClientsJson(scan) << std::endl;
    return 0;
  }
  const fs::path bridgePath =
      bridgeOverride.empty() ? fs::path{} : fs::absolute(bridgeOverride);
  std::unique_ptr<vape::ClientRuntime> runtime;
  const bool liveMode = forceLive || injectPid || injectUiPid ||
                        (!stateSpecified && !demo && !testInjection &&
                         !hidden && !compositionScenario && !layoutStress);
  if (liveMode) {
    runtime = std::make_unique<vape::ClientRuntime>(bridgePath);
    ui.liveMode = true;
    ui.page = vape::Page::NoGame;
    ui.loadClient = [&](int pid, std::string &error) {
      return runtime->Load(pid, error);
    };
  }
  if (injectPid || injectUiPid) {
    const auto selectedPid = injectPid ? injectPid : injectUiPid;
    headless = hidden || injectPid != 0;
    const auto discoveryDeadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool found = false;
    while (std::chrono::steady_clock::now() < discoveryDeadline) {
      const auto current = runtime->Snapshot();
      for (const auto &client : current.clients)
        found |= client.pid == selectedPid;
      if (found)
        break;
      Sleep(50);
    }
    std::string error;
    if (!found || !runtime->Load(selectedPid, error)) {
      std::cerr
          << (found ? error
                    : "The requested PID is not a detected Minecraft client.")
          << std::endl;
      return 6;
    }
    ui.BeginInjectionPreview();
    if (injectPid) {
      int lastStage = 0;
      const auto deadline =
          std::chrono::steady_clock::now() + std::chrono::seconds(425);
      while (std::chrono::steady_clock::now() < deadline) {
        const auto current = runtime->Snapshot();
        if (current.stage != lastStage) {
          lastStage = current.stage;
          std::cout << "stage=" << current.stage << std::endl;
        }
        if (current.phase == vape::LoadPhase::Succeeded) {
          std::cout << "NativeBridge.start completed; bridge="
                    << current.bridgePath.u8string();
          if (!current.bridgeSha256.empty())
            std::cout << "; sha256=" << current.bridgeSha256;
          std::cout << std::endl;
          return 0;
        }
        if (current.phase == vape::LoadPhase::Failed) {
          std::cerr << current.message;
          if (!current.bridgePath.empty())
            std::cerr << "\nBridge: " << current.bridgePath.u8string();
          std::cerr << "\nLogs: " << current.logDirectory.u8string()
                    << std::endl;
          return 7;
        }
        Sleep(50);
      }
      std::cerr << "The initialization observation timed out." << std::endl;
      return 8;
    }
  }
  if (demo)
    ui.games = {{"Minecraft 1.8.9", 12840, false},
                {"Minecraft 1.12.2", 15328, true}};
  if (testInjection) {
    const auto startPage = ui.page;
    ui.StartInjectionTest();
    if (stateSpecified && startPage == vape::Page::Loading)
      ui.BeginInjectionPreview();
  }
  if (layoutStress) {
    std::string message;
    for (int n = 0; n < 30; ++n)
      message += "A detailed message that must remain readable without moving "
                 "the actions outside the window. ";
    ui.error = ui.credentialError = ui.browserMessage = message;
    ui.cachePath = "C:\\";
    for (int n = 0; n < 20; ++n)
      ui.cachePath += "a-very-long-directory-name\\";
    ui.games = {{"Minecraft - a deliberately long process title that must end "
                 "with an ellipsis instead of a clipped glyph",
                 12840, false}};
  }

  // rasterization.
  SetProcessDPIAware();
  glfwSetErrorCallback([](int e, const char *d) {
    std::fprintf(stderr, "GLFW %d: %s\n", e, d);
  });
  if (!glfwInit())
    return 1;
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_COMPAT_PROFILE);
  glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
  glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  glfwWindowHint(GLFW_ALPHA_BITS, 8);
  glfwWindowHint(GLFW_SAMPLES, 4);
  GLFWwindow *window = glfwCreateWindow(824, 484, "Vape", nullptr, nullptr);
  if (!window) {
    glfwTerminate();
    return 2;
  }
  glfwMakeContextCurrent(window);
  glEnable(0x809D /* GL_MULTISAMPLE */);
  glDisable(GL_DITHER);
  glfwSwapInterval(hidden ? 0 : 1);
  if (!vape::InitRenderer()) {
    MessageBoxA(nullptr, "Could not compile the OpenGL 3.3 interface shaders.",
                "Vape UI", MB_ICONERROR);
    glfwDestroyWindow(window);
    glfwTerminate();
    return 3;
  }
  ImGui::CreateContext();
  IMGUI_CHECKVERSION();
  ImGui_ImplGlfwGL2_Init(window, true);
  if (!ui.Initialize())
    return 4;
  HWND hwnd = glfwGetWin32Window(window);
  WindowStyle(hwnd);
  std::unique_ptr<vape::CompositionProbe> probe;
  if (compositionScenario)
    probe = std::make_unique<vape::CompositionProbe>(
        hwnd, fs::path(compositionReport));
  if (!hidden)
    glfwShowWindow(window);
  int frame = 0;
  std::uint64_t handledOperation = 0;
  double last = glfwGetTime();
  while (!glfwWindowShouldClose(window) && !ui.close) {
    glfwPollEvents();
    double now = glfwGetTime();
    float dt =
        fixed > 0 ? fixed : float(std::max(.001, std::min(.1, now - last)));
    last = now;
    if (runtime && !ui.testInjection) {
      const auto state = runtime->Snapshot();
      ui.runtimeStatus = state.message;
      std::vector<vape::Game> detectedGames;
      for (const auto &client : state.clients)
        detectedGames.push_back({client.title, int(client.pid), client.loaded,
                                 client.jvmConfirmed &&
                                     client.architectureKnown &&
                                     client.architecture64});
      ui.ApplyDetectedClients(std::move(detectedGames));
      if (state.phase == vape::LoadPhase::Loading) {
        ui.stage = state.stage;
        ui.download = state.downloadProgress;
        ui.downloading = state.downloading;
      } else if (state.operation != handledOperation && state.operation) {
        handledOperation = state.operation;
        if (state.phase == vape::LoadPhase::Succeeded)
          ui.CompleteLoading(false);
        else if (state.phase == vape::LoadPhase::Failed) {
          ui.error = state.message + "\nLogs: " + state.logDirectory.u8string();
          ui.page = vape::Page::LoadError;
        }
      }
    }
    ImGui_ImplGlfwGL2_NewFrame();
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    glViewport(0, 0, width, height);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    vape::DrawBackground(width, height, ui.fallback);
    vape::BeginTextAudit(!metrics.empty() &&
                         (frame + 1 >= frames || ui.completionActive));
    if (completeAtFrame && frame + 1 == completeAtFrame)
      ui.CompleteLoading(false);
    ui.Draw(dt);
    if (credentialScenario || injectionScenario)
      scenarioTrace.push_back(vape::LauncherUI::PageName(ui.page));
    ImGui::Render();
    ImGui_ImplGlfwGL2_RenderDrawData(ImGui::GetDrawData());
    ++frame;
    if (probe) {
      glFinish();
      glfwSwapBuffers(window);
      probe->Observe(frame);
    }
    if ((frames > 0 && frame >= frames) || ui.close) {
      glFinish();
      if (!capture.empty())
        SaveFrame(capture, width, height);
      if (!metrics.empty())
        Metrics(metrics, ui);
      break;
    }
    if (!probe)
      glfwSwapBuffers(window);
    if (ui.minimize) {
      glfwIconifyWindow(window);
      ui.minimize = false;
    }
  }
  ui.Shutdown();
  ImGui_ImplGlfwGL2_Shutdown();
  ImGui::DestroyContext();
  vape::ShutdownRenderer();
  probe.reset();
  glfwDestroyWindow(window);
  glfwTerminate();
  return 0;
}
} // namespace
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
  try {
    return Run(__argc, __argv);
  } catch (const std::exception &e) {
    if (headless) {
      std::fprintf(stderr, "%s\n", e.what());
    } else {
      MessageBoxA(nullptr, e.what(), "Vape UI", MB_ICONERROR);
    }
    return 5;
  }
}
