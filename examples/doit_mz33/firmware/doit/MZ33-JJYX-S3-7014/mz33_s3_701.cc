
#include "application.h"
#include "config.h"
#include "display/lcd_display.h"
#include "display/lv_display.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_jd9855.h"
#include "esp_lvgl_port_touch.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "mcp_server.h"
#include "wifi_board.h"

#include <wifi_station.h>
#include <ssid_manager.h>
#include "assets/lang_config.h"

#include <driver/spi_common.h>
#include <cJSON.h>
#include <esp_log.h>
#include "esp_lcd_touch_cst816d.h"
#include "mz_dz_display.hpp"
#include "power_manager.h"
#include "power_save_timer.h"
#include "mz33_light.h"
#include "vb_adapter.h"
#include "cl_ui.h"
#include "cl_ui_event.h"
#include "mz33_s3_701.h"
#include "system_info.h"
#include <esp_adc/adc_oneshot.h>

#define TAG "CustomBoard"

namespace {
constexpr int kAecDialogueMaxVolume = 50;

bool IsDialogueState(DeviceState state)
{
    return state == kDeviceStateListening || state == kDeviceStateSpeaking;
}

bool IsAecDialogueVolumeLimited()
{
    auto &app = Application::GetInstance();
    return app.GetAecMode() != kAecOff && IsDialogueState(app.GetDeviceState());
}

int ClampDialogueVolume(int volume)
{
    if (volume < 0) {
        return 0;
    }
    if (volume > 100) {
        return 100;
    }
    if (IsAecDialogueVolumeLimited() && volume > kAecDialogueMaxVolume) {
        return kAecDialogueMaxVolume;
    }
    return volume;
}
} // namespace


class CustomBlackLight : public PwmBacklight {
public:
	using PwmBacklight::PwmBacklight;
	void SetBrightnessTmp(uint8_t brightness)
	{
		PwmBacklight::SetBrightnessImpl(brightness);
	}
};


class CustomPowerSaveTimer : public PowerSaveTimer {
public:
    CustomPowerSaveTimer(int cpu_max_freq, int seconds_to_sleep = 20, int seconds_to_shutdown = -1)
        : PowerSaveTimer(cpu_max_freq, seconds_to_sleep, seconds_to_shutdown) {}

    void SetShutdownTime(int seconds_to_shutdown) {
		ESP_LOGI(TAG, "set shutdown time:%d", seconds_to_shutdown);
        seconds_to_shutdown_ = seconds_to_shutdown;
    }
private:
	int seconds_to_shutdown_;
};

void CustomBoard::InitializePowerManager()
{
	power_manager_ = new PowerManager(
		CHARGE_DETECT,
		VBAT_DETECT,
		670,	//3.97
		555,	//3.2
		bsp_adc_handle);
	power_manager_->OnLowBatteryRequest([]() {
		Application::GetInstance().PlaySound(Lang::Sounds::OGG_LOW_BATTERY);
	});
	power_manager_->OnShutdownRequest([this]() {
		ESP_LOGW(TAG, "Battery too low, power off now");
		cl_button_t btn_evt = {
			.scan_cnt = 0,
			.click_cnt = 1,
			.id = CL_UI_KEY_POWER,
			.event = CL_BTN_LONG_START,
			.stop_propagate = 0,
		};
		ui_key_msg(&btn_evt, NULL);
	});
}

void CustomBoard::InitializePowerSaveTimer()
{
	Settings setting("cl_ui", false);
	int shutdown_time = setting.GetInt("sleep", 300);
	ESP_LOGI(TAG, "set shutdown time:%d", shutdown_time);
	power_save_timer_ = new CustomPowerSaveTimer(-1, 10, shutdown_time);

	power_save_timer_->OnEnterSleepMode([this]()
										{
    ESP_LOGW(TAG, "Enabling sleep mode");
    // GetBacklight()->SetBrightness(10);
	});

	power_save_timer_->OnExitSleepMode([this]()
									   {
    ESP_LOGW(TAG, "Enabling sleep mode");
    GetBacklight()->RestoreBrightness(); });

	power_save_timer_->OnShutdownRequest([this]()
										 {
    ESP_LOGW(TAG, "PowerOff now");
    cl_button_t btn_evt = {
      .scan_cnt = 0,
      .click_cnt = 1,
      .id = CL_UI_KEY_POWER,
      .event = CL_BTN_LONG_START,
      .stop_propagate = 0,
    };
    ui_key_msg(&btn_evt, NULL); });
	power_save_mode_xz = 1;
	power_save_mode_ui = 1;
	power_save_timer_->SetEnabled(true);
}



void CustomBoard::ChangeVol(int val)
{
	auto codec = GetAudioCodec();
	int requested_volume = codec->output_volume() + val;
	int volume = ClampDialogueVolume(requested_volume);
	codec->SetOutputVolume(volume);
	if (volume < requested_volume && IsAecDialogueVolumeLimited()) {
		GetDisplay()->ShowNotification(Lang::Strings::AEC_VOLUME_LIMIT + std::to_string(kAecDialogueMaxVolume));
		return;
	}
	// GetDisplay()->ShowNotification(Lang::Strings::VOLUME + std::to_string(volume));
}

void CustomBoard::InitializeButtons()
{
	boot_button_.OnClick([this]()
	{
		cl_button_t btn_evt = {
			.scan_cnt = 0,
			.click_cnt = 1,
			.id = CL_UI_KEY_POWER,
			.event = CL_BTN_CLICK,
			.stop_propagate = 0,
		};
	ui_key_msg(&btn_evt, NULL);
	});

	boot_button_.OnPressRepeat([this](uint16_t count)
							   {
    if (count == 2){
		auto &app = Application::GetInstance();
		AecMode aec_mode = app.GetAecMode();
		if (aec_mode == kAecOff) {
			app.SetAecMode(kAecOnDeviceSide, true);
		} else {
			app.SetAecMode(kAecOff, true);
		}
    }

	if (count >= 3) {
      ResetWifiConfiguration();
    } });

	boot_button_.OnLongPress([this]()
	{
		cl_button_t btn_evt = {
			.scan_cnt = 0,
			.click_cnt = 1,
			.id = CL_UI_KEY_POWER,
			.event = CL_BTN_LONG_START,
			.stop_propagate = 0,
		};
		ui_key_msg(&btn_evt, NULL);
	});

	// 长按电源键满 10 秒强制关机: 先把关机指令发给 701(让从机同步断电/收尾), 延时后再拉低 GPIO0
	// 断开本机电源锁存。用于 UI 卡死/无法正常进关机页时的硬兜底。
	boot_button_.OnLongPressTime([this]()
	{
		ESP_LOGW(TAG, "Power key held 10s, force shutdown");
		// 用 vb_adapter_power_off 通知 701 关机(它会置 s_power_off_flag 停掉 KEEPALIVE 保活, 否则关机后
		// 保活 3s 无响应会拉 TX 把 701 重新唤醒)。701 独立供电, 收到指令后自己放提示音并断电。多发几次提高到达率。
		vb_adapter_power_off();
		for (int i = 0; i < 2; i++) {
			vb_api_power_off();
		}
		// GPIO0 只能切断 ESP32(主板)自身电源, 控制不了 701。短延时仅为确保关机指令已通过 UART 发完,
		// 再断开本机电源(send_block 已等过 701 回应, 此处只留少量余量)。
		vTaskDelay(pdMS_TO_TICKS(300));
		gpio_set_direction(GPIO_NUM_0, GPIO_MODE_OUTPUT);
		gpio_set_level(GPIO_NUM_0, 0);
	}, 10000);

	button_adc_config_t adc_cfg = {};
	adc_cfg.adc_channel = ADC_CHANNEL_3; // ADC1 channel 0 is GPIO1
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
	const adc_oneshot_unit_init_cfg_t init_config1 = {
		.unit_id = ADC_UNIT_2,
	};
	adc_oneshot_new_unit(&init_config1, &bsp_adc_handle);
	adc_cfg.adc_handle = &bsp_adc_handle;
#endif

	adc_cfg.button_index = BSP_ADC_BUTTON_UP;
	adc_cfg.min = 1620 - 200; // middle is 2410mV
	adc_cfg.max = 1620 + 200;
	adc_button_[0] = new AdcButton(adc_cfg);

	adc_cfg.button_index = BSP_ADC_BUTTON_DOWN;
	adc_cfg.min = 2165 - 200;
	adc_cfg.max = 2165 + 200;
	adc_button_[1] = new AdcButton(adc_cfg);

	adc_cfg.button_index = BSP_ADC_BUTTON_MODE;
	adc_cfg.min = 0; // middle is 820mV
	adc_cfg.max = 0 + 200;
	adc_button_[2] = new AdcButton(adc_cfg);

	auto volume_up_button = adc_button_[BSP_ADC_BUTTON_UP];
	volume_up_button->OnClick([this]()
	{
		cl_button_t btn_evt = {
			.scan_cnt = 0,
			.click_cnt = 1,
			.id = CL_UI_KEY_VOL_UP,
			.event = CL_BTN_CLICK,
			.stop_propagate = 0,
		  };
		ui_key_msg(&btn_evt, NULL);
		ChangeVol(10);
	});
	volume_up_button->OnLongPress([this]()
								  {
    cl_button_t btn_evt = {
      .scan_cnt = 0,
      .click_cnt = 1,
      .id = CL_UI_KEY_VOL_UP,
      .event = CL_BTN_LONG_START,
      .stop_propagate = 0,
    };
    ui_key_msg(&btn_evt, NULL); });

	auto volume_down_button = adc_button_[BSP_ADC_BUTTON_DOWN];
	volume_down_button->OnClick([this]()
	{
		cl_button_t btn_evt = {
			.scan_cnt = 0,
			.click_cnt = 1,
			.id = CL_UI_KEY_VOL_DOWN,
			.event = CL_BTN_CLICK,
			.stop_propagate = 0,
		  };
		ui_key_msg(&btn_evt, NULL);
		ChangeVol(-10);
	});
	volume_down_button->OnLongPress([this]()
									{
    cl_button_t btn_evt = {
      .scan_cnt = 0,
      .click_cnt = 1,
      .id = CL_UI_KEY_VOL_DOWN,
      .event = CL_BTN_LONG_START,
      .stop_propagate = 0,
    };
    ui_key_msg(&btn_evt, NULL); });

	auto volume_mode_button = adc_button_[BSP_ADC_BUTTON_MODE];
	volume_mode_button->OnClick([this]()
								{
                                ESP_LOGI(TAG, "mode OnClick");
                                cl_button_t btn_evt = {
                                    .scan_cnt = 0,
                                    .click_cnt = 1,
                                    .id = CL_UI_KEY_MODE,
                                    .event = CL_BTN_CLICK};
                                ui_key_msg(&btn_evt, NULL); });
	volume_mode_button->OnPressRepeat([this](uint16_t count)
						{
							if(count == 2){
								ESP_LOGI(TAG, "mode OnClick");
								cl_button_t btn_evt = {
									.scan_cnt = 0,
									.click_cnt = 2,
									.id = CL_UI_KEY_MODE,
									.event = CL_BTN_DOUBLE_CLICK};
								ui_key_msg(&btn_evt, NULL);
							}
						});
	// volume_mode_button->OnLongPress([this]()
									// {
    // ESP_LOGI(TAG, "mode OnLongPress");
    // static bool msc_enable = false;
    // if(msc_enable){
    //   msc_enable = false;
    //   zw_sdcard_usb_msc_disable();
    // }else{
    //   msc_enable = true;
    //   zw_sdcard_usb_msc_enable();
    // } });
}

void CustomBoard::InitializeI2c()
{
	i2c_master_bus_config_t i2c_bus_cfg1 = {
		.i2c_port = I2C_NUM_1,
		.sda_io_num = TP_SDA,
		.scl_io_num = TP_SCL,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.flags =
			{
				.enable_internal_pullup = 1,
			},
	};
	// 触摸i2c总线
	ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg1, &touch_i2c_bus_));
	if (TP_RST != GPIO_NUM_NC)
	{
		gpio_set_direction(TP_RST, GPIO_MODE_OUTPUT);
		gpio_set_level(TP_RST, 1);
		vTaskDelay(pdMS_TO_TICKS(10));
		gpio_set_level(TP_RST, 0);
		vTaskDelay(pdMS_TO_TICKS(10));
		gpio_set_level(TP_RST, 1);
		vTaskDelay(pdMS_TO_TICKS(110));
	}
}

void CustomBoard::InitializeSpi()
{
	ESP_LOGI(TAG, "Initialize QSPI bus");
	const spi_bus_config_t bus_config = {
		.data0_io_num = QSPI_PIN_NUM_LCD_DATA0,
		.data1_io_num = QSPI_PIN_NUM_LCD_DATA1,
		.sclk_io_num = QSPI_PIN_NUM_LCD_PCLK,
		.data2_io_num = QSPI_PIN_NUM_LCD_DATA2,
		.data3_io_num = QSPI_PIN_NUM_LCD_DATA3,
		.max_transfer_sz = 0,
	};
	ESP_ERROR_CHECK(
		spi_bus_initialize(QSPI_LCD_HOST, &bus_config, SPI_DMA_CH_AUTO));
}

void CustomBoard::Initializejd9855Display()
{

	esp_lcd_panel_handle_t panel = nullptr;

	const esp_lcd_panel_io_spi_config_t io_config = {
		.cs_gpio_num = QSPI_PIN_NUM_LCD_CS,
		.dc_gpio_num = GPIO_NUM_NC,
		.spi_mode = 0,
		.pclk_hz = 80 * 1000 * 1000,
		.trans_queue_depth = 10,
		.on_color_trans_done = NULL,
		.user_ctx = NULL,
		.lcd_cmd_bits = 32,
		.lcd_param_bits = 8,
		.flags =
			{
				.quad_mode = true,
			},
	};
	ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(
		(esp_lcd_spi_bus_handle_t)QSPI_LCD_HOST, &io_config, &lcd_panel_io_));

	jd9855_vendor_config_t vendor_config = {
		.flags =
			{
				.use_qspi_interface = 1,
			},
	};
	ESP_LOGD(TAG, "Install LCD driver");
	const esp_lcd_panel_dev_config_t panel_config = {
		.reset_gpio_num = QSPI_PIN_NUM_LCD_RST,
		.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
		.bits_per_pixel = 16,
		.vendor_config = &vendor_config,
	};
	vTaskDelay(pdMS_TO_TICKS(10));
	esp_lcd_new_panel_jd9855(lcd_panel_io_, &panel_config, &panel);

	esp_lcd_panel_reset(panel);
	esp_lcd_panel_disp_on_off(panel, true);
	esp_lcd_panel_init(panel);

	auto& ssid_manager = SsidManager::GetInstance();
    auto ssid_list = ssid_manager.GetSsidList();
    if (ssid_list.empty()) {
        wifi_config_mode_ = true;
    }

	display_ = new MzDzDisplay(
		lcd_panel_io_, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X,
		DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY, "home", wifi_config_mode_);
}

void CustomBoard::StartNetwork() {
	uint8_t times = 6;
	while (times-- && strcmp(cl_ui_get_curr_page(), "home") != 0) {
		vTaskDelay(pdMS_TO_TICKS(1000));
	}
    WifiBoard::StartNetwork();
}

bool CustomBoard::IsAiEnabled() {
	// 默认开启AI; 用户在设置里关闭后写入 ai_enable=0
	Settings setting("cl_ui");
	return setting.GetInt("ai_enable", 1) != 0;
}

// net_fail卡片用户选择: 0=未选 1=取消(走原配网流程) 2=关闭AI
static volatile int s_net_fail_choice = 0;

void net_fail_set_choice(int choice) {
	s_net_fail_choice = choice;
}

bool CustomBoard::OnWifiConnectFailed() {
	// 已配网却连不上WiFi: 弹卡片让用户决定, 替代默认的"默默进配网模式"。
	//   取消   -> 返回false, 由基类走原来的配网流程(EnterWifiConfigMode)
	//   关闭AI -> 持久写 ai_enable=0, 返回true结束联网; Application::Start 随后复检 IsAiEnabled 进idle
	ESP_LOGW(TAG, "WiFi connect failed, show net_fail card for user decision");
	s_net_fail_choice = 0;
	xz_ui_evt_send(CL_UI_EVENT_PAGE_CHANGE, (void *)"net_fail", sizeof("net_fail"));
	while (s_net_fail_choice == 0) {
		vTaskDelay(pdMS_TO_TICKS(100));
	}
	if (s_net_fail_choice == 2) {
		ESP_LOGW(TAG, "User chose to disable AI");
		return true;
	}
	ESP_LOGW(TAG, "User chose cancel, fall back to wifi config mode");
	return false;
}

void CustomBoard::InitializeTouch()
{
	esp_lcd_panel_io_i2c_config_t io_config = {
		.dev_addr = ESP_LCD_TOUCH_IO_I2C_CST816D_ADDRESS,
		.on_color_trans_done = 0,
		.user_ctx = 0,
		.control_phase_bytes = 1,
		.dc_bit_offset = 0,
		.lcd_cmd_bits = 8,
		.lcd_param_bits = 0,
		.flags =
			{
				.dc_low_on_data = 0,
				.disable_control_phase = 1,
			},
		.scl_speed_hz = 400000};
	esp_lcd_panel_io_handle_t touch_panel_io;
	esp_lcd_new_panel_io_i2c(touch_i2c_bus_, &io_config, &touch_panel_io);

	esp_lcd_touch_config_t tp_cfg = {
		.x_max = DISPLAY_WIDTH,
		.y_max = DISPLAY_HEIGHT,
		.rst_gpio_num = TP_RST,
		.int_gpio_num = GPIO_NUM_NC,
		.levels =
			{
				.reset = 0,
				.interrupt = 0,
			},
		.flags =
			{
				.swap_xy = false,
				.mirror_x = false,
				.mirror_y = false,
			},
		.interrupt_callback = NULL,
	};

	esp_lcd_touch_handle_t tp;
	esp_lcd_touch_new_i2c_cst816d(touch_panel_io, &tp_cfg, &tp);
	lvgl_port_touch_cfg_t tp_port_cfg = {
		.disp = lv_display_get_default(),
		.handle = tp,
		.scale = {1, 1},
	};
	touch = lvgl_port_add_touch(&tp_port_cfg);
	lv_indev_add_event_cb(touch, [](lv_event_t *e)
						  {
    auto this_ = (CustomBoard *)lv_event_get_user_data(e);
    this_->wakeUpPowerSaveTimer(); }, LV_EVENT_PRESSED, this);
}

extern "C" void cl_ui_set_countdown(uint32_t ms);
void CustomBoard::InitializeMcp()
{
	McpServer::GetInstance().AddTool(
		"self.get_current_version", "Gets the current version.", PropertyList(),
		[](const PropertyList &properties) -> ReturnValue
		{
			auto ota = Application::GetInstance().GetCustomOta();
			ota.CheckVersion();
			auto version = ota.GetCurrentVersion();
			ESP_LOGI(TAG, "Current version: %s", version.c_str());
			return "{\"version\": \"" + version + "\"}";
		});
	McpServer::GetInstance().AddTool(
		"self.get_new_version", "Gets the new version.", PropertyList(),
		[](const PropertyList &properties) -> ReturnValue
		{
			auto ota = Application::GetInstance().GetCustomOta();
			ota.CheckVersion();
			auto new_version = ota.GetFirmwareVersion();
			ESP_LOGI(TAG, "New version: %s", new_version.c_str());
			return "{\"new_version\": \"" + new_version + "\"}";
		});
	McpServer::GetInstance().AddTool(
		"self.upgrade",
		"Starts the OTA upgrade process. This will check for updates and "
		"perform the upgrade if a new version is available.",
		PropertyList(), [](const PropertyList &properties) -> ReturnValue
		{
        Application::GetInstance().StartCheckNewVersionForCustom();
        return true; });

	McpServer::GetInstance().AddTool(
		"self.countdown_set",
		"Set a countdown timer. Minimum of 10 seconds.",
		PropertyList({
			Property("hour", kPropertyTypeInteger, 0, 24),
			Property("min", kPropertyTypeInteger, 0, 59),
			Property("sec", kPropertyTypeInteger, 0, 60)
		}),
		[](const PropertyList &properties) -> ReturnValue
		{
			int hour = properties["hour"].value<int>();
			int min = properties["min"].value<int>();
			int sec = properties["sec"].value<int>();
			uint32_t time_sec = hour * 3600UL + min * 60UL + sec;
			uint32_t time_ms = time_sec * 1000;
			if (time_ms <= 0)
			{
				return false;
			}

			ESP_LOGI(TAG, "Set countdown to %lu seconds", time_sec);
			cl_ui_set_countdown(time_ms);
			// lv_event_system_send_async(CL_UI_EVENT_SET_COUNTDOWN, &time_ms, sizeof(time_ms));
			return true;
		});

	McpServer::GetInstance().AddTool(
		"self.alarm_add",
		"Add an alarm. You can set the specific time and repeating days. Mode: \"once\", \"everyday\", or a string representing weekdays, e.g., \"1\" for Monday, \"1357\" for Monday, Wednesday, Friday, and Sunday.",
		PropertyList({
			Property("hour", kPropertyTypeInteger, 0, 23),
			Property("min", kPropertyTypeInteger, 0, 59),
			Property("repeated", kPropertyTypeString, "once")
		}),
		[](const PropertyList &properties) -> ReturnValue
		{
			int hour = properties["hour"].value<int>();
			int min = properties["min"].value<int>();
			auto mode_str = properties["repeated"].value<std::string>();

			int alarm_num = vb_alarm_get_info(NULL);
			if (alarm_num >= 5)
			{
				return "{\"result\": \"fail\", \"reason\": \"You can only set up to 5 alarms\"}";
			}

			// 从字符串提取周期
			uint8_t mode = 0;
			if (mode_str == "once") {
				mode = 0; // 单次
			} else if (mode_str == "everyday") {
				mode = ALARM_MODE_EVERY_DAY; // 每天
			} else {
				// mode_str字符串应为包含1~7的数字, 代表周一~周日
				for (char ch : mode_str) {
					switch (ch) {
						case '1': mode |= ALARM_MODE_EVERY_MONDAY; break;
						case '2': mode |= ALARM_MODE_EVERY_TUESDAY; break;
						case '3': mode |= ALARM_MODE_EVERY_WEDNESDAY; break;
						case '4': mode |= ALARM_MODE_EVERY_THURSDAY; break;
						case '5': mode |= ALARM_MODE_EVERY_FRIDAY; break;
						case '6': mode |= ALARM_MODE_EVERY_SATURDAY; break;
						case '7': mode |= ALARM_MODE_EVERY_SUNDAY; break;
						default: break;
					}
				}
			}

			alarm_transfer_t alarm = {};
			alarm.hour = hour;
			alarm.min = min;
			alarm.sec = 0;
			alarm.mode = mode;
			alarm.sw = 1;
			int ret = vb_alarm_add(&alarm);

			if (ret >= 0) {
				ESP_LOGI(TAG, "Alarm added: %02d:%02d (mode=%d)", hour, min, mode);
				return "{\"result\": \"success\"}";
			} else {
				ESP_LOGE(TAG, "Add alarm failed");
				return "{\"result\": \"fail\"}";
			}
		});

	// 新增: 查询所有闹钟的工具
	McpServer::GetInstance().AddTool(
		"self.get_alarms",
		"Get the list of all alarms. Returns an array of alarms with hour, min, mode, enabled, and repeated fields (repeated: \"once\", \"everyday\", or weekday string).",
		PropertyList(),
		[](const PropertyList &properties) -> ReturnValue
		{
			alarm_transfer_t *alarms;
			int alarm_num = vb_alarm_get_info(&alarms);

			std::string json = "{\"alarms\":[";
			for (int i = 0; i < alarm_num; ++i) {
				const alarm_transfer_t& alarm = alarms[i];
				if (i != 0) json += ",";

				std::string repeated_str;
				uint8_t mode = alarm.mode;
				if (mode == 0) {
					repeated_str = "once";
				} else if (mode == ALARM_MODE_EVERY_DAY) {
					repeated_str = "everyday";
				} else {
					// 解析出1~7的字符串
					if (mode & ALARM_MODE_EVERY_MONDAY)    repeated_str += "1";
					if (mode & ALARM_MODE_EVERY_TUESDAY)   repeated_str += "2";
					if (mode & ALARM_MODE_EVERY_WEDNESDAY) repeated_str += "3";
					if (mode & ALARM_MODE_EVERY_THURSDAY)  repeated_str += "4";
					if (mode & ALARM_MODE_EVERY_FRIDAY)    repeated_str += "5";
					if (mode & ALARM_MODE_EVERY_SATURDAY)  repeated_str += "6";
					if (mode & ALARM_MODE_EVERY_SUNDAY)    repeated_str += "7";
				}

				char buf[128];
				snprintf(buf, sizeof(buf),
					"\"index\":%d,\"hour\":%d,\"min\":%d,\"mode\":%d,\"enabled\":%d,\"repeated\":\"%s\"",
					alarm.index, alarm.hour, alarm.min, alarm.mode, alarm.sw, repeated_str.c_str());
				json += "{"; json += buf; json += "}";
			}
			json += "]}";
			return json;
		});

	// 新增: 删除闹钟的工具
	// 注意：使用此工具删除闹钟时，应先通过 self.get_alarms 查询获取所有闹钟的列表，根据需要删除的闹钟的 index 字段进行删除
	McpServer::GetInstance().AddTool(
		"self.alarm_delete",
		"Delete an alarm by its index. You must first query all alarms with self.get_alarms to get the correct index.",
		PropertyList({
			Property("index", kPropertyTypeInteger, 0, 4)
		}),
		[](const PropertyList& properties) -> ReturnValue {
			int index = properties["index"].value<int>();

			int ret = vb_alarm_del(index);
			if (ret == 0) {
				ESP_LOGI(TAG, "Alarm deleted: index=%d", index);
				return "{\"result\": \"success\"}";
			} else {
				ESP_LOGE(TAG, "Delete alarm failed. index=%d", index);
				return "{\"result\": \"fail\"}";
			}
		});

	// 新增: 关机 MCP 工具
	McpServer::GetInstance().AddTool(
		"self.shutdown",
		"Shutdown (power off) the device immediately.",
		PropertyList(),
		[](const PropertyList& properties) -> ReturnValue {
			cl_button_t btn_evt = {
				.scan_cnt = 0,
				.click_cnt = 1,
				.id = CL_UI_KEY_POWER,
				.event = CL_BTN_LONG_START,
				.stop_propagate = 0,
			};
			ui_key_msg(&btn_evt, NULL);
			return "{\"result\":\"shutdown requested\"}";
	});

	// 新增: 音乐列表相关 MCP 工具 (SD/TF卡音乐)
	// 获取音乐列表（从设备同步）
	McpServer::GetInstance().AddTool(
		"self.music_fetch",
		"Optionally refresh and re-synchronize the music list from SD/TF card. This is a manual refresh tool kept for compatibility. Usually self.music_get_list can be called directly.",
		PropertyList(),
		[](const PropertyList& properties) -> ReturnValue {
			auto& board = static_cast<CustomBoard&>(Board::GetInstance());
			bool success = board.FetchMusicList();

			if (success) {
				uint32_t total = board.GetMusicTotalCount();
				uint32_t cached = board.GetMusicCachedCount();
				char buf[160];
				snprintf(buf, sizeof(buf),
						 "{\"result\":\"success\",\"total\":%lu,\"cached\":%lu,\"complete\":%s,\"cache_full\":%s}",
						 total,
						 cached,
						 board.IsMusicListComplete() ? "true" : "false",
						 board.IsMusicCacheFull() ? "true" : "false");
				ESP_LOGI(TAG, "Music list fetched: total=%lu cached=%lu complete=%d full=%d",
						 total, cached, board.IsMusicListComplete(), board.IsMusicCacheFull());
				return std::string(buf);
			} else {
				ESP_LOGE(TAG, "Failed to fetch music list");
				return "{\"result\":\"fail\",\"reason\":\"Failed to fetch music list\"}";
			}
		});

	// 获取已缓存的音乐列表
	McpServer::GetInstance().AddTool(
		"self.music_get_list",
		"Get the music list from SD/TF card. Returns songs with index and name, together with total count and how many were returned this time. IMPORTANT: if has_more is true or result is partial, the list is incomplete and you must continue calling this tool with next_offset and count until has_more is false before concluding that a song does not exist.",
		PropertyList({
			Property("offset", kPropertyTypeInteger, 0, 0, 9999),
			Property("count", kPropertyTypeInteger, 500, 1, 1000)
		}),
		[](const PropertyList& properties) -> ReturnValue {
			auto& board = static_cast<CustomBoard&>(Board::GetInstance());

			if (!board.EnsureMusicListSynced()) {
				return "{\"result\":\"fail\",\"reason\":\"Failed to synchronize music list\"}";
			}

			size_t total = board.GetMusicTotalCount();
			size_t cached = board.GetMusicCachedCount();
			size_t offset = static_cast<size_t>(properties["offset"].value<int>());
			size_t count = static_cast<size_t>(properties["count"].value<int>());
			size_t start = offset < cached ? offset : cached;
			size_t max_items = count;
			size_t returned = 0;
			size_t next_offset = start;
			constexpr size_t kTargetJsonSize = 5120; // 目标JSON大小约5KB
			constexpr size_t kJsonOverheadBudget = 256;
			const size_t songs_budget = kTargetJsonSize > kJsonOverheadBudget ? (kTargetJsonSize - kJsonOverheadBudget) : kTargetJsonSize;

			struct SongItem {
				uint32_t index;
				std::string name;
			};
			std::vector<SongItem> songs;
			songs.reserve(max_items);

			struct PageBuildContext {
				std::vector<SongItem> *songs;
				size_t *returned;
				size_t *next_offset;
				size_t budget;
				size_t used_bytes = 0;
			} ctx;
			ctx.songs = &songs;
			ctx.returned = &returned;
			ctx.next_offset = &next_offset;
			ctx.budget = songs_budget;
			ctx.used_bytes = 0;

			vb_adapter_music_cache_foreach(start, max_items,
				[](uint32_t index, const vb_music_name_t *name, void *user_arg) {
					auto *ctx = static_cast<PageBuildContext*>(user_arg);
					if (ctx == nullptr || ctx->songs == nullptr || ctx->returned == nullptr || ctx->next_offset == nullptr) {
						return;
					}

					SongItem song = {
						.index = index,
					};
					if (name != nullptr && name->data != nullptr && name->len > 0) {
						song.name.assign(name->data, name->len);
					}

					cJSON *item = cJSON_CreateObject();
					if (item == nullptr) {
						return;
					}
					cJSON_AddNumberToObject(item, "index", static_cast<double>(song.index));
					cJSON_AddStringToObject(item, "name", song.name.c_str());
					char *item_json = cJSON_PrintUnformatted(item);
					cJSON_Delete(item);
					if (item_json == nullptr) {
						return;
					}

					size_t extra = strlen(item_json);
					if (*ctx->returned > 0) {
						extra += 1; // comma between array items
					}
					bool fits = (*ctx->returned == 0) || (ctx->used_bytes + extra <= ctx->budget);
					cJSON_free(item_json);

					if (!fits) {
						return;
					}

					ctx->used_bytes += extra;
					ctx->songs->push_back(std::move(song));
					*ctx->returned += 1;
					*ctx->next_offset = static_cast<size_t>(index) + 1;
				},
				&ctx);

			bool has_more = next_offset < cached;
			cJSON *root = cJSON_CreateObject();
			cJSON *songs_array = cJSON_CreateArray();
			if (root == nullptr || songs_array == nullptr) {
				if (songs_array != nullptr) {
					cJSON_Delete(songs_array);
				}
				if (root != nullptr) {
					cJSON_Delete(root);
				}
				return "{\"result\":\"fail\",\"reason\":\"Failed to build music list json\"}";
			}

			cJSON_AddStringToObject(root, "result", has_more ? "partial" : "success");
			cJSON_AddNumberToObject(root, "total", static_cast<double>(total));
			cJSON_AddNumberToObject(root, "cached", static_cast<double>(cached));
			cJSON_AddBoolToObject(root, "complete", board.IsMusicListComplete());
			cJSON_AddBoolToObject(root, "cache_full", board.IsMusicCacheFull());
			cJSON_AddNumberToObject(root, "offset", static_cast<double>(start));
			cJSON_AddNumberToObject(root, "count", static_cast<double>(count));
			cJSON_AddNumberToObject(root, "returned", static_cast<double>(returned));
			cJSON_AddBoolToObject(root, "has_more", has_more);
			cJSON_AddNumberToObject(root, "next_offset", static_cast<double>(next_offset));
			if (has_more) {
				cJSON_AddStringToObject(root, "message", "List is incomplete. Continue calling self.music_get_list with next_offset and count until has_more is false before deciding whether a song exists.");
			}
			cJSON_AddItemToObject(root, "songs", songs_array);

			for (const auto& song : songs) {
				cJSON *item = cJSON_CreateObject();
				if (item == nullptr) {
					cJSON_Delete(root);
					return "{\"result\":\"fail\",\"reason\":\"Failed to build music list json\"}";
				}
				cJSON_AddNumberToObject(item, "index", static_cast<double>(song.index));
				cJSON_AddStringToObject(item, "name", song.name.c_str());
				cJSON_AddItemToArray(songs_array, item);
			}

			char *json_str = cJSON_PrintUnformatted(root);
			cJSON_Delete(root);
			if (json_str == nullptr) {
				return "{\"result\":\"fail\",\"reason\":\"Failed to serialize music list json\"}";
			}
			std::string json(json_str);
			cJSON_free(json_str);
			ESP_LOGI(TAG, "Returned music list page: offset=%u count=%u returned=%u next_offset=%u cached=%u total=%u complete=%d full=%d",
					 static_cast<unsigned>(start),
					 static_cast<unsigned>(count),
					 static_cast<unsigned>(returned),
					 static_cast<unsigned>(next_offset),
					 static_cast<unsigned>(cached),
					 static_cast<unsigned>(total),
					 board.IsMusicListComplete(),
					 board.IsMusicCacheFull());
			// ESP_LOGI(TAG, "music_get_list json: %s", json.c_str());
			return json;
		});

	// 按索引播放音乐
	McpServer::GetInstance().AddTool(
		"self.music_play_by_index",
		"Play a music from SD/TF card by its index. Use this to play local music files stored on the TF/SD card. You should get the music list first using self.music_get_list to see available songs. IMPORTANT: when searching a song by name, if self.music_get_list returns has_more=true or result=partial, keep fetching until the list is complete before deciding the song is absent; then play by index.",
		PropertyList({
			Property("index", kPropertyTypeInteger, 0, 9999)
		}),
		[](const PropertyList& properties) -> ReturnValue {
			uint32_t index = properties["index"].value<int>();
			auto &app = Application::GetInstance();
			if (app.GetDeviceState() == kDeviceStateListening || app.GetDeviceState() == kDeviceStateSpeaking)
			{
				app.StopListening();
				app.Close();
			}
			// 显式指定播放曲目时, 取消"唤醒后恢复上一首": 否则在放歌时唤醒, 随后 idle 触发的
			// set_music_play(1) 会用701暂停时保存的旧曲目状态覆盖/打断本次 play_by_index,
			// 导致实际不播放(仅"播放中唤醒"复现; 不播放时唤醒因标志本就为false而正常)。
			static_cast<CustomBoard &>(Board::GetInstance()).resume_music_after_wakeup_ = false;
			vb_api_music_play_by_index(index);
			ESP_LOGI(TAG, "Playing music by index: %lu", index);

			char buf[64];
			snprintf(buf, sizeof(buf), "{\"result\":\"success\",\"index\":%lu}", index);
			return std::string(buf);
		});

	// // 音乐控制（播放/暂停）
	// McpServer::GetInstance().AddTool(
	// 	"self.music_play",
	// 	"Control SD/TF card music playback. Set play to true to play/resume music from TF card, false to pause.",
	// 	PropertyList({
	// 		Property("play", kPropertyTypeBoolean, true)
	// 	}),
	// 	[](const PropertyList& properties) -> ReturnValue {
	// 		bool play = properties["play"].value<bool>();
	// 		vb_api_set_music_play(play ? 1 : 0);
	// 		ESP_LOGI(TAG, "Music play: %d", play);

	// 		char buf[64];
	// 		snprintf(buf, sizeof(buf), "{\"result\":\"success\",\"play\":%s}", play ? "true" : "false");
	// 		return std::string(buf);
	// 	});

	// 下一首/上一首
	McpServer::GetInstance().AddTool(
		"self.music_next_prev",
		"Switch to next or previous music on SD/TF card. Use this to navigate between songs stored on the TF/SD card. Set next to true for next song, false for previous song.",
		PropertyList({
			Property("next", kPropertyTypeBoolean, true)
		}),
		[](const PropertyList& properties) -> ReturnValue {
			bool next = properties["next"].value<bool>();
			// 同 play_by_index: 显式切歌时取消"唤醒后恢复", 避免随后的 set_music_play(1) 打断本次切歌。
			static_cast<CustomBoard &>(Board::GetInstance()).resume_music_after_wakeup_ = false;
			vb_api_set_music_next_prev(next ? 1 : 0);
			ESP_LOGI(TAG, "Music %s", next ? "next" : "previous");

			char buf[64];
			snprintf(buf, sizeof(buf), "{\"result\":\"success\",\"direction\":\"%s\"}", next ? "next" : "previous");
			return std::string(buf);
		});

	// 设置音乐模式（蓝牙/TF卡）
	McpServer::GetInstance().AddTool(
		"self.music_set_mode",
		"Set music source mode. Use 1 for TF card mode (本地音乐/卡里音乐), 0 for Bluetooth mode (蓝牙音乐). When user mentions '卡里的', 'TF卡', '本地音乐', switch to mode 1.",
		PropertyList({
			Property("mode", kPropertyTypeInteger, 0, 1)
		}),
		[](const PropertyList& properties) -> ReturnValue {
			int mode = properties["mode"].value<int>();
			vb_api_set_music_mode(static_cast<vb_music_mode_t>(mode));
			ESP_LOGI(TAG, "Music mode set to: %d", mode);

			char buf[64];
			snprintf(buf, sizeof(buf), "{\"result\":\"success\",\"mode\":%d}", mode);
			return std::string(buf);
		});
}

void CustomBoard::InitStrip()
{
	led_strip_ = new MZ33Light(GPIO_NUM_45, GPIO_NUM_46, 8);
}

// 响铃保底轮询: 701 的响铃事件是"到点推一次", 若 ESP32 在那一刻漏收(丢包/启动窗口/卡顿),
// 之后既不会重推也无补查, 会出现"701 在响、UI 进不去响铃页、闹钟关不掉"。这里低频主动查询
// 701 实际响铃状态, 一旦在响而当前不在响铃页(且非启动/关机页), 就异步投递切入响铃页兜底。
void CustomBoard::InitializeAlarmWatchdog()
{
	xTaskCreate([](void *arg) {
		for (;;) {
			vTaskDelay(pdMS_TO_TICKS(5000));
			if (vb_alarm_ring_get() != 1) {
				continue;
			}
			const char *cur = cl_ui_get_curr_page();
			if (cur != nullptr
				&& strcmp(cur, "alarm_ring") != 0
				&& strcmp(cur, "startup") != 0
				&& strcmp(cur, "power_off") != 0) {
				ESP_LOGW(TAG, "Alarm ringing but not on ring page(%s), force switch", cur);
				xz_ui_evt_send(CL_UI_EVENT_PAGE_CHANGE, (void *)"alarm_ring", sizeof("alarm_ring"));
			}
		}
	}, "alarm_watchdog", 4096, this, 2, nullptr);
}

void CustomBoard::RegisterVBEvent()
{
	vb_event_register(VB_EVT_WAKE_WORD, [](uint32_t event, void *data, uint16_t len, void *arg)
					  {
    auto board = static_cast<CustomBoard *>(arg);
	// AI关闭时完全不响应唤醒词(连提示音也不播)
	if (!board->IsAiEnabled())
	{
		return;
	}
	auto& wifi_station = WifiStation::GetInstance();
	if (!wifi_station.IsConnected())
	{
		Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
		return;
	}

    auto& app = Application::GetInstance();
    app.Schedule([board]() {
        auto& app = Application::GetInstance();
        // 通话中再次唤醒只打断回答，保留首次唤醒前的音乐播放状态。
        if (app.GetDeviceState() == kDeviceStateIdle) {
            board->resume_music_after_wakeup_ = vb_api_get_play_status() != 0;
            wakeup_ai();
        }
        app.WakeWordInvoke("你好");
    }); }, this);

	// vb_event_register(VB_EVT_BATTERY_LEVEL, [](uint32_t event, void *data, uint16_t len, void *arg)
	// 				  {
    // auto board = static_cast<CustomBoard *>(arg);
    // int val = *((int*)data);
    // board->battery_level_ = val;
    // }, this);

	vb_event_register(VB_EVT_CHARGE_STATUS, [](uint32_t event, void *data, uint16_t len, void *arg)
					  {
    auto board = static_cast<CustomBoard *>(arg);
    int val = *((int*)data);
    board->charging_ = val==1?true:false;
	ESP_LOGI(TAG, "Charge: %d", val);
    }, this);

	vb_event_register(VB_EVT_VOL_CHANGE, [](uint32_t event, void *data, uint16_t len, void *arg)
					  {
    auto board = static_cast<CustomBoard *>(arg);
    if (board == nullptr || data == nullptr || len < sizeof(uint8_t)) {
        return;
    }

    uint8_t volume = *((uint8_t *)data);
    if (!IsAecDialogueVolumeLimited() || volume <= kAecDialogueMaxVolume) {
        return;
    }

    auto codec = board->GetAudioCodec();
    if (codec == nullptr) {
        return;
    }

    codec->SetOutputVolume(kAecDialogueMaxVolume);
    auto display = board->GetDisplay();
    if (display != nullptr) {
        display->ShowNotification(Lang::Strings::AEC_VOLUME_LIMIT + std::to_string(kAecDialogueMaxVolume));
    }
    }, this);
}

bool CustomBoard::ReadBatteryLevel(int &battery_percent)
{
	if (power_manager_ == nullptr) {
		return false;
	}

	battery_percent = power_manager_->GetBatteryLevel();
	battery_level_ = battery_percent;
	return true;
}

bool CustomBoard::GetBatteryLevel(int &level, bool& charging, bool& discharging)
{
	if (power_manager_ == nullptr) {
		return false;
	}

	level = power_manager_->GetBatteryLevel();
	battery_level_ = level;
	charging = power_manager_->IsCharging();
	discharging = power_manager_->IsDischarging();
	charging_ = charging;
	return true;
}

bool CustomBoard::FetchMusicList()
{
    return vb_adapter_music_cache_refresh(5000) == 0;
}

bool CustomBoard::EnsureMusicListSynced()
{
    uint32_t remote_total = 0;
    if (vb_adapter_music_cache_get_remote_total(&remote_total) != 0) {
        return false;
    }

    uint32_t cached = GetMusicCachedCount();
    bool cache_full = IsMusicCacheFull();
    if (remote_total != cached && !cache_full) {
        if (!FetchMusicList()) {
            return false;
        }
    }

    return IsMusicListValid();
}

const std::vector<MusicInfo>& CustomBoard::GetMusicList() const
{
    music_list_view_.clear();
    music_list_view_.reserve(GetMusicCachedCount());

    struct BuildContext {
        std::vector<MusicInfo> *items;
    } ctx;
    ctx.items = &music_list_view_;

    vb_adapter_music_cache_foreach(0, GetMusicCachedCount(),
        [](uint32_t index, const vb_music_name_t *name, void *user_arg) {
            auto *ctx = static_cast<BuildContext*>(user_arg);
            MusicInfo info;
            info.index = index;
            if (name != nullptr && name->data != nullptr && name->len > 0) {
                info.name.assign(name->data, name->len);
            }
            ctx->items->push_back(std::move(info));
        },
        &ctx);

    return music_list_view_;
}

uint32_t CustomBoard::GetMusicTotalCount() const
{
    return vb_adapter_music_cache_get_total();
}

bool CustomBoard::IsMusicListValid() const
{
    return vb_adapter_music_cache_is_valid();
}

bool CustomBoard::IsMusicListComplete() const
{
    return vb_adapter_music_cache_is_complete();
}

bool CustomBoard::IsMusicCacheFull() const
{
    return vb_adapter_music_cache_is_full();
}

uint32_t CustomBoard::GetMusicCachedCount() const
{
    return vb_adapter_music_cache_get_cached_count();
}

CustomBoard::CustomBoard() : boot_button_(BOOT_BUTTON_GPIO, false, 2000, 0, false), audio_codec_(VB6824_RX, VB6824_TX)
{
	auto bl = static_cast<CustomBlackLight*>(GetBacklight());
	// 初始化充电引脚
	gpio_config_t io_conf = {};
	io_conf.intr_type = GPIO_INTR_DISABLE;
	io_conf.mode = GPIO_MODE_INPUT;
	io_conf.pin_bit_mask = (1ULL << CHARGE_DETECT);
	io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
	io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
	gpio_config(&io_conf);

	char _bt_name[32] = {0};
	vb_api_get_bt_name(_bt_name, sizeof(_bt_name));
	if (strcmp(_bt_name, VB_CODEC_BT_NAME) != 0)
	{
		ESP_LOGW(TAG, "Setting Bluetooth name(%s) to: %s", _bt_name, VB_CODEC_BT_NAME);
		vb_api_set_bt_name(VB_CODEC_BT_NAME, strlen(VB_CODEC_BT_NAME));
	}

	InitializePowerSaveTimer();
	InitializeButtons();
	InitializePowerManager();
	InitializeI2c();
	InitializeSpi();
	bl->SetBrightnessTmp(0);
	Initializejd9855Display();
	InitializeTouch();
	bl->RestoreBrightness();
	InitializeMcp();
	InitStrip();
	RegisterVBEvent();
	InitializeAlarmWatchdog();

	led_strip_->StripSetMode(Mode::CUSTOM);
	vb_event_register(VB_EVT_FFT, [](uint32_t id, void *pdata, uint16_t len, void *arg)
					  {
    static uint32_t num = 300;
    static int32_t last_sum = 0;
    static int32_t last_max_idx = 0;
    static uint32_t hue_idx = 1;
    int16_t *data = (int16_t *)pdata;
    uint16_t hue[] = {0, 120, 240, 60, 180, 300};
    uint32_t max = 0;
    int32_t max_idx = 0;
    auto board = static_cast<CustomBoard *>(arg);
    int32_t sum = 0;
    for (size_t i = 0; i < len; i++){
      sum += data[i];
      if(data[i] > max){
        max = data[i];
        max_idx = i;
      }
    }
    if((sum > (last_sum + 1500) || sum < (last_sum - 1500)) || (sum > 800 && (max_idx > (last_max_idx+1) || max_idx < (last_max_idx-1)))){
      last_max_idx = max_idx;
      hue_idx = rand()%(sizeof(hue)/sizeof(hue[0]));
    }
    last_sum = sum;

    RgbColor color = {0, 0, 0};
    color = MZ33Light::HSV(hue[hue_idx], 1.0, 1.0);
    for (size_t i = 0; i < 4; i++)
    {
      if(sum > i*num){
        board->led_strip_->StripSetColor((i + 1)%8, color);
        board->led_strip_->StripSetColor((7 - i + 1)%8, color);
      }else{
        board->led_strip_->StripSetColor((i + 1)%8, {0, 0, 0});
        board->led_strip_->StripSetColor((7 - i + 1)%8, {0, 0, 0});
      }
    } }, this);

	// vTaskDelay(pdMS_TO_TICKS(6000));  //等开机动画
}

AudioCodec *CustomBoard::GetAudioCodec()
{
	return &audio_codec_;
}

Led *CustomBoard::GetLed() { return led_strip_; }

Display *CustomBoard::GetDisplay() { return display_; }

Backlight *CustomBoard::GetBacklight()
{
	static CustomBlackLight backlight(DISPLAY_BACKLIGHT_PIN,
								  DISPLAY_BACKLIGHT_OUTPUT_INVERT);
	return &backlight;
}

lv_indev_t *CustomBoard::getTouchIndev()
{
	return touch;
}

void CustomBoard::wakeUpPowerSaveTimer()
{
	power_save_timer_->WakeUp();
}

void CustomBoard::SetPowerSaveModeUi(bool enabled)
{
	if (!enabled)
	{
		power_save_timer_->WakeUp();
	}
	power_save_mode_ui = enabled;
	ESP_LOGI(TAG, "1SetPowerSaveModeUi: %ld, power_save_mode_xz: %ld", power_save_mode_ui, power_save_mode_xz);
	if (power_save_mode_xz == 0 || power_save_mode_ui == 0)
	{
		power_save_timer_->SetEnabled(false);
	}
	else if (power_save_mode_xz == 1 && power_save_mode_ui == 1)
	{
		power_save_timer_->SetEnabled(true);
	}
}

void CustomBoard::SetPowerSaveMode(bool enabled)
{
	if (!enabled)
	{
		power_save_timer_->WakeUp();
	}
	power_save_mode_xz = enabled;
	ESP_LOGI(TAG, "2SetPowerSaveMode: %ld, power_save_mode_ui: %ld", power_save_mode_xz, power_save_mode_ui);
	if (power_save_mode_xz == 0 || power_save_mode_ui == 0)
	{
		WifiBoard::SetPowerSaveMode(false);
	}
	else if (power_save_mode_xz == 1 && power_save_mode_ui == 1)
	{
		WifiBoard::SetPowerSaveMode(true);
		power_save_timer_->SetEnabled(true);
	}
}

void CustomBoard::setShutdownTime(int time){
	if (power_save_timer_ != nullptr) {
		static_cast<CustomPowerSaveTimer*>(power_save_timer_)->SetShutdownTime(time);
	}
}

void CustomBoard::OnStateChanged(){
	auto& app = Application::GetInstance();
    auto device_state = app.GetDeviceState();
    switch (device_state) {
		case kDeviceStateIdle:
			if (resume_music_after_wakeup_)
			{
				vb_api_set_music_play(1);
				resume_music_after_wakeup_ = false;
			}
			vb_api_mic_mode(VB_MIC_MODE_AEC, 16);
		break;
		case kDeviceStateConnecting:
		case kDeviceStateListening:
			vb_api_mic_mode(VB_MIC_MODE_AEC, 16);
		break;
		case kDeviceStateSpeaking:
			vb_api_mic_mode(VB_MIC_MODE_AEC, 12);
		break;
		default:

		break;
    }

    if (IsAecDialogueVolumeLimited()) {
		auto codec = GetAudioCodec();
		if (codec != nullptr && codec->output_volume() > kAecDialogueMaxVolume) {
			codec->SetOutputVolume(kAecDialogueMaxVolume);
			auto display = GetDisplay();
			if (display != nullptr) {
				display->ShowNotification(Lang::Strings::AEC_VOLUME_LIMIT + std::to_string(kAecDialogueMaxVolume));
			}
		}
    }
}

DECLARE_BOARD(CustomBoard);

extern "C"
{

void toggleChatState()
{
	auto &app = Application::GetInstance();
	app.ToggleChatState();
}

void closeChat()
{
	auto &app = Application::GetInstance();
	if (app.GetDeviceState() == kDeviceStateListening || app.GetDeviceState() == kDeviceStateSpeaking)
	{
		app.StopListening();
		app.Close();
	}
}

void setPowerSaveModeUi(bool enabled)
{
	auto &board = static_cast<CustomBoard &>(Board::GetInstance());
	board.SetPowerSaveModeUi(enabled);
}

void set_shutdown_time(int time)
{
	auto &board = static_cast<CustomBoard &>(Board::GetInstance());
	board.setShutdownTime(time);
}

void wakeUpPowerSaveTimer()
{
	auto &board = static_cast<CustomBoard &>(Board::GetInstance());
	board.wakeUpPowerSaveTimer();
}

int xz_setting_get_int(char *key, int def){
	Settings setting("cl_ui");
	return setting.GetInt(key, def);
}

void xz_setting_set_int(char *key, int val){
	Settings setting("cl_ui", true);
	setting.SetInt(key, val);
}

bool xz_setting_get_bool(char *key, bool def){
	Settings setting("cl_ui");
	return setting.GetBool(key, def);
}

void xz_setting_set_bool(char *key, bool val){
	Settings setting("cl_ui", true);
	setting.SetBool(key, val);
}

char* xz_setting_get_string(char* key, char* def) {
    Settings setting("cl_ui");
    // Construct std::string from char*, call GetString, and handle return
    std::string value = setting.GetString(std::string(key), std::string(def?def:""));
    // Allocate a new char* (caller must free this!)
	if (value.empty()) return nullptr;
    char* result = static_cast<char*>(malloc(value.size() + 1));
    if (result) {
        memcpy(result, value.c_str(), value.size() + 1); // includes null
    }
    return result;
}

void xz_setting_set_string(char *key, char* val){
	Settings setting("cl_ui", true);
	setting.SetString(key, val);
}

char* xz_sys_get_mac(){
	static char mac[32] = {0};
	auto mac_str = SystemInfo::GetMacAddress();
    // 将std::string拷贝到mac数组并返回
    strncpy(mac, mac_str.c_str(), sizeof(mac));
    return mac;
}

void reset_wifi_configuation(){
	auto &board = static_cast<CustomBoard &>(Board::GetInstance());
	board.ResetWifiConfiguration();
}


bool xz_sys_is_charg(){
	if(gpio_get_level(CHARGE_DETECT) == 1){
		return true;
	}else{
		return false;
	}
}

bool xz_sys_get_battery_level(int *battery_percent){
    if (battery_percent == nullptr) {
        return false;
    }

    auto &board = static_cast<CustomBoard &>(Board::GetInstance());
    return board.ReadBatteryLevel(*battery_percent);
}

}
