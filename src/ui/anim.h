#pragma once
// Tiny per-ID animation system: values glide toward targets each frame,
// giving every widget smooth reactive motion without per-widget state.
#include "imgui.h"
#include "imgui_internal.h"
#include <unordered_map>
#include <cmath>

namespace anim {

// Exponential smoothing toward a target. rate ~= how fast (higher = snappier).
inline float Approach(float current, float target, float rate) {
    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f) return current;
    float t = 1.0f - std::exp(-rate * dt);
    return current + (target - current) * t;
}

// Persistent animated float keyed by ImGui ID. Returns the smoothed value.
inline float Smooth(ImGuiID id, float target, float rate = 14.0f, float initial = -1.0f) {
    static std::unordered_map<ImGuiID, float> s_values;
    auto it = s_values.find(id);
    if (it == s_values.end()) {
        float start = (initial >= 0.0f) ? initial : target;
        it = s_values.emplace(id, start).first;
    }
    it->second = Approach(it->second, target, rate);
    return it->second;
}

inline float SmoothHere(const char* label, float target, float rate = 14.0f) {
    return Smooth(ImGui::GetID(label), target, rate);
}

// Easing helpers
inline float EaseOutCubic(float t)  { t = ImClamp(t, 0.0f, 1.0f); float u = 1.0f - t; return 1.0f - u * u * u; }
inline float EaseOutBack(float t)   { t = ImClamp(t, 0.0f, 1.0f); const float c1 = 1.70158f, c3 = c1 + 1.0f; float u = t - 1.0f; return 1.0f + c3 * u * u * u + c1 * u * u; }

inline ImVec4 LerpColor(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                  a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

// One-shot timer that starts when first queried (page-entrance animations).
// ResetEntrances() bumps the generation so all timers restart (call on page switch).
inline unsigned int g_entranceGen = 0;
inline void ResetEntrances() { ++g_entranceGen; }

inline float Entrance(ImGuiID id, float duration = 0.35f) {
    static std::unordered_map<unsigned long long, double> s_starts;
    unsigned long long key = ((unsigned long long)g_entranceGen << 32) | id;
    double now = ImGui::GetTime();
    auto it = s_starts.find(key);
    if (it == s_starts.end()) it = s_starts.emplace(key, now).first;
    float t = (float)((now - it->second) / duration);
    return ImClamp(t, 0.0f, 1.0f);
}

} // namespace anim
