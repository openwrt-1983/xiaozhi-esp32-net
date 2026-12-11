#pragma once

#include <driver/gpio.h>
#include <lvgl.h>

namespace mini_radio {

class MiniRadio;

// LVGL radio page: station list + playback controls.
// Created once at boot; toggled via Show()/Hide() (screen swap).
class RadioUi {
  public:
    RadioUi() = default;
    ~RadioUi();

    // Create the radio screen. Must run on the LVGL thread.
    bool Init();

    // Show/hide the radio page (screen swap). Idempotent.
    void Show();
    void Hide();

    // Refresh list content (after web portal edits or station changes)
    void RefreshList();

    // Current selected index (set by user scrolling/pressing)
    int selected() const { return selected_; }
    void set_selected(int idx) { selected_ = idx; }

    // Called by player to update status line
    void SetStatusText(const char* text);

  private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* main_screen_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_timer_t* timer_ = nullptr;
    int selected_ = 0;
    bool shown_ = false;

    void CreateControls();
    void OnTimer(lv_timer_t* timer);
    static void TimerCb(lv_timer_t* timer);
};


// global radio UI instance (set by main app)
class RadioUi;
extern RadioUi* g_radio_ui;}  // namespace mini_radio
