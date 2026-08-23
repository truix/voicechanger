#include "theme.h"
#include "imgui.h"

namespace theme {

Fonts g_fonts;

void LoadFonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const char* body = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* semi = "C:\\Windows\\Fonts\\seguisb.ttf";
    const char* mdl2 = "C:\\Windows\\Fonts\\segmdl2.ttf";

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;

    g_fonts.body     = io.Fonts->AddFontFromFileTTF(body, 17.0f * scale, &cfg);
    g_fonts.semibold = io.Fonts->AddFontFromFileTTF(semi, 17.0f * scale, &cfg);
    g_fonts.small_   = io.Fonts->AddFontFromFileTTF(body, 14.0f * scale, &cfg);
    g_fonts.heading  = io.Fonts->AddFontFromFileTTF(semi, 26.0f * scale, &cfg);
    g_fonts.display  = io.Fonts->AddFontFromFileTTF(semi, 38.0f * scale, &cfg);

    static const ImWchar mdl2_range[] = { 0xE700, 0xE900, 0 };
    ImFontConfig icfg;
    icfg.GlyphOffset = ImVec2(0, 2.0f * scale);
    g_fonts.icons = io.Fonts->AddFontFromFileTTF(mdl2, 18.0f * scale, &icfg, mdl2_range);

    if (!g_fonts.body) { io.Fonts->AddFontDefault(); g_fonts.body = io.Fonts->Fonts[0]; }
    if (!g_fonts.semibold) g_fonts.semibold = g_fonts.body;
    if (!g_fonts.small_)   g_fonts.small_ = g_fonts.body;
    if (!g_fonts.heading)  g_fonts.heading = g_fonts.body;
    if (!g_fonts.display)  g_fonts.display = g_fonts.body;
    if (!g_fonts.icons)    g_fonts.icons = g_fonts.body;
}

void Apply() {
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowPadding     = ImVec2(0, 0);
    s.FramePadding      = ImVec2(14, 9);
    s.CellPadding       = ImVec2(10, 8);
    s.ItemSpacing       = ImVec2(10, 10);
    s.ItemInnerSpacing  = ImVec2(8, 6);
    s.ScrollbarSize     = 10;
    s.GrabMinSize       = 18;

    s.WindowBorderSize  = 0;
    s.ChildBorderSize   = 1;
    s.PopupBorderSize   = 1;
    s.FrameBorderSize   = 0;

    s.WindowRounding    = 0;
    s.ChildRounding     = 14;
    s.FrameRounding     = 9;
    s.PopupRounding     = 10;
    s.ScrollbarRounding = 10;
    s.GrabRounding      = 10;
    s.TabRounding       = 8;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]        = Snow;
    c[ImGuiCol_ChildBg]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg]         = White;
    c[ImGuiCol_Border]          = Border;
    c[ImGuiCol_BorderShadow]    = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Text]            = Ink;
    c[ImGuiCol_TextDisabled]    = InkSoft;

    c[ImGuiCol_FrameBg]         = Mist;
    c[ImGuiCol_FrameBgHovered]  = ImVec4(Mist.x - 0.03f, Mist.y - 0.01f, Mist.z - 0.02f, 1.0f);
    c[ImGuiCol_FrameBgActive]   = GreenSoft;

    c[ImGuiCol_Button]          = Green;
    c[ImGuiCol_ButtonHovered]   = GreenDark;
    c[ImGuiCol_ButtonActive]    = GreenDark;

    c[ImGuiCol_Header]          = GreenSoft;
    c[ImGuiCol_HeaderHovered]   = ImVec4(Green.x, Green.y, Green.z, 0.20f);
    c[ImGuiCol_HeaderActive]    = ImVec4(Green.x, Green.y, Green.z, 0.28f);

    c[ImGuiCol_SliderGrab]       = Green;
    c[ImGuiCol_SliderGrabActive] = GreenDark;
    c[ImGuiCol_CheckMark]        = Green;

    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = Border;
    c[ImGuiCol_ScrollbarGrabHovered] = InkSoft;
    c[ImGuiCol_ScrollbarGrabActive]  = Green;

    c[ImGuiCol_Separator]        = Border;
    c[ImGuiCol_SeparatorHovered] = Green;
    c[ImGuiCol_SeparatorActive]  = Green;

    c[ImGuiCol_TitleBg]          = White;
    c[ImGuiCol_TitleBgActive]    = White;
    c[ImGuiCol_TitleBgCollapsed] = White;

    c[ImGuiCol_Tab]                = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TabHovered]         = GreenSoft;
    c[ImGuiCol_TabSelected]        = GreenSoft;
    c[ImGuiCol_TabDimmed]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TabDimmedSelected]  = GreenSoft;

    c[ImGuiCol_PlotLines]           = Green;
    c[ImGuiCol_PlotLinesHovered]    = GreenDark;
    c[ImGuiCol_PlotHistogram]       = Green;
    c[ImGuiCol_PlotHistogramHovered]= GreenDark;

    c[ImGuiCol_TextSelectedBg]  = ImVec4(Green.x, Green.y, Green.z, 0.25f);
    c[ImGuiCol_NavCursor]       = ImVec4(Green.x, Green.y, Green.z, 0.60f);
    c[ImGuiCol_ModalWindowDimBg]= ImVec4(0.06f, 0.12f, 0.08f, 0.35f);
}

} // namespace theme
