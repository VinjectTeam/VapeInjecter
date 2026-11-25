#pragma once
#include <array>
#include <filesystem>
#include <windows.h>

namespace vape {
// Exercises our own HWND against two real desktop backdrops, not just an FBO.
class CompositionProbe {
public:
  CompositionProbe(HWND target, const std::filesystem::path &report);
  ~CompositionProbe();
  void Observe(int frame);

private:
  static LRESULT CALLBACK Paint(HWND, UINT, WPARAM, LPARAM);
  HWND target_ = nullptr, backdrop_ = nullptr;
  std::filesystem::path report_;
  COLORREF color_ = RGB(220, 40, 160);
  std::array<COLORREF, 12> first_ = {};
  std::array<COLORREF, 12> Sample() const;
};
} // namespace vape
