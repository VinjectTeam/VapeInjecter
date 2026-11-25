#pragma once
#include "imgui.h"
#include <string>
#include <vector>

namespace vape {
struct TextAudit {
  std::string text, window;
  ImVec4 bounds, clip;
  bool clipped = false, input = false, clippedX = false, clippedY = false,
       scrollableY = false;
};
void BeginTextAudit(bool enabled);
void AuditText(ImDrawList *list, const ImFont *font, float size,
               ImVec2 position, const ImVec4 &clip, const char *begin,
               const char *end, float wrap);
const std::vector<TextAudit> &GetTextAudit();
} // namespace vape
