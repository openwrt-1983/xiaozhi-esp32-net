#include <esp_log.h>
#include <esp_err.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <driver/gpio.h>
#include <esp_event.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "application.h"
#include "board.h"
#include "mini_radio/radio_player.h"

#define TAG "main"

extern "C" void app_main(void)
{
    // Initialize NVS flash for WiFi configuration
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Erasing NVS flash to fix corruption");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Initialize and run the application
    auto& app = Application::GetInstance();
    app.Initialize();

    // mini-radio: init network radio player with the board speaker I2S pins
    {
        gpio_num_t bclk = GPIO_NUM_NC, ws = GPIO_NUM_NC, dout = GPIO_NUM_NC;
        auto codec = Board::GetInstance().GetAudioCodec();
        if (codec != nullptr) {
            codec->GetOutputI2sPins(bclk, ws, dout);
        }
        if (bclk != GPIO_NUM_NC && dout != GPIO_NUM_NC) {
            mini_radio::MiniRadio::Config rcfg;
            rcfg.bclk = bclk;
            rcfg.ws = ws;
            rcfg.dout = dout;
            if (!mini_radio::GetRadio().begin(rcfg)) {
                ESP_LOGE(TAG, "mini-radio init failed");
            } else {
                ESP_LOGI(TAG, "mini-radio ready");
            }
        } else {
            ESP_LOGW(TAG, "mini-radio: board does not expose speaker I2S pins");
        }
    }

    app.Run();  // This function runs the main event loop and never returns
}
