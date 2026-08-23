#include "widgets.h"
#include "theme.h"
#include "anim.h"
#include "imgui_internal.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cfloat>
#include <cmath>

using namespace theme;

namespace widgets {

static float g_pageAlpha = 1.0f;
static float g_pageSlide = 0.0f;

void PageEnter(const char* page_id) {
    float t = anim::Entrance(ImGui::GetID(page_id), 0.32f);
    t = anim::EaseOutCubic(t);
    g_pageAlpha = t;
    g_pageSlide = (1.0f - t) * 14.0f;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + g_pageSlide);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (0.15f + 0.85f * t));
}

void PageLeave() {
    ImGui::PopStyleVar();
}

bool BeginCard(const char* id, ImVec2 size, float padding) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    // Soft shadow: layered translucent rounded rects
    // (drawn before the child so it sits underneath)
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding, padding));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Card);
    bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ((size.y == 0) ? ImGuiChildFlags_AutoResizeY : 0), ImGuiWindowFlags_NoScrollbar);
    ImVec2 mn = ImGui::GetWindowPos();
    ImVec2 mx = ImVec2(mn.x + ImGui::GetWindowSize().x, mn.y + ImGui::GetWindowSize().y);
    float r = ImGui::GetStyle().ChildRounding;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    for (int i = 3; i >= 1; i--) {
        float grow = (float)i * 2.5f;
        bg->AddRectFilled(ImVec2(mn.x - grow * 0.4f, mn.y + grow * 0.7f),
                          ImVec2(mx.x + grow * 0.4f, mx.y + grow),
                          IM_COL32(20, 60, 35, 7), r + grow);
    }
    (void)dl; (void)pos;
    return open;
}

void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void SectionTitle(const char* icon, const char* text) {
    if (icon && icon[0]) {
        ImGui::PushFont(g_fonts.icons);
        ImGui::TextColored(Green, "%s", icon);
        ImGui::PopFont();
        ImGui::SameLine(0, 8);
    }
    ImGui::PushFont(g_fonts.semibold);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2));
}

void MutedText(const char* fmt, ...) {
    char buf[512];
    va_list args; va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    ImGui::PushFont(g_fonts.small_);
    ImGui::TextColored(InkSoft, "%s", buf);
    ImGui::PopFont();
}

bool PrimaryButton(const char* label, ImVec2 size) {
    ImGuiID id = ImGui::GetID(label);
    float hover = anim::Smooth(id, ImGui::GetStateStorage()->GetFloat(id + 1, 0.0f), 18.0f);
    ImVec4 col = anim::LerpColor(Green, GreenDark, hover);
    ImGui::PushStyleColor(ImGuiCol_Button, col);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, GreenDark);
    ImGui::PushStyleColor(ImGuiCol_Text, White);
    ImGui::PushFont(g_fonts.semibold);
    bool clicked = ImGui::Button(label, size);
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    ImGui::GetStateStorage()->SetFloat(id + 1, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    return clicked;
}

bool GhostButton(const char* label, ImVec2 size) {
    ImGuiID id = ImGui::GetID(label);
    float hover = anim::Smooth(id, ImGui::GetStateStorage()->GetFloat(id + 1, 0.0f), 18.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, anim::LerpColor(ImVec4(0,0,0,0), GreenSoft, hover));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, GreenSoft);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(Green.x, Green.y, Green.z, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_Text, Green);
    ImGui::PushFont(g_fonts.semibold);
    bool clicked = ImGui::Button(label, size);
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    ImGui::GetStateStorage()->SetFloat(id + 1, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    return clicked;
}

bool ToggleSwitch(const char* label, bool* v) {
    ImGuiID id = ImGui::GetID(label);
    float h = ImGui::GetFrameHeight() * 0.92f;
    float w = h * 1.85f;

    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool changed = ImGui::InvisibleButton(label, ImVec2(w, h));
    if (changed) *v = !*v;
    bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    float t = anim::Smooth(id, *v ? 1.0f : 0.0f, 16.0f);
    float knobR = h * 0.5f - 3.0f;
    ImVec4 track = anim::LerpColor(Border, Green, t);
    if (hovered) track = anim::LerpColor(track, GreenDark, 0.25f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), ImGui::ColorConvertFloat4ToU32(track), h * 0.5f);
    float cx = pos.x + h * 0.5f + t * (w - h);
    // knob with slight squash while animating
    float stretch = 1.0f + 0.35f * (t * (1.0f - t)) * 4.0f * 0.25f;
    dl->AddEllipseFilled(ImVec2(cx, pos.y + h * 0.5f), ImVec2(knobR * stretch, knobR), IM_COL32_WHITE);
    dl->AddEllipse(ImVec2(cx, pos.y + h * 0.5f), ImVec2(knobR * stretch, knobR), IM_COL32(0, 0, 0, 18), 0, 1.5f);

    const char* text = label;
    const char* hash = strstr(label, "##");
    if (!hash || hash != label) {
        ImGui::SameLine(0, 10);
        ImGui::AlignTextToFramePadding();
        char visible[128];
        snprintf(visible, sizeof(visible), "%.*s", hash ? (int)(hash - label) : (int)strlen(label), text);
        ImGui::TextUnformatted(visible);
    }
    return changed;
}

bool NavItem(const char* icon, const char* label, bool selected, float width) {
    ImGuiID id = ImGui::GetID(label);
    float h = 44.0f;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(label, ImVec2(width, h));
    bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    float sel = anim::Smooth(id, selected ? 1.0f : 0.0f, 16.0f);
    float hov = anim::Smooth(id + 7, hovered ? 1.0f : 0.0f, 20.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 fill = anim::LerpColor(ImVec4(0, 0, 0, 0), GreenSoft, ImMax(sel, hov * 0.55f));
    dl->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + h), ImGui::ColorConvertFloat4ToU32(fill), 10.0f);

    // animated left indicator pill
    if (sel > 0.01f) {
        float ph = h * 0.55f * anim::EaseOutBack(sel);
        float cy = pos.y + h * 0.5f;
        dl->AddRectFilled(ImVec2(pos.x + 4, cy - ph * 0.5f), ImVec2(pos.x + 8, cy + ph * 0.5f),
                          ImGui::ColorConvertFloat4ToU32(Green), 2.0f);
    }

    ImVec4 txt = anim::LerpColor(InkSoft, GreenDark, sel);
    ImGui::PushFont(g_fonts.icons);
    ImVec2 isz = ImGui::CalcTextSize(icon);
    dl->AddText(ImVec2(pos.x + 20, pos.y + (h - isz.y) * 0.5f), ImGui::ColorConvertFloat4ToU32(anim::LerpColor(InkSoft, Green, sel)), icon);
    ImGui::PopFont();
    ImGui::PushFont(g_fonts.semibold);
    ImVec2 tsz = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(pos.x + 50, pos.y + (h - tsz.y) * 0.5f), ImGui::ColorConvertFloat4ToU32(txt), label);
    ImGui::PopFont();
    return clicked;
}

void VUMeter(const char* id, float level, float peak, ImVec2 size) {
    ImGuiID gid = ImGui::GetID(id);
    float smooth = anim::Smooth(gid, ImClamp(level, 0.0f, 1.0f), 22.0f);
    float peakS  = anim::Smooth(gid + 3, ImClamp(peak, 0.0f, 1.0f), 8.0f);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float r = size.y * 0.5f;
    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(Mist), r);

    float w = size.x * smooth;
    if (w > 2.0f) {
        ImU32 c0 = ImGui::ColorConvertFloat4ToU32(GreenGlow);
        ImU32 c1 = ImGui::ColorConvertFloat4ToU32(smooth > 0.85f ? Amber : Green);
        dl->AddRectFilledMultiColor(pos, ImVec2(pos.x + w, pos.y + size.y), c0, c1, c1, c0);
    }
    // peak tick
    if (peakS > 0.02f) {
        float px = pos.x + size.x * peakS;
        ImVec4 pc = peakS > 0.98f ? Red : GreenDark;
        dl->AddRectFilled(ImVec2(px - 1.5f, pos.y), ImVec2(px + 1.5f, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(pc), 1.5f);
    }
}

void Waveform(const char* id, const float* samples, int count, ImVec2 size, bool active) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(Mist), 10.0f);
    if (count < 2) return;

    float alpha = anim::SmoothHere(id, active ? 1.0f : 0.35f, 8.0f);
    ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(Green.x, Green.y, Green.z, alpha));
    float midY = pos.y + size.y * 0.5f;
    int bars = ImMin(count, (int)(size.x / 4.0f));
    float step = size.x / (float)bars;
    for (int i = 0; i < bars; i++) {
        int si = (int)((float)i / bars * count);
        float v = ImClamp(fabsf(samples[si]), 0.004f, 1.0f);
        float hh = v * size.y * 0.46f;
        float x = pos.x + i * step + step * 0.5f;
        dl->AddRectFilled(ImVec2(x - 1.4f, midY - hh), ImVec2(x + 1.4f, midY + hh), col, 1.4f);
    }
}

void StatusDot(bool active, const char* on_label, const char* off_label) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float h = ImGui::GetTextLineHeight();
    float cy = pos.y + h * 0.55f;
    float r = 4.5f;
    if (active) {
        float pulse = 0.5f + 0.5f * sinf((float)ImGui::GetTime() * 3.0f);
        dl->AddCircleFilled(ImVec2(pos.x + r + 2, cy), r + 3.0f * pulse, IM_COL32(22, 163, 74, (int)(60 * (1.0f - pulse))));
        dl->AddCircleFilled(ImVec2(pos.x + r + 2, cy), r, ImGui::ColorConvertFloat4ToU32(Green));
    } else {
        dl->AddCircleFilled(ImVec2(pos.x + r + 2, cy), r, ImGui::ColorConvertFloat4ToU32(Border));
    }
    ImGui::Dummy(ImVec2(r * 2 + 8, h));
    ImGui::SameLine();
    ImGui::TextColored(active ? GreenDark : InkSoft, "%s", active ? on_label : off_label);
}

bool ConvertButton(const char* id, bool active, float diameter) {
    ImGuiID gid = ImGui::GetID(id);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(diameter, diameter));
    bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    float t = anim::Smooth(gid, active ? 1.0f : 0.0f, 10.0f);
    float hov = anim::Smooth(gid + 5, hovered ? 1.0f : 0.0f, 18.0f);
    ImVec2 c = ImVec2(pos.x + diameter * 0.5f, pos.y + diameter * 0.5f);
    float R = diameter * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // animated glow rings when active
    if (t > 0.01f) {
        float time = (float)ImGui::GetTime();
        for (int i = 0; i < 2; i++) {
            float phase = fmodf(time * 0.6f + i * 0.5f, 1.0f);
            float rr = R * (1.0f + phase * 0.35f);
            int a = (int)(50.0f * (1.0f - phase) * t);
            dl->AddCircle(c, rr, IM_COL32(22, 163, 74, a), 0, 2.5f);
        }
    }

    ImVec4 fill = anim::LerpColor(White, Green, t);
    ImVec4 ring = anim::LerpColor(Green, GreenDark, hov);
    float scale = 1.0f + 0.03f * hov;
    dl->AddCircleFilled(c, R * scale, ImGui::ColorConvertFloat4ToU32(fill));
    dl->AddCircle(c, R * scale, ImGui::ColorConvertFloat4ToU32(ring), 0, 2.5f);

    // mic glyph centered
    ImGui::PushFont(g_fonts.icons);
    float glyphScale = diameter / 44.0f;
    ImFont* f = g_fonts.icons;
    const char* glyph = theme::icon::Mic;
    ImVec2 gs = f->CalcTextSizeA(f->LegacySize * glyphScale, FLT_MAX, 0, glyph);
    ImVec4 gcol = anim::LerpColor(Green, White, t);
    dl->AddText(f, f->LegacySize * glyphScale, ImVec2(c.x - gs.x * 0.5f, c.y - gs.y * 0.5f),
                ImGui::ColorConvertFloat4ToU32(gcol), glyph);
    ImGui::PopFont();
    return clicked;
}

// Custom slider: label | thin track with round knob | value text on the right.
static bool SliderRowImpl(const char* label, bool isInt, float* fv, int* iv, float vmin, float vmax, int imin, int imax, const char* fmt, float width) {
    (void)width;
    ImGuiID id = ImGui::GetID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(112.0f);

    char valstr[64];
    if (isInt) snprintf(valstr, sizeof(valstr), fmt, *iv);
    else       snprintf(valstr, sizeof(valstr), fmt, *fv);

    const float valW = 66.0f;
    float trackW = ImGui::GetContentRegionAvail().x - valW - 12.0f;
    if (trackW < 50.0f) trackW = 50.0f;
    float h = ImGui::GetFrameHeight();
    ImVec2 pos = ImGui::GetCursorScreenPos();

    char bid[160]; snprintf(bid, sizeof(bid), "##slider_%s", label);
    ImGui::InvisibleButton(bid, ImVec2(trackW, h));
    bool active  = ImGui::IsItemActive();
    bool hovered = ImGui::IsItemHovered();
    if (hovered || active) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    float range = isInt ? (float)(imax - imin) : (vmax - vmin);
    float t = isInt ? (float)(*iv - imin) / range : (*fv - vmin) / range;
    t = ImClamp(t, 0.0f, 1.0f);
    bool changed = false;
    if (active) {
        float pad = 8.0f; // knob radius so the knob center stays on the track
        float nt = ImClamp((ImGui::GetIO().MousePos.x - pos.x - pad) / (trackW - pad * 2.0f), 0.0f, 1.0f);
        if (isInt) {
            int nv = imin + (int)std::lround(nt * range);
            if (nv != *iv) { *iv = nv; changed = true; }
            t = (float)(*iv - imin) / range;
        } else {
            float nv = vmin + nt * range;
            if (nv != *fv) { *fv = nv; changed = true; }
            t = nt;
        }
        if (isInt) { snprintf(valstr, sizeof(valstr), fmt, *iv); }
        else       { snprintf(valstr, sizeof(valstr), fmt, *fv); }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = pos.y + h * 0.5f;
    const float trackH = 6.0f, pad = 8.0f;
    dl->AddRectFilled(ImVec2(pos.x, cy - trackH * 0.5f), ImVec2(pos.x + trackW, cy + trackH * 0.5f),
                      ImGui::ColorConvertFloat4ToU32(Mist), trackH * 0.5f);
    float knobX = pos.x + pad + t * (trackW - pad * 2.0f);
    if (knobX - pos.x > 2.0f)
        dl->AddRectFilled(ImVec2(pos.x, cy - trackH * 0.5f), ImVec2(knobX, cy + trackH * 0.5f),
                          ImGui::ColorConvertFloat4ToU32(Green), trackH * 0.5f);
    float kr = 8.0f + 1.6f * anim::Smooth(id + 2, (hovered || active) ? 1.0f : 0.0f, 18.0f);
    dl->AddCircleFilled(ImVec2(knobX, cy), kr, IM_COL32_WHITE);
    dl->AddCircle(ImVec2(knobX, cy), kr, ImGui::ColorConvertFloat4ToU32(active ? GreenDark : Green), 0, 2.2f);

    // value, right-aligned
    ImGui::SameLine(0, 12.0f);
    ImGui::PushFont(g_fonts.semibold);
    ImVec2 ts = ImGui::CalcTextSize(valstr);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImMax(valW - ts.x, 0.0f));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(GreenDark, "%s", valstr);
    ImGui::PopFont();
    return changed;
}

bool SliderRow(const char* label, float* v, float vmin, float vmax, const char* fmt, float width) {
    return SliderRowImpl(label, false, v, nullptr, vmin, vmax, 0, 0, fmt, width);
}
bool SliderRowInt(const char* label, int* v, int vmin, int vmax, const char* fmt, float width) {
    return SliderRowImpl(label, true, nullptr, v, 0, 0, vmin, vmax, fmt, width);
}

bool SelectCard(const char* id, const char* icon, const char* title, const char* subtitle, bool selected, float width) {
    ImGuiID gid = ImGui::GetID(id);
    float h = 58.0f;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(width, h));
    bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    float sel = anim::Smooth(gid, selected ? 1.0f : 0.0f, 14.0f);
    float hov = anim::Smooth(gid + 9, hovered ? 1.0f : 0.0f, 20.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 bg = anim::LerpColor(White, GreenSoft, ImMax(sel * 0.9f, hov * 0.4f));
    ImVec4 bd = anim::LerpColor(Border, Green, sel);
    dl->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + h), ImGui::ColorConvertFloat4ToU32(bg), 12.0f);
    dl->AddRect(pos, ImVec2(pos.x + width, pos.y + h), ImGui::ColorConvertFloat4ToU32(bd), 12.0f, 0, 1.0f + sel);

    ImGui::PushFont(g_fonts.icons);
    ImVec2 isz = ImGui::CalcTextSize(icon);
    dl->AddText(ImVec2(pos.x + 18, pos.y + (h - isz.y) * 0.5f),
                ImGui::ColorConvertFloat4ToU32(anim::LerpColor(InkSoft, Green, sel)), icon);
    ImGui::PopFont();

    float textMaxX = pos.x + width - 44.0f;  // leave room for the checkmark
    ImGui::PushFont(g_fonts.semibold);
    ImGui::PushStyleColor(ImGuiCol_Text, Ink);
    ImGui::RenderTextEllipsis(dl, ImVec2(pos.x + 52, pos.y + 10), ImVec2(textMaxX, pos.y + 10 + ImGui::GetTextLineHeight()),
                              textMaxX, title, nullptr, nullptr);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PushFont(g_fonts.small_);
    ImGui::PushStyleColor(ImGuiCol_Text, InkSoft);
    ImGui::RenderTextEllipsis(dl, ImVec2(pos.x + 52, pos.y + 31), ImVec2(textMaxX, pos.y + 31 + ImGui::GetTextLineHeight()),
                              textMaxX, subtitle, nullptr, nullptr);
    ImGui::PopStyleColor();
    ImGui::PopFont();

    if (sel > 0.5f) {
        ImGui::PushFont(g_fonts.icons);
        ImVec2 csz = ImGui::CalcTextSize(theme::icon::Check);
        dl->AddText(ImVec2(pos.x + width - csz.x - 16, pos.y + (h - csz.y) * 0.5f),
                    ImGui::ColorConvertFloat4ToU32(Green), theme::icon::Check);
        ImGui::PopFont();
    }
    return clicked;
}

} // namespace widgets
