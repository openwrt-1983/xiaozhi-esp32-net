#include "radio_ui.h"

#include <esp_log.h>
#include <cstdio>
#include <cstring>
#include <vector>

#include "radio_player.h"
#include "widgets/label/lv_label.h"
#include "widgets/list/lv_list.h"
#include "widgets/button/lv_button.h"
#include "station_store.h"

namespace mini_radio {

static const char* TAG = "radio_ui";

RadioUi::~RadioUi() {
    if (timer_) {
        lv_timer_del(timer_);
        timer_ = nullptr;
    }
}

bool RadioUi::Init() {
    if (screen_) return true;

    // remember the main screen so Hide() can return to it
    main_screen_ = lv_scr_act();

    screen_ = lv_obj_create(NULL);
    if (!screen_) return false;
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_pos(screen_, 0, 0);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x10141F), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(screen_, 0, 0);
    lv_obj_set_style_radius(screen_, 0, 0);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text(title, "网络电台");
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);

    list_ = lv_list_create(screen_);
    lv_obj_set_width(list_, LV_HOR_RES - 20);
    lv_obj_set_height(list_, LV_VER_RES - 110);
    lv_obj_align(list_, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_set_style_border_width(list_, 0, 0);
    lv_obj_set_style_radius(list_, 8, 0);
    lv_obj_set_style_bg_color(list_, lv_color_hex(0x1A2130), 0);

    CreateControls();

    status_label_ = lv_label_create(screen_);
    lv_label_set_text(status_label_, "未播放");
    lv_obj_set_style_text_color(status_label_, lv_color_hex(0x8FA3BF), 0);
    lv_obj_align(status_label_, LV_ALIGN_BOTTOM_MID, 0, -18);

    timer_ = lv_timer_create(TimerCb, 1000, this);

    RefreshList();
    return true;
}

void RadioUi::CreateControls() {
    lv_obj_t* btn_bar = lv_obj_create(screen_);
    lv_obj_set_size(btn_bar, LV_HOR_RES - 20, 44);
    lv_obj_align(btn_bar, LV_ALIGN_BOTTOM_MID, 0, -56);
    lv_obj_set_style_bg_opa(btn_bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(btn_bar, 0, 0);
    lv_obj_set_style_radius(btn_bar, 0, 0);
    lv_obj_set_flex_flow(btn_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(btn_bar, 8, 0);
    lv_obj_set_style_pad_row(btn_bar, 4, 0);

    auto add_btn = [&](const char* text, lv_event_cb_t cb) {
        lv_obj_t* btn = lv_button_create(btn_bar);
        lv_obj_set_width(btn, LV_PCT(25));
        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, text);
        lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
        lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x2B3A55), 0);
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, this);
        return btn;
    };

    add_btn("上一个", [](lv_event_t* e) {
        RadioUi* self = (RadioUi*)lv_event_get_user_data(e);
        auto& store = GetStationStore();
        int n = (int)store.stations().size();
        if (n == 0) return;
        int idx = self->selected() - 1;
        if (idx < 0) idx = n - 1;
        self->set_selected(idx);
        GetRadio().play(store.stations()[idx].url.c_str());
        store.set_last_played(store.stations()[idx].url);
    });

    add_btn("播放", [](lv_event_t* e) {
        RadioUi* self = (RadioUi*)lv_event_get_user_data(e);
        auto& store = GetStationStore();
        int n = (int)store.stations().size();
        if (n == 0) return;
        int idx = self->selected();
        if (idx < 0) idx = 0;
        GetRadio().play(store.stations()[idx].url.c_str());
        store.set_last_played(store.stations()[idx].url);
    });

    add_btn("停止", [](lv_event_t* e) {
        GetRadio().stop();
    });

    add_btn("下一个", [](lv_event_t* e) {
        RadioUi* self = (RadioUi*)lv_event_get_user_data(e);
        auto& store = GetStationStore();
        int n = (int)store.stations().size();
        if (n == 0) return;
        int idx = self->selected() + 1;
        if (idx >= n) idx = 0;
        self->set_selected(idx);
        GetRadio().play(store.stations()[idx].url.c_str());
        store.set_last_played(store.stations()[idx].url);
    });

    lv_obj_add_event_cb(list_, [](lv_event_t* e) {
        if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
        lv_obj_t* btn = (lv_obj_t*)lv_event_get_target(e);
        // map clicked button back to station index
        lv_obj_t* parent = lv_obj_get_parent(btn);
        uint32_t idx = 0;
        lv_obj_t* child = lv_obj_get_child(parent, 0);
        while (child && child != btn) {
            idx++;
            child = lv_obj_get_child(parent, idx);
        }
        if (child == btn) {
            auto& store = GetStationStore();
            if ((int)idx < (int)store.stations().size()) {
                GetRadio().play(store.stations()[idx].url.c_str());
                store.set_last_played(store.stations()[idx].url);
            }
        }
    }, LV_EVENT_CLICKED, nullptr);
}

void RadioUi::RefreshList() {
    if (!list_) return;
    lv_obj_clean(list_);
    auto& store = GetStationStore();
    for (size_t i = 0; i < store.stations().size(); i++) {
        const Station& st = store.stations()[i];
        char text[128];
        snprintf(text, sizeof(text), "%s%s", st.name.c_str(),
                 st.is_podcast ? "  [播客]" : "");
        lv_obj_t* btn = lv_list_add_btn(list_, nullptr, text);
        lv_obj_set_style_text_color(btn, lv_color_white(), 0);
        if ((int)i == selected_) {
            lv_obj_add_state(btn, LV_STATE_CHECKED);
        }
    }
    lv_obj_update_layout(list_);
}

void RadioUi::SetStatusText(const char* text) {
    if (status_label_ && text) {
        lv_label_set_text(status_label_, text);
    }
}

void RadioUi::Show() {
    if (!screen_) return;
    lv_scr_load(screen_);
    shown_ = true;
}

void RadioUi::Hide() {
    if (!screen_ || !shown_) return;
    if (main_screen_) {
        lv_scr_load(main_screen_);
    }
    shown_ = false;
}

void RadioUi::OnTimer(lv_timer_t* timer) {
    (void)timer;
    MiniRadio& radio = GetRadio();
    const char* text = "未播放";
    switch (radio.state()) {
        case MiniRadio::State::Connecting: text = "连接中..."; break;
        case MiniRadio::State::Playing: text = "正在播放"; break;
        case MiniRadio::State::Error: text = "连接失败，重试中"; break;
        default: break;
    }
    SetStatusText(text);

    auto& store = GetStationStore();
    if (!store.last_played_url().empty()) {
        int idx = store.FindByUrl(store.last_played_url());
        if (idx >= 0 && idx != selected_) {
            selected_ = idx;
            RefreshList();
        }
    }
}

void RadioUi::TimerCb(lv_timer_t* timer) {
    RadioUi* self = (RadioUi*)lv_timer_get_user_data(timer);
    if (self) self->OnTimer(timer);
}


// global radio UI instance (set by main app)
RadioUi* g_radio_ui = nullptr;
}  // namespace mini_radio
