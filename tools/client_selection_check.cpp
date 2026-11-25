#include "launcher_ui.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using vape::Game;
using vape::LauncherUI;
using vape::Page;

static void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
static LauncherUI LiveUi() {
  LauncherUI ui;
  ui.liveMode = true;
  ui.page = Page::NoGame;
  return ui;
}
int main() {
  try {
    const Game fresh{"Minecraft 1.8.9", 12340, false};
    const Game another{"Minecraft 1.12.2", 12341, false};
    const Game loaded{"Minecraft 1.8.9", 12340, true};
    const Game unsupported{"Minecraft 32-bit", 12342, false, false};
    std::vector<std::string> checks;
    {
      auto ui = LiveUi();
      int calls = 0;
      ui.loadClient = [&](int pid, std::string &) {
        Require(pid == fresh.pid, "Incorrect automatic target");
        ++calls;
        return true;
      };
      ui.ApplyDetectedClients({});
      Require(ui.page == Page::NoGame && calls == 0,
              "Empty scan starts a load");
      ui.ApplyDetectedClients({fresh});
      Require(ui.page == Page::Loading && calls == 1 && ui.stage == 1,
              "Single fresh client should skip selection");
      for (int frame = 0; frame < 100; ++frame)
        ui.ApplyDetectedClients({fresh});
      Require(calls == 1 && ui.page == Page::Loading,
              "Repeated scans duplicate automatic load");
      checks.push_back("one supported fresh client enters Loading without a "
                       "selection page; scans submit once");
    }
    {
      auto ui = LiveUi();
      int calls = 0;
      ui.loadClient = [&](int, std::string &) {
        ++calls;
        return true;
      };
      ui.ApplyDetectedClients({loaded});
      Require(
          ui.page == Page::SelectGame && ui.games.size() == 1 &&
              ui.games[0].injected && calls == 0,
          "Already loaded client should remain visible without loading again");
      checks.push_back("one already loaded client remains in the list");
    }
    {
      auto ui = LiveUi();
      int calls = 0;
      ui.loadClient = [&](int, std::string &) {
        ++calls;
        return true;
      };
      ui.ApplyDetectedClients({fresh, another});
      Require(ui.page == Page::SelectGame && ui.games.size() == 2 && calls == 0,
              "Multiple supported clients need a chooser");
      ui.ApplyDetectedClients({loaded, another});
      Require(ui.page == Page::SelectGame && calls == 0,
              "One unloaded client among multiple clients should not be "
              "selected automatically");
      ui.ApplyDetectedClients({another});
      Require(ui.page == Page::Loading && calls == 1,
              "Multiple-to-one transition did not start loading");
      checks.push_back("multiple supported clients retain selection, including "
                       "mixed loaded states; reducing to one starts loading");
    }
    {
      auto ui = LiveUi();
      int calls = 0;
      ui.loadClient = [&](int pid, std::string &) {
        Require(pid == fresh.pid, "Unsupported target selected");
        ++calls;
        return true;
      };
      ui.ApplyDetectedClients({unsupported});
      Require(ui.page == Page::NoGame && ui.games.empty() && calls == 0,
              "Unsupported client counted as eligible");
      ui.ApplyDetectedClients({unsupported, fresh});
      Require(ui.page == Page::Loading && ui.games.size() == 1 && calls == 1,
              "Unsupported client blocked unique eligible client");
      checks.push_back("unsupported or unconfirmed clients do not count "
                       "towards automatic selection");
    }
    {
      auto ui = LiveUi();
      int calls = 0;
      ui.loadClient = [&](int, std::string &error) {
        ++calls;
        error = "Fixture exited";
        return false;
      };
      ui.ApplyDetectedClients({fresh});
      Require(ui.page == Page::LoadError && ui.error == "Fixture exited" &&
                  calls == 1,
              "Automatic submission failure did not show its diagnostic");
      for (int frame = 0; frame < 100; ++frame)
        ui.ApplyDetectedClients({fresh});
      Require(calls == 1 && ui.page == Page::LoadError,
              "Failed submission entered an automatic retry loop");
      checks.push_back("automatic submission errors remain on the error page "
                       "without repeated attempts");
    }
    for (const auto page : {Page::Loading, Page::LoadError, Page::Finished}) {
      auto ui = LiveUi();
      ui.page = page;
      int calls = 0;
      ui.loadClient = [&](int, std::string &) {
        ++calls;
        return true;
      };
      ui.ApplyDetectedClients({fresh});
      Require(ui.page == page && calls == 0,
              "Background scans interrupted an active page");
    }
    {
      auto ui = LiveUi();
      ui.liveMode = false;
      int calls = 0;
      ui.loadClient = [&](int, std::string &) {
        ++calls;
        return true;
      };
      ui.ApplyDetectedClients({fresh});
      Require(ui.page == Page::SelectGame && calls == 0,
              "Static preview triggered a real load");
      checks.push_back("active pages and static previews never trigger "
                       "automatic submissions");
    }
    std::cout << "{\"status\":\"passed\",\"checks\":[";
    for (std::size_t index = 0; index < checks.size(); ++index) {
      if (index)
        std::cout << ',';
      std::cout << '"' << checks[index] << '"';
    }
    std::cout << "],\"game_process_modified\":false}" << std::endl;
  } catch (const std::exception &error) {
    std::cerr << error.what() << std::endl;
    return 1;
  }
}
