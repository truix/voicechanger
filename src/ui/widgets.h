#pragma once
#include "imgui.h"

namespace widgets {

// White rounded card with soft drop shadow. Pair with EndCard().
bool BeginCard(const char* id, ImVec2 size = ImVec2(0, 0), float padding = 18.0f);
void EndCard();

void SectionTitle(const char* icon, const char* text);
void MutedText(const char* fmt, ...);

bool PrimaryButton(const char* label, ImVec2 size = ImVec2(0, 0));
bool GhostButton(const char* label, ImVec2 size = ImVec2(0, 0));

// iOS-style animated toggle. Returns true when value changed.
bool ToggleSwitch(const char* label, bool* v);

// Sidebar navigation item with animated selection pill. Returns true on click.
bool NavItem(const char* icon, const char* label, bool selected, float width);

// Smoothed gradient level meter (level/peak in 0..1 linear).
void VUMeter(const char* id, float level, float peak, ImVec2 size);

// Live waveform strip.
void Waveform(const char* id, const float* samples, int count, ImVec2 size, bool active);

// Pulsing status dot + label.
void StatusDot(bool active, const char* on_label, const char* off_label);

// Big round master toggle with animated glow ring. Returns true on click.
bool ConvertButton(const char* id, bool active, float diameter);

// Labeled slider row on a card: label left, value right. Returns true when changed.
bool SliderRow(const char* label, float* v, float vmin, float vmax, const char* fmt, float width = 0);
bool SliderRowInt(const char* label, int* v, int vmin, int vmax, const char* fmt, float width = 0);

// Selectable row card for device/model lists.
bool SelectCard(const char* id, const char* icon, const char* title, const char* subtitle, bool selected, float width);

// Fades + slides its content in. Call at top of a page, keyed per page.
// Must be paired with PageLeave() at the end of the page.
void PageEnter(const char* page_id);
void PageLeave();

} // namespace widgets
