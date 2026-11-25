#pragma once
[[noreturn]] void UiAssertion(const char *condition, const char *file,
                                     int line);
// Make a failed ImGui contract observable without an interactive CRT dialog.
#define IM_ASSERT(condition)                                                   \
  do {                                                                         \
    if (!(condition))                                                          \
      UiAssertion(#condition, __FILE__, __LINE__);                      \
  } while (0)
