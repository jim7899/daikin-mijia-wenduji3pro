/**
 * @file calib.c
 * @brief 校准参数的 NVS 持久化与数值修正
 */
#include "calib.h"

#include <math.h>
#include <string.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "CALIB";

#define CALIB_NS   "calib"
#define CALIB_KEY  "cfg"
#define CALIB_MAGIC 0x43414C42u   /* "CALB" */
#define CALIB_VER   3            /* v3: 仅保留 TEMP/HUM/CO2 (count 6→3)，移除 PM/TVOC */

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    calib_item_t item[CAL_COUNT];
} calib_config_t;

static calib_config_t s_cfg;
static SemaphoreHandle_t s_mtx;   /* 保护 s_cfg：HTTP 任务(保存)写，主循环/网页读 */

/* 夹到 2 位小数：避免 UI 输入的多位小数在存储/显示上漂移 */
static float round2(float v)
{
    return roundf(v * 100.0f) / 100.0f;
}

static void defaults(void)
{
    s_cfg.magic = CALIB_MAGIC;
    s_cfg.version = CALIB_VER;
    s_cfg.count = CAL_COUNT;
    for (int i = 0; i < CAL_COUNT; i++) {
        s_cfg.item[i].offset = 0.0f;
        s_cfg.item[i].mul = 1.0f;
    }
}

void calib_init(void)
{
    defaults();
    if (!s_mtx) s_mtx = xSemaphoreCreateMutex();

    nvs_handle_t h;
    if (nvs_open(CALIB_NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "no stored calib -> defaults");
        return;
    }
    calib_config_t tmp;
    size_t len = sizeof(tmp);
    esp_err_t err = nvs_get_blob(h, CALIB_KEY, &tmp, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(tmp) ||
        tmp.magic != CALIB_MAGIC || tmp.version != CALIB_VER ||
        tmp.count != CAL_COUNT) {
        /* 结构变更/旧版/无效 → 全部重置为默认值（用户要求不保留旧校准），
         * 同时清掉旧结构遗留的孤儿 key（pm_en / sgp_base）。 */
        ESP_LOGW(TAG, "stored calib mismatch -> reset all to defaults (v3, count=3)");
        nvs_handle_t h2;
        if (nvs_open(CALIB_NS, NVS_READWRITE, &h2) == ESP_OK) {
            nvs_erase_key(h2, CALIB_KEY);
            nvs_erase_key(h2, "pm_en");
            nvs_erase_key(h2, "sgp_base");
            nvs_commit(h2);
            nvs_close(h2);
        }
        calib_commit();   /* 写入全新 v3 默认校准 */
        return;
    }
    memcpy(&s_cfg, &tmp, sizeof(s_cfg));
    for (int i = 0; i < CAL_COUNT; i++) {
        s_cfg.item[i].offset = round2(s_cfg.item[i].offset);
        s_cfg.item[i].mul = round2(s_cfg.item[i].mul);
    }
    ESP_LOGI(TAG, "loaded: T(off=%.2f,mul=%.2f) H(off=%.2f,mul=%.2f) C(off=%.2f,mul=%.2f)",
             s_cfg.item[CAL_TEMP].offset, s_cfg.item[CAL_TEMP].mul,
             s_cfg.item[CAL_HUM].offset, s_cfg.item[CAL_HUM].mul,
             s_cfg.item[CAL_CO2].offset, s_cfg.item[CAL_CO2].mul);
}

const calib_item_t *calib_get(calib_sensor_t s)
{
    if (s < 0 || s >= CAL_COUNT) return NULL;
    return &s_cfg.item[s];
}

void calib_set(calib_sensor_t s, float offset, float mul)
{
    if (s < 0 || s >= CAL_COUNT) return;
    /* 系数给个合理范围，防止误输入把值放大到离谱 */
    if (isnan(mul) || mul < 0.01f) mul = 0.01f;
    if (mul > 100.0f) mul = 100.0f;
    if (isnan(offset)) offset = 0.0f;
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
    s_cfg.item[s].offset = round2(offset);
    s_cfg.item[s].mul = round2(mul);
    if (s_mtx) xSemaphoreGive(s_mtx);
}

bool calib_commit(void)
{
    nvs_handle_t h;
    if (nvs_open(CALIB_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
    esp_err_t err = nvs_set_blob(h, CALIB_KEY, &s_cfg, sizeof(s_cfg));
    if (s_mtx) xSemaphoreGive(s_mtx);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "commit failed: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "calib committed to NVS");
    return true;
}

float calib_apply(calib_sensor_t s, float raw)
{
    if (s < 0 || s >= CAL_COUNT) return raw;
    /* 拷贝出 mul/offset 再算，避免与 HTTP 任务的 calib_set 并发读到半新半旧 */
    float mul, off;
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
    mul = s_cfg.item[s].mul;
    off = s_cfg.item[s].offset;
    if (s_mtx) xSemaphoreGive(s_mtx);
    return raw * mul + off;
}

const char *calib_name(calib_sensor_t s)
{
    switch (s) {
    case CAL_TEMP: return "温度";
    case CAL_HUM:  return "湿度";
    case CAL_CO2:  return "CO₂";
    default:       return "?";
    }
}

const char *calib_unit(calib_sensor_t s)
{
    switch (s) {
    case CAL_TEMP: return "℃";
    case CAL_HUM:  return "%";
    case CAL_CO2:  return "ppm";
    default:       return "";
    }
}

