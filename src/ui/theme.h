#pragma once
#include "imgui.h"

namespace theme {

// Green & white palette
inline constexpr ImVec4 White      = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
inline constexpr ImVec4 Snow       = ImVec4(0.972f, 0.984f, 0.976f, 1.00f); // app background
inline constexpr ImVec4 Card       = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);   // panel surface
inline constexpr ImVec4 Mist       = ImVec4(0.925f, 0.953f, 0.937f, 1.00f); // subtle fill
inline constexpr ImVec4 Border     = ImVec4(0.855f, 0.906f, 0.878f, 1.00f);
inline constexpr ImVec4 Green      = ImVec4(0.086f, 0.639f, 0.290f, 1.00f); // primary #16A34A
inline constexpr ImVec4 GreenDark  = ImVec4(0.059f, 0.463f, 0.216f, 1.00f); // hover/active
inline constexpr ImVec4 GreenSoft  = ImVec4(0.086f, 0.639f, 0.290f, 0.14f); // tint fills
inline constexpr ImVec4 GreenGlow  = ImVec4(0.290f, 0.871f, 0.502f, 1.00f); // meters/accents
inline constexpr ImVec4 Ink        = ImVec4(0.075f, 0.145f, 0.102f, 1.00f); // primary text
inline constexpr ImVec4 InkSoft    = ImVec4(0.345f, 0.443f, 0.384f, 1.00f); // secondary text
inline constexpr ImVec4 Amber      = ImVec4(0.965f, 0.620f, 0.043f, 1.00f); // warnings / hot meter
inline constexpr ImVec4 Red        = ImVec4(0.863f, 0.196f, 0.184f, 1.00f); // clip / errors

struct Fonts {
    ImFont* body      = nullptr;  // 17px
    ImFont* semibold  = nullptr;  // 17px semibold
    ImFont* small_    = nullptr;  // 14px
    ImFont* heading   = nullptr;  // 26px semibold
    ImFont* display   = nullptr;  // 38px semibold (big numbers)
    ImFont* icons     = nullptr;  // Segoe MDL2 Assets, 20px
};

extern Fonts g_fonts;

void LoadFonts(float scale);
void Apply();   // pushes the green/white style onto ImGui

// Segoe MDL2 Assets glyphs (UTF-8 encoded) used as icons
namespace icon {
    inline const char* Home      = "\xEE\xA0\x8F"; // U+E80F
    inline const char* Mic       = "\xEE\x9C\xA0"; // U+E720
    inline const char* Settings  = "\xEE\x9C\x93"; // U+E713
    inline const char* Headphone = "\xEE\x9F\xB6"; // U+E7F6
    inline const char* Speaker   = "\xEE\x9F\xB5"; // U+E7F5
    inline const char* Volume    = "\xEE\x9D\xA7"; // U+E767
    inline const char* Play      = "\xEE\x9D\xA8"; // U+E768
    inline const char* Pause     = "\xEE\x9D\xA9"; // U+E769
    inline const char* Music     = "\xEE\xA3\x96"; // U+E8D6
    inline const char* Check     = "\xEE\x9C\xBE"; // U+E73E
    inline const char* Warning   = "\xEE\x9E\xBA"; // U+E7BA
    inline const char* Refresh   = "\xEE\x9C\xAC"; // U+E72C
    inline const char* Folder    = "\xEE\xA2\xB7"; // U+E8B7
    inline const char* Chevron   = "\xEE\x9D\xAC"; // U+E76C
    inline const char* Save      = "\xEE\x9D\x8E"; // U+E74E
    inline const char* Delete    = "\xEE\x9D\x8D"; // U+E74D
}

} // namespace theme
