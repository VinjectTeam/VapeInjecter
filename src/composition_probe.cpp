#include "composition_probe.hpp"
#include <cstdlib>
#include <dwmapi.h>
#include <fstream>
#include <stdexcept>

namespace vape {
LRESULT CALLBACK CompositionProbe::Paint(HWND hwnd, UINT msg, WPARAM w,
                                         LPARAM l) {
  if (msg == WM_NCCREATE) {
    auto *create = reinterpret_cast<CREATESTRUCTW *>(l);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(create->lpCreateParams));
  }
  auto *self = reinterpret_cast<CompositionProbe *>(
      GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_ERASEBKGND)
    return 1;
  if (msg == WM_PAINT && self) {
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(hwnd, &paint);
    HBRUSH brush = CreateSolidBrush(self->color_);
    RECT rect;
    GetClientRect(hwnd, &rect);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
    EndPaint(hwnd, &paint);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, w, l);
}
CompositionProbe::CompositionProbe(HWND target,
                                   const std::filesystem::path &report)
    : target_(target), report_(report) {
  WNDCLASSW wc = {};
  wc.lpfnWndProc = Paint;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"VapeCompositionProbe";
  RegisterClassW(&wc);
  RECT r;
  GetWindowRect(target, &r);
  backdrop_ =
      CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName,
                      L"Vape transparency verification", WS_POPUP, r.left - 24,
                      r.top - 24, r.right - r.left + 48, r.bottom - r.top + 48,
                      nullptr, nullptr, wc.hInstance, this);
  if (!backdrop_)
    throw std::runtime_error("Could not create the composition test backdrop");
  SetWindowPos(backdrop_, HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  UpdateWindow(backdrop_);
  SetWindowPos(target_, HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
CompositionProbe::~CompositionProbe() {
  DestroyWindow(backdrop_);
  SetWindowPos(target_, HWND_NOTOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
std::array<COLORREF, 12> CompositionProbe::Sample() const {
  const POINT offsets[] = {{0, 0},     {823, 0},   {0, 483},   {823, 483},
                           {2, 240},   {600, 100}, {400, 205}, {410, 255},
                           {352, 343}, {353, 103}, {750, 36},  {782, 36}};
  POINT origin = {};
  ClientToScreen(target_, &origin);
  HDC desktop = GetDC(nullptr);
  std::array<COLORREF, 12> values;
  for (size_t n = 0; n < values.size(); ++n)
    values[n] =
        GetPixel(desktop, origin.x + offsets[n].x, origin.y + offsets[n].y);
  ReleaseDC(nullptr, desktop);
  return values;
}
void CompositionProbe::Observe(int frame) {
  if (frame != 4 && frame != 8)
    return;
  DwmFlush();
  if (frame == 4) {
    first_ = Sample();
    color_ = RGB(30, 200, 80);
    InvalidateRect(backdrop_, nullptr, FALSE);
    UpdateWindow(backdrop_);
    return;
  }
  const auto second = Sample();
  auto colorsMatch = [](COLORREF a, COLORREF b) {
    return a != CLR_INVALID && b != CLR_INVALID &&
           std::abs(int(GetRValue(a)) - int(GetRValue(b))) <= 1 &&
           std::abs(int(GetGValue(a)) - int(GetGValue(b))) <= 1 &&
           std::abs(int(GetBValue(a)) - int(GetBValue(b))) <= 1;
  };
  bool outer = true, inner = true;
  for (size_t n = 0; n < first_.size(); ++n) {
    if (n < 5)
      outer &= colorsMatch(first_[n], RGB(220, 40, 160)) &&
               colorsMatch(second[n], color_);
    else
      inner &= colorsMatch(first_[n], second[n]);
  }
  std::ofstream out(report_);
  out << "{\"outer_matches_both_desktop_backdrops\":"
      << (outer ? "true" : "false")
      << ",\"content_unchanged_over_both_backdrops\":"
      << (inner ? "true" : "false") << ",\"desktop_samples_before\":[";
  for (size_t n = 0; n < first_.size(); ++n) {
    if (n)
      out << ',';
    out << first_[n];
  }
  out << "],\"desktop_samples_after\":[";
  for (size_t n = 0; n < second.size(); ++n) {
    if (n)
      out << ',';
    out << second[n];
  }
  out << "]}\n";
  out.close();
  if (!outer || !inner)
    throw std::runtime_error(
        "Desktop transparency verification failed; see composition report");
}
} // namespace vape
