#pragma once
#include <cstdint>
namespace vape {
bool InitRenderer();
void ShutdownRenderer();
void DrawBackground(int width, int height, bool fallback = false);
void SetAlphaBlend();
void Rounded(double x, double y, double w, double h, std::uint32_t color,
             bool shadow, float radius, float feather, float spread,
             std::uint32_t shadowColor);
} // namespace vape
