#include "launcher_ui.hpp"
#include <algorithm>
#include <utility>

namespace vape {
void LauncherUI::ApplyDetectedClients(std::vector<Game> detectedGames) {
  detectedGames.erase(
      std::remove_if(detectedGames.begin(), detectedGames.end(),
                     [](const Game &game) { return !game.supported; }),
      detectedGames.end());
  games = std::move(detectedGames);
  if (page != Page::NoGame && page != Page::SelectGame)
    return;
  if (liveMode && games.size() == 1 && !games.front().injected && loadClient) {
    std::string loadError;
    if (loadClient(games.front().pid, loadError))
      BeginInjectionPreview();
    else {
      error = std::move(loadError);
      page = Page::LoadError;
    }
    return;
  }
  page = games.empty() ? Page::NoGame : Page::SelectGame;
}

void LauncherUI::BeginInjectionPreview() {
  completionActive = false;
  completionElapsed = 0;
  completionPanelAlpha = 1;
  completionPanelOffset = 0;
  completionBarWidth = 240;
  page = Page::Loading;
  injectionClock = 0;
  elapsed = 0;
  stage = 1;
  download = 0;
  downloading = false;
  progress = .05f;
}
} // namespace vape
