# Adapt only the observed custom input behavior. Generate a build-local source
# copy so the dependency supplied by the user remains untouched.
file(READ "${IMGUI_DIR}/imgui.cpp" CUSTOM_IMGUI_SOURCE)
set(INPUT_BEGIN "bool ImGui::InputTextEx(")
set(INPUT_END "bool ImGui::InputText(const char* label,")
string(FIND "${CUSTOM_IMGUI_SOURCE}" "${INPUT_BEGIN}" INPUT_START)
string(FIND "${CUSTOM_IMGUI_SOURCE}" "${INPUT_END}" INPUT_STOP)
if(INPUT_START LESS 0 OR INPUT_STOP LESS INPUT_START)
 message(FATAL_ERROR "The supplied ImGui source does not match the custom input adapter")
endif()
math(EXPR INPUT_LENGTH "${INPUT_STOP} - ${INPUT_START}")
string(SUBSTRING "${CUSTOM_IMGUI_SOURCE}" ${INPUT_START} ${INPUT_LENGTH} INPUT_BODY)
string(SUBSTRING "${CUSTOM_IMGUI_SOURCE}" 0 ${INPUT_START} INPUT_PREFIX)
string(SUBSTRING "${CUSTOM_IMGUI_SOURCE}" ${INPUT_STOP} -1 INPUT_SUFFIX)
string(REPLACE "const ImGuiID id = window->GetID(label);"
 "const ImGuiID id = window->GetID(ui_input_id ? ui_input_id : label);"
 INPUT_BODY "${INPUT_BODY}")
set(INPUT_LABEL [=[    if (label_size.x > 0)
        RenderText(ImVec2(frame_bb.Max.x + style.ItemInnerSpacing.x, frame_bb.Min.y + style.FramePadding.y), label);]=])
set(INPUT_HINT [=[    if (ui_input_hint)
    {
        // The binary draws the hint AFTER PopFont, including password fields.
        if (!buf_display || !buf_display[0])
        {
            draw_window->DrawList->PushClipRect(frame_bb.Min + style.FramePadding,
                                               frame_bb.Max - style.FramePadding, true);
            RenderText(ImVec2(frame_bb.Min.x + style.ItemInnerSpacing.x,
                              frame_bb.Min.y + style.FramePadding.y), ui_input_hint);
            draw_window->DrawList->PopClipRect();
        }
    }
    else if (label_size.x > 0)
        RenderText(ImVec2(frame_bb.Max.x + style.ItemInnerSpacing.x, frame_bb.Min.y + style.FramePadding.y), label);]=])
string(FIND "${INPUT_BODY}" "${INPUT_LABEL}" INPUT_LABEL_POS)
if(INPUT_LABEL_POS LESS 0)
 message(FATAL_ERROR "The ImGui input label renderer no longer matches the adapter")
endif()
string(REPLACE "${INPUT_LABEL}" "${INPUT_HINT}" INPUT_BODY "${INPUT_BODY}")
set(INPUT_GLOBALS [=[
static const char* ui_input_hint = NULL;
static const char* ui_input_id = NULL;

]=])
set(INPUT_WRAPPER [=[
bool DrawTextInput(const char* hint, const char* id, char* buffer,
                        int capacity, const ImVec2& size, ImGuiInputTextFlags flags)
{
    ui_input_hint = hint;
    ui_input_id = id;
    const bool result = ImGui::InputTextEx("##ui_input", buffer, capacity, size, flags);
    ui_input_hint = NULL;
    ui_input_id = NULL;
    return result;
}
]=])
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/app_imgui.cpp"
 "#include \"text_input.hpp\"\n${INPUT_PREFIX}${INPUT_GLOBALS}${INPUT_BODY}${INPUT_SUFFIX}${INPUT_WRAPPER}")
