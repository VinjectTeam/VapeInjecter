#define IMGUI_DEFINE_MATH_OPERATORS
#include "text_audit.hpp"
#include "imgui_internal.h"
#include <algorithm>
#include <cfloat>
#include <cstring>

namespace vape {
namespace {
bool enabled = false;
std::vector<TextAudit> records;
} // namespace
void BeginTextAudit(bool value) {
  enabled = value;
  records.clear();
}
const std::vector<TextAudit> &GetTextAudit() { return records; }
void AuditText(ImDrawList *list, const ImFont *font, float size,
               ImVec2 position, const ImVec4 &clip, const char *begin,
               const char *end, float wrap) {
  if (!enabled)
    return;
  // Render the exact font a second time with an unrestricted clip, then compare
  // real glyph quads to the effective CPU/GPU clip. No reference image needed.
  ImDrawList probe(list->_Data);
  probe.PushTextureID(font->ContainerAtlas->TexID);
  probe.PushClipRect(ImVec2(-1e6f, -1e6f), ImVec2(1e6f, 1e6f));
  font->RenderText(&probe, size, position, 0xFFFFFFFF,
                   ImVec4(-1e6f, -1e6f, 1e6f, 1e6f), begin, end, wrap, false);
  if (probe.VtxBuffer.empty())
    return;
  ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
  for (const ImDrawVert &v : probe.VtxBuffer) {
    lo = ImMin(lo, v.pos);
    hi = ImMax(hi, v.pos);
  }
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImVec4 visible(ImMax(0.f, clip.x), ImMax(0.f, clip.y),
                 ImMin(display.x, clip.z), ImMin(display.y, clip.w));
  TextAudit item;
  item.text.assign(begin, end);
  const char *name = ImGui::GetCurrentWindow()->Name;
  item.window = name;
  item.input = std::strcmp(name, "bk/login_creds") == 0 &&
               item.text != "Username / email" && item.text != "Password";
  if (item.input)
    item.text = "[input]"; // Never put entered values into diagnostics.
  item.bounds = ImVec4(lo.x, lo.y, hi.x, hi.y);
  item.clip = visible;
  item.clippedX = lo.x < visible.x - .01f || hi.x > visible.z + .01f;
  item.clippedY = lo.y < visible.y - .01f || hi.y > visible.w + .01f;
  item.clipped = item.clippedX || item.clippedY;
  item.scrollableY = ImGui::GetCurrentWindow()->ScrollbarY;
  records.push_back(item);
}
} // namespace vape
