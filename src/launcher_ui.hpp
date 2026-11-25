#pragma once
#include "imgui.h"
#include <functional>
#include <string>
#include <vector>
namespace vape {
enum class Page {
  Login,
  Credentials,
  Browser,
  NoGame,
  SelectGame,
  Loading,
  Cache,
  Finished,
  Error,
  LoadError,
  Outdated
};
struct Game {
  std::string title;
  int pid;
  bool injected = false;
  bool supported = true;
};
struct LauncherUI {
  Page page = Page::Login;
  std::vector<Game> games;
  std::function<bool(int, std::string &)> loadClient;
  std::string runtimeStatus;
  bool liveMode = false;
  int stage = 12;
  float download = .4f;
  bool downloading = false;
  double elapsed = 0;
  bool close = false, minimize = false, fallback = false, animate = true,
       browserFailed = false;
  int browserError = 2;
  bool gameCrashed = false;
  bool testInjection = false, minimizeHovered = false, closeHovered = false;
  double injectionClock = 0;
  bool completionActive = false;
  double completionElapsed = 0;
  float completionPanelAlpha = 1, completionPanelOffset = 0,
        completionBarWidth = 240;
  static constexpr double CompletionFillDuration = .08;
  static constexpr double CompletionCollapseDuration = .45;
  static constexpr double CompletionRevealDuration = .25;
  std::string browserMessage;
  std::string error = "Error received";
  std::string cachePath = "%APPDATA%\\.vapeclient\\";
  char username[50] = {}, password[256] = {};
  double logoValue = 0, logoClock = 0;
  bool logoActive = false, logoDirection = false, logoPrevious = false,
       reopenHovered = false, cancelHovered = false, backHovered = false;
  float logoSlide = 0, progress = .05f, dots[4] = {};
  int activeDot = 0;
  double dotClock = 0;
  std::string credentialError;
  ImFont *regular[21] = {};
  ImFont *bold[21] = {};
  unsigned textures[8] = {};
  bool Initialize();
  void Shutdown();
  void Draw(float delta);
  void StartInjectionTest();
  void BeginInjectionPreview();
  void ApplyDetectedClients(std::vector<Game> detectedGames);
  void CompleteLoading(bool showCache = false);
  void AdvanceCompletion(float delta);
  static Page ParsePage(const std::string &name);
  static const char *PageName(Page page);

private:
  Page completionTargetPage = Page::Finished;
  float completionStartingProgress = 1;
  void Font(int size, bool semibold);
  void Texture(const char *name, ImVec2 p, ImVec2 size,
               ImU32 tint = 0xFFFFFFFF);
  void Login();
  void Credentials();
  void Browser(float dt);
  void GameSelection();
  void Loading();
  void Error(bool detailed);
  void Outdated();
  void Chrome();
};
} // namespace vape
