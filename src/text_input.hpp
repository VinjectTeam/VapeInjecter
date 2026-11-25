#pragma once
#include "imgui.h"


bool DrawTextInput(const char *hint, const char *id, char *buffer,
                        int capacity, const ImVec2 &size,
                        ImGuiInputTextFlags flags = 0);
