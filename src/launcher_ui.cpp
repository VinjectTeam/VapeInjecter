
#define IMGUI_DEFINE_MATH_OPERATORS
#include "launcher_ui.hpp"
#include "imgui_internal.h"
#include "text_input.hpp"
#include "ui_assets.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace vape {
namespace {
const ImVec4 green(.019f, .52f, .41f, 1), white(1, 1, 1, 1),
    grey(.49f, .49f, .49f, 1);

// the actual child clip instead of cutting their first/last glyphs in half.
void CenteredText(const char *text, const char *end = nullptr) {
  ImGuiWindow *window = ImGui::GetCurrentWindow();
  if (window->SkipItems)
    return;
  if (!end)
    end = text + std::strlen(text);
  const ImVec2 origin(window->DC.CursorPos.x,
                      window->DC.CursorPos.y +
                          window->DC.CurrentLineTextBaseOffset);
  const float height = ImGui::GetTextLineHeight();
  const ImRect clip = window->ClipRect;
  const float width = ImMax(1.f, ImMin(window->Size.x, clip.GetWidth()) - 4);
  const float center = (clip.Min.x + clip.Max.x) * .5f;
  ImVec2 size(0, 0);
  const char *line = text;
  while (line < end) {
    const char *newline = (const char *)std::memchr(line, '\n', end - line);
    const char *paragraphEnd = newline ? newline : end;
    const char *lineEnd = paragraphEnd;
    if (ImGui::CalcTextSize(line, paragraphEnd, false).x > width) {
      lineEnd = ImGui::GetFont()->CalcWordWrapPositionA(
          ImGui::GetFontSize() / ImGui::GetFont()->FontSize, line, paragraphEnd,
          width);
      if (lineEnd == line) {
        unsigned int c;
        lineEnd += ImTextCharFromUtf8(&c, line, paragraphEnd);
      }
    }
    const char *drawEnd = lineEnd;
    while (drawEnd > line && (drawEnd[-1] == ' ' || drawEnd[-1] == '\t'))
      --drawEnd;
    const ImVec2 lineSize = ImGui::CalcTextSize(line, drawEnd, false);
    size.x = ImMax(size.x, lineSize.x);
    ImGui::RenderText(ImVec2(center - lineSize.x * .5f, origin.y + size.y),
                      line, drawEnd, false);
    size.y += height;
    if (lineEnd == paragraphEnd)
      line = newline ? newline + 1 : end;
    else {
      line = lineEnd;
      while (line < paragraphEnd && (*line == ' ' || *line == '\t'))
        ++line;
    }
  }
  const ImRect itemBounds(origin, origin + size);
  ImGui::ItemSize(itemBounds);
  ImGui::ItemAdd(itemBounds, 0);
}
void CenteredTextViewport(const char *text, float maxHeight) {
  const float width = ImGui::GetContentRegionAvail().x;
  const float height =
      ImGui::CalcTextSize(text, nullptr, false, ImMax(1.f, width - 20)).y;
  if (height <= maxHeight)
    CenteredText(text);
  else {
    ImGui::BeginChild("message_scroll", ImVec2(width, maxHeight), false);
    CenteredText(text);
    ImGui::EndChild();
  }
}
std::string FitLabel(const char *text, float width) {
  std::string result(text);
  if (ImGui::CalcTextSize(text, nullptr, false).x <= width)
    return result;
  while (!result.empty() &&
         ImGui::CalcTextSize((result + "...").c_str(), nullptr, false).x >
             width) {
    size_t n = result.size() - 1;
    while (n && (static_cast<unsigned char>(result[n]) & 0xC0) == 0x80)
      --n;
    result.resize(n);
  }
  return result + "...";
}

// at that cursor position plus the requested width (see the xmm0 call arg).
void InsetWrappedText(const char *text, float width, float maxHeight = 0) {
  const ImGuiWindow *window = ImGui::GetCurrentWindow();
  const float available = ImMin(window->Size.x, window->ClipRect.GetWidth());
  width = ImMin(width, ImMax(1.f, available - 4));
  const float x = ImGui::GetCursorPosX();
  const float left = ImMax(x, window->ClipRect.Min.x - window->Pos.x +
                                  (available - width) * .5f);
  ImGui::SetCursorPosX(left);
  const float height = ImGui::CalcTextSize(text, nullptr, false, width).y;
  if (maxHeight > 0 && height > maxHeight) {
    ImGui::BeginChild("wrapped_message_scroll", ImVec2(width, maxHeight),
                      false);
    ImGui::SetCursorPosX(2);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() +
                           ImMax(1.f, ImGui::GetContentRegionAvail().x - 4));
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    return;
  }
  ImGui::PushTextWrapPos(left + width);
  ImGui::TextUnformatted(text);
  ImGui::PopTextWrapPos();
}
void Primary() {
  ImGui::PushStyleColor(ImGuiCol_Button, green);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                        green - ImVec4(.1f, .1f, .1f, 0));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                        green - ImVec4(.15f, .15f, .15f, 0));
  ImGui::PushStyleColor(ImGuiCol_Text, white);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);
}
void EndPrimary() {
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(4);
}
void BeginAt(const char *controlId, float x, float y, ImVec2 size) {
  ImGui::SetCursorPos(ImVec2(x, y));
  ImGui::BeginChild(controlId, size, false, 0);
}
void Capsule(ImDrawList *drawList, ImVec2 a, ImVec2 b, ImU32 col, int ends = 15,
             int segments = 32) {
  if (!(col & IM_COL32_A_MASK) || b.x <= a.x)
    return;
  float r = (b.y - a.y) * .5f;
  ImVec2 c = a + ImVec2(r, r);
  if (b.x - a.x == b.y - a.y) {
    drawList->AddCircleFilled(c, r, col, segments);
    return;
  }
  drawList->PathClear();
  if (ends == 15 || ends == 5)
    drawList->PathArcTo(c, r, IM_PI * .5f, IM_PI * 1.5f, segments);
  else {
    drawList->PathLineTo(ImVec2(a.x, b.y));
    drawList->PathLineTo(a);
  }
  if (ends == 15 || ends == 10)
    drawList->PathArcTo(ImVec2(b.x - r, c.y), r, IM_PI * 1.5f, IM_PI * 2.5f,
                        segments);
  else {
    drawList->PathLineTo(ImVec2(b.x, a.y));
    drawList->PathLineTo(b);
  }
  drawList->PathFillConvex(col);
}
} // namespace
bool LauncherUI::Initialize() {
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;

  const int sizes[] = {8, 10, 12, 12, 13, 14, 14, 15, 16, 16, 18, 18, 20};
  const bool weights[] = {0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 0};
  for (int i = 0; i < 13; ++i) {
    ImFontConfig c;
    c.FontDataOwnedByAtlas = false;
    c.OversampleH = 3;
    c.OversampleV = 3;
    const auto *data = weights[i] ? ui_assets::semibold : ui_assets::regular;
    int bytes =
        weights[i] ? sizeof(ui_assets::semibold) : sizeof(ui_assets::regular);
    ImFont *f =
        io.Fonts->AddFontFromMemoryTTF((void *)data, bytes, float(sizes[i]), &c,
                                       io.Fonts->GetGlyphRangesDefault());
    if (!f)
      return false;
    (weights[i] ? bold : regular)[sizes[i]] = f;
  }
  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  style.AntiAliasedLines = true;
  style.AntiAliasedFill = true;
  style.CurveTessellationTol = .25f;
  for (unsigned i = 0; i < 8; ++i) {
    const auto &image = ui_assets::images[i];
    glGenTextures(1, &textures[i]);
    glBindTexture(GL_TEXTURE_2D, textures[i]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image.rgba);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  return true;
}
void LauncherUI::Shutdown() { glDeleteTextures(8, textures); }
void LauncherUI::Font(int size, bool semibold) {
  ImFont *f = (semibold ? bold : regular)[size];
  IM_ASSERT(f);
  ImGui::PushFont(f);
}
void LauncherUI::Texture(const char *name, ImVec2 p, ImVec2 size, ImU32 tint) {
  for (unsigned i = 0; i < 8; ++i)
    if (!std::strcmp(ui_assets::images[i].name, name)) {
      ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)textures[i],
                                           p, p + size, ImVec2(0, 0),
                                           ImVec2(1, 1), tint);
      return;
    }
}

// retained.
void LauncherUI::Login() {
  BeginAt("login_default", 266, 185, ImVec2(268, 0));
  Font(14, true);
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.82f, .85f, .90f, 1));
  CenteredText("Sign in to continue");
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::Dummy(ImVec2(0, 20));
  ImGui::EndChild();
  BeginAt("login_default_btn", 240, 230, ImVec2(320, 0));
  auto *window = ImGui::GetCurrentWindow();
  float x = (window->Size.x - 220.f) * .5f;
  Primary();
  Font(12, true);
  ImGui::SetCursorPosX(x);
  if (ImGui::Button("Login with browser", ImVec2(220, 34))) {
    page = Page::Browser;
    elapsed = 0;
  }
  ImGui::PopFont();
  EndPrimary();
  ImGui::Dummy(ImVec2(0, 14));
  Font(12, true);
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.78f, .80f, .84f, 1));
  float y = window->DC.CursorPos.y + 7;
  float lineStartX = window->Pos.x + x;
  auto *drawList = window->DrawList;
  drawList->AddLine(ImVec2(lineStartX, y), ImVec2(lineStartX + 96, y),
                    0xFF292A2D, 1);
  drawList->AddLine(ImVec2(lineStartX + 124, y), ImVec2(lineStartX + 220, y),
                    0xFF292A2D, 1);
  ImGui::SetCursorPosX(x + (220 - ImGui::CalcTextSize("or").x) * .5f);
  ImGui::Text("or");
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::Dummy(ImVec2(0, 14));
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.67f, .74f, .85f, 1));
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, .02f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, .06f));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, .08f));
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, .1f));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);
  Font(12, true);
  ImGui::SetCursorPosX(x);
  if (ImGui::Button("Login with credentials", ImVec2(220, 32)))
    page = Page::Credentials;
  ImGui::PopFont();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(5);
  ImGui::EndChild();
}

// deltas.
void LauncherUI::Credentials() {
  BeginAt("login_creds", 266, 171, ImVec2(268, 0));
  Font(14, false);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16, 10));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(16, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.f);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, .07f));
  ImGui::PushStyleColor(ImGuiCol_Text, grey);
  DrawTextInput("Username / email", "username", username, 50, ImVec2(268, 36));
  ImGui::Dummy(ImVec2(0, 4));
  bool enter = DrawTextInput("Password", "pass", password, 256, ImVec2(268, 36),
                             ImGuiInputTextFlags(0x8028));
  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(4);
  ImGui::PopFont();
  ImGui::Dummy(ImVec2(0, 28));
  ImGui::EndChild();
  BeginAt("login_creds_btn", 240, 290, ImVec2(320, 0));
  bool disabled = !username[0] || !password[0];
  ImVec4 base = disabled ? ImVec4(.2f, .2f, .2f, 1) : green;
  ImGui::PushStyleColor(ImGuiCol_Button, base);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                        disabled ? base : base - ImVec4(.1f, .1f, .1f, 0));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                        disabled ? base : base - ImVec4(.15f, .15f, .15f, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);
  ImGui::PushStyleColor(ImGuiCol_Text, disabled ? grey : white);
  Font(12, true);
  bool submit = false;
  if (!credentialError.empty()) {
    Font(14, false);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.8f, .2f, .2f, 1));
    CenteredTextViewport(credentialError.c_str(), 96);
    ImGui::PopStyleColor();
    ImGui::PopFont();
  } else {
    ImGui::SetCursorPosX(104);
    submit = ImGui::Button("Login", ImVec2(112, 36)) || enter;
  }
  if (!disabled)
    credentialError.clear();
  ImGui::PopFont();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(4);
  ImGui::Dummy(ImVec2(0, 20));
  ImGui::PushStyleColor(ImGuiCol_Text, backHovered
                                           ? ImVec4(.31f, .55f, .89f, 1)
                                           : ImVec4(.18f, .47f, .89f, 1));
  for (int n = 0; n < 3; ++n)
    ImGui::PushStyleColor(ImGuiCol_Button + n, ImVec4(0, 0, 0, 0));
  Font(12, true);
  ImGui::SetCursorPosX(135);
  if (ImGui::Button("Back", ImVec2(50, 25)))
    page = Page::Login;
  backHovered = ImGui::IsItemHovered();
  ImGui::PopFont();
  ImGui::PopStyleColor(4);
  ImGui::Dummy(ImVec2(0, 5));
  if (submit && !disabled) {
    page = Page::NoGame;
    std::memset(password, 0, sizeof(password));
  }
  ImGui::EndChild();
}

// binary.
void LauncherUI::Browser(float dt) {
  ImGui::SetCursorPos(ImVec2(266, 54));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.89f, .93f, .98f, 1));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.f);
  ImGui::BeginChild("login", ImVec2(268, 352), false);
  Texture("MASK_TOP_TEXTURE", ImVec2(276, 54), ImVec2(268, 210));
  Texture("MASK_BOTTOM_TEXTURE", ImVec2(276, 372), ImVec2(91, 46));
  ImGui::Dummy(ImVec2(34, 0));
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1, 0, 0, 0));
  ImGui::BeginChild("login2", ImVec2(190, 352), false);
  ImGui::Dummy(ImVec2(0, 44));
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 1));
  Font(16, true);
  CenteredText("Logging in");
  ImGui::PopFont();
  Texture("RECT_TEXTURE", ImVec2(376, 170), ImVec2(80, 80));
  dotClock += dt;
  if (dotClock >= .020) {
    dotClock = 0;
    for (int i = 0; i < 4; ++i) {
      dots[i] += i == activeDot ? .15f : -.075f;
      if (dots[i] > 1) {
        ++activeDot;
        dots[i] = 1;
        if (activeDot > 3)
          activeDot = 0;
      }
      dots[i] = std::max(0.f, dots[i]);
    }
  }
  ImVec2 dotPositions[4] = {ImVec2(400, 194), ImVec2(418, 194),
                            ImVec2(418, 212), ImVec2(400, 212)};
  for (int i = 0; i < 4; ++i)
    ImGui::GetWindowDrawList()->AddRectFilled(
        dotPositions[i], dotPositions[i] + ImVec2(12, 12),
        ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, dots[i])), 2.f);
  ImGui::Dummy(ImVec2(0, 140));
  // Reserve a bounded message area so a long response cannot move the
  // Re-open/Cancel actions or the status hints outside the 352px card.
  ImGui::SetCursorPos(ImVec2(0, 208));
  ImGui::BeginChild("browser_message", ImVec2(190, 40), false);
  Font(12, true);
  if (browserMessage.empty())
    CenteredText("Follow the directions\nin your browser to continue");
  else {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.75f, 0, 0, 1));
    InsetWrappedText(browserMessage.c_str(), 176.f);
    ImGui::PopStyleColor();
  }
  ImGui::PopFont();
  ImGui::EndChild();
  ImGui::SetCursorPos(ImVec2(0, 252));
  Font(12, true);
  for (int i = 0; i < 3; ++i)
    ImGui::PushStyleColor(ImGuiCol_Button + i, ImVec4(0, 0, 0, 0));
  ImGui::Dummy(ImVec2(34, 0));
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Text, reopenHovered
                                           ? ImVec4(.31f, .55f, .89f, 1)
                                           : ImVec4(.18f, .47f, .89f, 1));
  if (ImGui::Button("Re-open", ImVec2(50, 25))) {
    elapsed = 0;
    browserFailed = false;
  }
  reopenHovered = ImGui::IsItemHovered();
  ImGui::PopStyleColor();
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Text, cancelHovered ? ImVec4(1, 0, 0, 1)
                                                     : ImVec4(.8f, 0, 0, 1));
  if (ImGui::Button("Cancel", ImVec2(50, 25)))
    page = Page::Login;
  cancelHovered = ImGui::IsItemHovered();
  ImGui::PopStyleColor();
  if (browserFailed) {
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.75f, 0, 0, 1));
    CenteredText("Could not open browser automatically");
    char message[64];
    std::snprintf(message, sizeof(message), "System error: %ld",
                  long(browserError));
    CenteredText(message);
    CenteredText("Use Re-open to try again");
    ImGui::PopStyleColor();
  } else if (elapsed > 12) {
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.67f, .4f, 0, 1));
    CenteredText("Browser did not appear?");
    CenteredText("Use Re-open to try again");
    ImGui::PopStyleColor();
  }
  ImGui::PopFont();
  ImGui::PopStyleColor(3);
  ImGui::PopStyleColor();
  ImGui::EndChild();
  ImGui::PopStyleColor();
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}

void LauncherUI::GameSelection() {
  bool empty = page == Page::NoGame || games.empty();
  Font(15, false);
  ImGui::PushStyleColor(ImGuiCol_Text, grey);
  if (empty) {
    BeginAt("findmc", 280, 230, ImVec2(300, 0));
    ImGui::RenderTextClipped(ImVec2(295, 240), ImVec2(510, 272),
                             "No Minecraft found", nullptr, nullptr,
                             ImVec2(.5f, 0));
    ImGui::RenderTextClipped(ImVec2(295, 255), ImVec2(510, 287),
                             "Open Minecraft to continue", nullptr, nullptr,
                             ImVec2(.5f, 0));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::EndChild();
    return;
  }
  float slide = 80 * logoSlide;
  BeginAt("findmc2", 280, 210 - slide, ImVec2(300, 0));
  ImGui::RenderTextClipped(ImVec2(300, 220 - slide), ImVec2(515, 252 - slide),
                           "Select a Minecraft to use", nullptr, nullptr,
                           ImVec2(.5f, 0));
  ImGui::RenderTextClipped(ImVec2(300, 235 - slide), ImVec2(515, 267 - slide),
                           "Make sure game is fully loaded first", nullptr,
                           nullptr, ImVec2(.5f, 0));
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::EndChild();
  BeginAt("findmc3", 310, 270 - slide, ImVec2(320, 0));
  for (const auto &game : games) {
    char controlId[32], subtitle[64];
    std::snprintf(controlId, sizeof(controlId), "b%d", game.pid);
    std::snprintf(subtitle, sizeof(subtitle),
                  game.injected ? (liveMode ? "Already Loaded [%i]"
                                            : "Already Injected [%i]")
                                : "PID %i",
                  game.pid);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(.23f, .23f, .25f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.25f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);
    ImVec4 normal(.15f, .15f, .16f, 1);
    ImGui::PushStyleColor(ImGuiCol_Button, normal);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          game.injected ? normal
                                        : ImVec4(.71f, .8f, .8f, .12f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                          game.injected ? normal
                                        : ImVec4(.71f, .8f, .8f, .08f));
    ImGui::PushStyleColor(ImGuiCol_Text, white);
    Font(16, false);
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    ImGuiID item = window->GetID(controlId);
    const std::string title = FitLabel(game.title.c_str(), 156);
    ImVec2 label = ImGui::CalcTextSize(title.c_str(), nullptr, false);
    Font(14, false);
    ImVec2 secondary = ImGui::CalcTextSize(subtitle, nullptr, true);
    ImGui::PopFont();
    label.y += ImGui::GetStyle().FramePadding.y + secondary.y;
    ImVec2 size = ImGui::CalcItemSize(
        ImVec2(160, 0), label.x + ImGui::GetStyle().FramePadding.x * 2,
        label.y + ImGui::GetStyle().FramePadding.y * 2);
    ImRect itemBounds(window->DC.CursorPos, window->DC.CursorPos + size);
    ImGui::ItemSize(size, ImGui::GetStyle().FramePadding.y);
    if (ImGui::ItemAdd(itemBounds, item)) {
      bool hover, held;
      bool clicked = ImGui::ButtonBehavior(
          itemBounds, item, &hover, &held,
          (window->DC.ItemFlags & ImGuiItemFlags_ButtonRepeat)
              ? ImGuiButtonFlags_Repeat
              : 0);
      ImGui::RenderNavHighlight(itemBounds, item);
      ImGui::RenderFrame(itemBounds.Min, itemBounds.Max,
                         ImGui::GetColorU32(held && hover
                                                ? ImGuiCol_ButtonActive
                                            : hover ? ImGuiCol_ButtonHovered
                                                    : ImGuiCol_Button),
                         true, ImGui::GetStyle().FrameRounding);
      ImVec2 padding = ImGui::GetStyle().FramePadding;
      ImGui::RenderTextClipped(
          itemBounds.Min + padding, itemBounds.Max - padding, title.c_str(),
          nullptr, &label, ImGui::GetStyle().ButtonTextAlign, &itemBounds);
      ImGui::PushStyleColor(ImGuiCol_Text,
                            game.injected ? ImVec4(1, .1f, .1f, 1) : grey);
      Font(14, false);
      ImGui::RenderTextClipped(
          itemBounds.Min + padding + ImVec2(0, secondary.y),
          itemBounds.Max - padding, subtitle, nullptr, &secondary,
          ImGui::GetStyle().ButtonTextAlign, &itemBounds);
      ImGui::PopFont();
      ImGui::PopStyleColor();
      if (hover && title != game.title) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(320);
        ImGui::TextUnformatted(game.title.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        ImGui::PopStyleVar();
      }
      if (clicked && !game.injected) {
        if (testInjection)
          BeginInjectionPreview();
        else if (loadClient) {
          std::string loadError;
          if (loadClient(game.pid, loadError))
            BeginInjectionPreview();
          else {
            error = loadError;
            page = Page::LoadError;
          }
        } else {
          page = Page::Loading;
          elapsed = 0;
        }
      }
    }
    ImGui::PopFont();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(5);
  }
  ImGui::EndChild();
}

// branches.
void LauncherUI::Loading() {
  if (close && page == Page::Finished)
    return;
  const bool revealing =
      completionActive && completionTargetPage == Page::Cache &&
      completionElapsed >= CompletionFillDuration + CompletionCollapseDuration;
  bool done = page == Page::Finished || page == Page::Cache || revealing;
  bool cache =
      page == Page::Cache || (revealing && completionTargetPage == Page::Cache);
  if (!done) {
    float target = std::min(1.f, std::max(.05f, stage / 29.f));
    if (!completionActive && target > progress) {
      const float dt = ImGui::GetIO().DeltaTime;
      progress += (target - progress) * (1 - std::exp(-dt * 4));
    }
    auto *drawList = ImGui::GetWindowDrawList();
    ImVec2 p(292, 265), size(240, 6);
    if (completionActive) {
      size.x = completionBarWidth;
      size.y = std::min(6.f, completionBarWidth);
      p.x += (240 - size.x) * .5f;
      p.y += (6 - size.y) * .5f;
    }
    if (size.x > 0) {
      Capsule(drawList, p, p + size, 0xFF141414);
      Capsule(drawList, p, p + size * ImVec2(progress, 1),
              ImGui::ColorConvertFloat4ToU32(ImVec4(.01f, .4f, .31f, 1)));
    }
    if (!completionActive && (downloading || elapsed > 3) && download > 0 &&
        download < 1) {
      p.y += 20;
      Capsule(drawList, p, p + size, 0xFF141414);
      Capsule(drawList, p, p + size * ImVec2(std::max(.05f, download), 1),
              ImGui::ColorConvertFloat4ToU32(ImVec4(.01f, .4f, .31f, 1)));
    }
  }
  if (done) {
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,
                        ImGui::GetStyle().Alpha *
                            (revealing ? completionPanelAlpha : 1.f));
    BeginAt("btn", 240, 220 + (revealing ? completionPanelOffset : 0.f),
            ImVec2(320, 0));
    Font(14, false);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, .8f));
    if (cache) {
      Font(12, true);
      ImGui::PushStyleColor(ImGuiCol_Text, white);
      CenteredText(
          "Would you like to cache local files for faster loading time?");
      ImGui::PopStyleColor();
      ImGui::PopFont();
      Font(12, false);
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.8f, .8f, .8f, .8f));
      CenteredText("Files will be stored in");
      CenteredTextViewport(cachePath.c_str(), 80);
      ImGui::PopStyleColor();
      ImGui::PopFont();
      ImGui::Spacing();
      Primary();
      ImGui::Dummy(ImVec2(0, 10));
      if (ImGui::Button("Yes", ImVec2(56, 30)) && !completionActive)
        page = Page::Finished;
      ImGui::SameLine(0, 4);
      if (ImGui::Button("No", ImVec2(56, 30)) && !completionActive)
        page = Page::Finished;
      EndPrimary();
    } else {
      CenteredText("Vape has finished loading");
      CenteredText("Press RIGHT SHIFT(Default) while in game to open the GUI");
      ImGui::Spacing();
      Primary();
      ImGui::Dummy(ImVec2(0, 10));
      if (ImGui::Button("Close Window", ImVec2(112, 36)) && !completionActive)
        close = true;
      EndPrimary();
    }
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
  }
  BeginAt("issue", 40, 362, ImVec2(0, 0));
  if (elapsed > 5 && !done && !completionActive) {
    Font(12, true);
    ImGui::PushStyleColor(ImGuiCol_Text, white);
    ImGui::Text("Stage %i/%i", stage, 30);
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }
  if (elapsed > 10 && !done && !completionActive) {
    Font(12, false);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, .4f));
    ImGui::Text("It is taking abnormally long to load this stage\nContact "
                "support for assistance");
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }
  ImGui::EndChild();
}
void LauncherUI::Error(bool detailed) {
  BeginAt("err", detailed ? 270.f : 220.f, detailed ? 220.f : 228.f,
          detailed ? ImVec2(320, 0) : ImVec2(360, 170));
  if (!detailed) {
    Font(12, true);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.8f, .2f, .2f, 1));
    InsetWrappedText(error.c_str(), 336.f, 96);
    ImGui::NewLine();
    Primary();
    Font(14, false);
    ImGui::Dummy(ImVec2(0, 8));
    ImGui::SetCursorPosX(124);
    ImGui::Button("Contact", ImVec2(112, 36));
    ImGui::PopFont();
    EndPrimary();
    ImGui::PopStyleColor();
    ImGui::PopFont();
  } else {
    Primary();
    Font(14, false);
    if (gameCrashed)
      ImGui::Text("Game crash detected");
    else if (stage >= 30)
      ImGui::Text("Error received");
    else
      ImGui::Text("Error while loading. Stage %i", stage);
    ImGui::Button("Contact", ImVec2(112, 36));
    ImGui::SameLine(0, 10);
    if (ImGui::Button("Copy error", ImVec2(112, 36))) {
      std::string report = gameCrashed ? "Game crash detected\n"
                           : stage >= 30
                               ? "Error received\n"
                               : "Stage " + std::to_string(stage) + "\n";
      report += "Error start\n====================\n" + error +
                "\n====================\nError end";
      ImGui::SetClipboardText(report.c_str());
    }
    if (liveMode && !error.empty()) {
      ImGui::Dummy(ImVec2(0, 8));
      Font(12, false);
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.8f, .2f, .2f, 1));
      InsetWrappedText(error.c_str(), 304, 128);
      ImGui::PopStyleColor();
      ImGui::PopFont();
    }
    ImGui::PopFont();
    EndPrimary();
  }
  ImGui::EndChild();
}
void LauncherUI::Outdated() {
  BeginAt("err", 240, 250, ImVec2(320, 0));
  Font(12, true);
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.8f, .2f, .2f, 1));
  CenteredText("Oudated Launcher");
  CenteredText("Redownload from website");
  ImGui::NewLine();
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::EndChild();
}

void LauncherUI::Chrome() {
  BeginAt("close", 720, 12, ImVec2(300, 40));

  // One outer pill, square inner ends, and the original 2px separator.
  ImGui::SetCursorScreenPos(ImVec2(735, 24));
  if (ImGui::InvisibleButton("minimize", ImVec2(30, 24)))
    minimize = true;
  minimizeHovered = ImGui::IsItemHovered();
  ImGui::SetCursorScreenPos(ImVec2(767, 24));
  if (ImGui::InvisibleButton("close", ImVec2(30, 24)))
    close = true;
  closeHovered = ImGui::IsItemHovered();
  auto *drawList = ImGui::GetWindowDrawList();
  const ImVec4 clip = drawList->_ClipRectStack.back();
  drawList->PushClipRect(ImVec2(clip.x, clip.y), ImVec2(765, clip.w), true);
  Capsule(drawList, ImVec2(735, 24), ImVec2(765, 48),
          minimizeHovered ? 0x12FFFFFF : 0x04FFFFFF, 5);
  drawList->PopClipRect();
  drawList->PushClipRect(ImVec2(767, clip.y), ImVec2(clip.z, clip.w), true);
  Capsule(drawList, ImVec2(767, 24), ImVec2(797, 48),
          closeHovered ? 0x12FFFFFF : 0x04FFFFFF, 10);
  drawList->PopClipRect();
  Texture("MIN_TEXTURE", ImVec2(748, 35), ImVec2(8, 2),
          minimizeHovered ? 0xFFFFFFFF : 0x99FFFFFF);
  Texture("X_TEXTURE", ImVec2(777, 32), ImVec2(8, 8),
          closeHovered ? 0xFFFFFFFF : 0x99FFFFFF);
  ImGui::EndChild();
}
void LauncherUI::StartInjectionTest() {
  completionActive = false;
  completionElapsed = 0;
  completionPanelAlpha = 1;
  completionPanelOffset = 0;
  completionBarWidth = 240;
  testInjection = true;
  page = Page::SelectGame;
  games = {{"Minecraft 1.8.9", 12840, false},
           {"Minecraft 1.12.2", 15328, true}};
  elapsed = 0;
  injectionClock = 0;
  progress = .05f;
  stage = 1;
  download = 0;
}
void LauncherUI::CompleteLoading(bool showCache) {
  if (page != Page::Loading || completionActive)
    return;
  completionTargetPage = showCache ? Page::Cache : Page::Finished;
  completionStartingProgress = std::max(0.f, std::min(1.f, progress));
  completionActive = true;
  completionElapsed = 0;
  completionPanelAlpha = 0;
  completionPanelOffset = 8;
  completionBarWidth = 240;
  stage = 30;
  download = 1;
  elapsed = 0;
}
void LauncherUI::AdvanceCompletion(float delta) {
  if (!completionActive)
    return;
  if (page != Page::Loading) {
    completionActive = false;
    completionPanelAlpha = 1;
    completionPanelOffset = 0;
    completionBarWidth = 240;
    return;
  }
  constexpr double revealStart =
      CompletionFillDuration + CompletionCollapseDuration;
  const bool exitOnCompletion = completionTargetPage == Page::Finished;
  const double finishTime =
      revealStart + (exitOnCompletion ? 0 : CompletionRevealDuration);
  completionElapsed =
      std::min(finishTime, completionElapsed + std::max(0.f, delta));
  auto ease = [](double value) {
    const float amount = float(std::max(0.0, std::min(1.0, value)));
    return amount * amount * (3 - 2 * amount);
  };
  progress = completionStartingProgress +
             (1 - completionStartingProgress) *
                 ease(completionElapsed / CompletionFillDuration);
  completionBarWidth =
      240 * (1 - ease((completionElapsed - CompletionFillDuration) /
                      CompletionCollapseDuration));
  completionPanelAlpha =
      exitOnCompletion
          ? 0
          : ease((completionElapsed - revealStart) / CompletionRevealDuration);
  completionPanelOffset = exitOnCompletion ? 0 : 8 * (1 - completionPanelAlpha);
  if (completionElapsed >= finishTime) {
    completionActive = false;
    progress = 1;
    completionBarWidth = 0;
    completionPanelAlpha = exitOnCompletion ? 0.f : 1.f;
    completionPanelOffset = 0;
    page = completionTargetPage;
    elapsed = 0;
    if (exitOnCompletion)
      close = true;
  }
}
void LauncherUI::Draw(float delta) {
  elapsed += delta;
  if (testInjection && page == Page::Loading && !completionActive) {
    injectionClock += delta;
    stage = std::min(30, 1 + int(injectionClock / .4));
    download = injectionClock < 6 ? float(injectionClock / 6) : 1.f;
    // A local UI timeline only. Never open a process or load a payload.
    if (injectionClock >= 14)
      CompleteLoading(true);
  }
  AdvanceCompletion(delta);
  bool upper = page == Page::Login || page == Page::Credentials ||
               page == Page::SelectGame;
  // 30, normalize=true, easing=true.

  logoClock += delta;
  if (animate && logoActive && logoClock >= .010) {
    logoClock = 0;
    double step = 100.0 /
                  std::max(1, std::min(100, int(ImGui::GetIO().Framerate))) *
                  (1000.0 / 30.0);
    double fraction = int(logoValue) / 1000.0;
    if (logoDirection) {
      if (fraction > .5)
        step -= step * .8 * (1 - fraction);
      logoValue = std::min(1000.0, logoValue + step);
    } else {
      if (fraction < .5)
        step -= step * .8 * fraction;
      logoValue = std::max(0.0, logoValue - step);
    }
    if (logoValue == 0 || logoValue == 1000)
      logoActive = false;
  }
  if (!animate)
    logoValue = upper ? 1000 : 0;
  logoSlide = float(int(logoValue)) / 1000.f;
  // The target's Logo call observes the previous page's direction before
  // dispatch.
  if (logoPrevious != logoDirection) {
    logoDirection = logoPrevious;
    logoActive = true;
  }
  logoPrevious = upper;

  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::SetNextWindowPos(ImVec2(12, 12));
  ImGui::SetNextWindowSize(ImVec2(824, 484));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(1, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.f);
  ImGui::Begin("bk", nullptr, ImGuiWindowFlags(67 | 0x2000));
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(2);
  if (page != Page::Browser)
    Texture("LOGO_TEXTURE", ImVec2(353, 182 - 80 * logoSlide), ImVec2(111, 22));
  if (!fallback) {
    Texture("MASK_LEFT_TEXTURE", ImVec2(14, 14), ImVec2(154, 185));
    Texture("MASK_RIGHT_TEXTURE", ImVec2(699, 308), ImVec2(111, 162));
  }
  switch (page) {
  case Page::Login:
    Login();
    break;
  case Page::Credentials:
    Credentials();
    break;
  case Page::Browser:
    Browser(delta);
    break;
  case Page::NoGame:
  case Page::SelectGame:
    GameSelection();
    break;
  case Page::Loading:
  case Page::Cache:
  case Page::Finished:
    Loading();
    break;
  case Page::Error:
    Error(false);
    break;
  case Page::LoadError:
    Error(true);
    break;
  case Page::Outdated:
    Outdated();
    break;
  }
  if (!fallback)
    Chrome();
  ImGui::End();
  ImGui::PopStyleVar();
}
Page LauncherUI::ParsePage(const std::string &s) {
  if (s == "injection")
    return Page::Loading;
  for (int i = 0; i <= int(Page::Outdated); ++i)
    if (s == PageName(Page(i)))
      return Page(i);
  return Page::Login;
}
const char *LauncherUI::PageName(Page p) {
  static const char *names[] = {
      "login", "credentials", "browser", "no-game",    "select-game", "loading",
      "cache", "finished",    "error",   "load-error", "outdated"};
  return names[int(p)];
}
} // namespace vape
