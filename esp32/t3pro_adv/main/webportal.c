/**
 * @file webportal.c
 * @brief WiFi AP 热点 + DNS 劫持 + HTTP 校准门户（按键触发，关 BLE 省内存）
 */
#include "webportal.h"
#include "calib.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_bt.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"

#include "nimble/nimble_port.h"

static const char *TAG = "PORTAL";

#define AP_SSID   "DAIKIN-kongqichuanganqi"
#define AP_IP_0   192
#define AP_IP_1   168
#define AP_IP_2   4
#define AP_IP_3   1

static volatile bool s_req;
static volatile bool s_active;

static SemaphoreHandle_t s_raw_mtx;
static daikin_raw_t      s_raw;

/* ---------------- 原始值存取（网页 /api/status 读，主循环写） ---------------- */
void webportal_set_raw(const daikin_raw_t *r)
{
    if (!s_raw_mtx || !r) return;
    xSemaphoreTake(s_raw_mtx, portMAX_DELAY);
    s_raw = *r;
    xSemaphoreGive(s_raw_mtx);
}

static void raw_snapshot(daikin_raw_t *out)
{
    if (!s_raw_mtx) { memset(out, 0, sizeof(*out)); return; }
    xSemaphoreTake(s_raw_mtx, portMAX_DELAY);
    *out = s_raw;
    xSemaphoreGive(s_raw_mtx);
}

/* ---------------- 关 BLE（释放内存给 WiFi） ----------------
 * 关闭顺序：nimble 主机 → 等 host 任务退出 → 关/释放 BT 控制器。
 * 直到断电重启前都不会再用 BLE，所以一次性彻底释放。 */
static void shutdown_ble(void)
{
    ESP_LOGI(TAG, "free heap before BLE stop: %u", (unsigned)esp_get_free_heap_size());
    nimble_port_deinit();
    vTaskDelay(pdMS_TO_TICKS(200));        /* 让 host_task 跑到 nimble_port_freertos_deinit */
    esp_bt_controller_disable();
    esp_bt_controller_deinit();
    esp_bt_mem_release(ESP_BT_MODE_BTDM);
    ESP_LOGI(TAG, "BLE stopped, free heap now: %u", (unsigned)esp_get_free_heap_size());
}

/* ---------------- WiFi AP ---------------- */
static void start_wifi_ap(void)
{
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "netif_init: %s", esp_err_to_name(err));
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "event_loop: %s", esp_err_to_name(err));
    }
    esp_netif_t *ap = esp_netif_create_default_wifi_ap();
    if (ap) {
        esp_netif_ip_info_t ip;
        if (esp_netif_get_ip_info(ap, &ip) == ESP_OK) {
            /* esp_netif_dns_info_t.ip 是 esp_ip_addr_t（u_addr 联合 + type 字段）。
             * IDF 5.5：dns.ip.u_addr.ip4 = ip.ip；
             * IDF 6.0：esp_netif_dns_info_t.ip 变为 esp_ip4_addr_t，直接 dns.ip = ip.ip。 */
            esp_netif_dns_info_t dns;
            memset(&dns, 0, sizeof(dns));
            dns.ip.type = ESP_IPADDR_TYPE_V4;
            dns.ip.u_addr.ip4 = ip.ip;
            esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns);
        }
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&cfg) != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed");
        return;
    }
    wifi_config_t wc;
    memset(&wc, 0, sizeof(wc));
    strncpy((char *)wc.ap.ssid, AP_SSID, sizeof(wc.ap.ssid) - 1);
    wc.ap.ssid_len = (uint8_t)strlen(AP_SSID);
    wc.ap.channel = 1;
    wc.ap.max_connection = 4;
    wc.ap.authmode = WIFI_AUTH_OPEN;

    if ((err = esp_wifi_set_mode(WIFI_MODE_AP)) != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_mode: %s", esp_err_to_name(err)); return;
    }
    if ((err = esp_wifi_set_config(WIFI_IF_AP, &wc)) != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_config: %s", esp_err_to_name(err)); return;
    }
    if ((err = esp_wifi_start()) != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start: %s", esp_err_to_name(err)); return;
    }
    ESP_LOGI(TAG, "WiFi AP up: \"%s\" -> %d.%d.%d.%d",
             AP_SSID, AP_IP_0, AP_IP_1, AP_IP_2, AP_IP_3);
}

/* ---------------- DNS 劫持：任意查询都回 AP 的 IP ---------------- */
static void dns_task(void *arg)
{
    (void)arg;
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (s < 0) { ESP_LOGE(TAG, "dns socket fail"); vTaskDelete(NULL); return; }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(53);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ESP_LOGE(TAG, "dns bind 53 fail");
        close(s); vTaskDelete(NULL); return;
    }
    ESP_LOGI(TAG, "DNS hijack listening on :53");

    uint8_t buf[512];
    uint8_t resp[640];
    for (;;) {
        struct sockaddr_in src;
        socklen_t srclen = sizeof(src);
        int n = recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&src, &srclen);
        if (n < 12) continue;
        if (buf[2] & 0x80) continue;          /* 只答查询(QR=0)，忽略响应 */

        /* 计算 question 区结束位置：跳过 12 字节头 + 名字(到 0x00) + 4 字节(type/class) */
        int q = 12;
        while (q < n && buf[q] != 0) { q += buf[q] + 1; }
        q += 1 + 4;
        if (q > n || q + 16 > (int)sizeof(resp)) continue;

        memcpy(resp, buf, q);                 /* 原样复制 header + question */
        resp[2] = 0x81; resp[3] = 0x80;       /* QR=1 AA=1 RD=1 RA=1, RCODE=0 */
        resp[6] = 0; resp[7] = 1;             /* ANCOUNT = 1 */
        resp[8] = 0; resp[9] = 0;             /* NSCOUNT = 0 */
        resp[10] = 0; resp[11] = 0;           /* ARCOUNT = 0 */
        /* answer: 名字指针指向偏移 12(question)，A 记录 → 192.168.4.1 */
        resp[q]      = 0xC0; resp[q + 1]  = 0x0C;
        resp[q + 2]  = 0x00; resp[q + 3]  = 0x01;   /* type A */
        resp[q + 4]  = 0x00; resp[q + 5]  = 0x01;   /* class IN */
        resp[q + 6]  = 0x00; resp[q + 7]  = 0x00;
        resp[q + 8]  = 0x00; resp[q + 9]  = 0x3C;   /* TTL 60s */
        resp[q + 10] = 0x00; resp[q + 11] = 0x04;   /* RDLEN 4 */
        resp[q + 12] = AP_IP_0; resp[q + 13] = AP_IP_1;
        resp[q + 14] = AP_IP_2; resp[q + 15] = AP_IP_3;
        sendto(s, resp, q + 16, 0, (struct sockaddr *)&src, srclen);
    }
}

/* ---------------- 校准网页 HTML（自包含，移动端友好） ---------------- */
static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no\">"
"<title>大金空气传感器校准</title>"
"<style>"
"*{box-sizing:border-box}body{font-family:-apple-system,BlinkMacSystemFont,\"Segoe UI\",sans-serif;margin:0;background:#f2f4f7;color:#1f2937}"
".hd{background:#1d4ed8;color:#fff;padding:14px 16px;font-size:18px;font-weight:600}"
".warn{background:#fef3c7;color:#92400e;padding:12px 16px;font-size:13px;line-height:1.55;border-bottom:1px solid #fcd34d}"
".card{background:#fff;margin:12px;border-radius:12px;padding:14px;box-shadow:0 1px 4px rgba(0,0,0,.08)}"
".name{font-size:16px;font-weight:600;margin-bottom:2px}.unit{color:#9ca3af;font-weight:400;font-size:13px}"
".vals{display:flex;justify-content:space-between;margin:10px 0 4px;font-size:15px}"
".raw{color:#6b7280}.corr{color:#1d4ed8;font-weight:600}"
".row{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:8px}"
"label{font-size:12px;color:#6b7280;display:block;margin-bottom:4px}"
"input{width:100%;padding:10px;border:1px solid #d1d5db;border-radius:8px;font-size:16px;background:#f9fafb}"
"input:focus{outline:none;border-color:#1d4ed8;background:#fff}"
"button{width:100%;padding:15px;background:#1d4ed8;color:#fff;border:none;border-radius:10px;font-size:17px;font-weight:600}"
"button:active{background:#1e40af}#msg{text-align:center;margin-top:12px;font-size:14px;min-height:20px}"
".ok{color:#15803d}.err{color:#b91c1c}.foot{text-align:center;color:#9ca3af;font-size:11px;padding:8px 0 20px}"
"</style></head><body>"
"<div class=\"hd\">大金空气传感器 · 数值校准</div>"
"<div class=\"warn\">⚠️ 保存后必须重新拔插电源重启，传感器才能正常连接米家。<br>"
"重启前本热点一直存在，蓝牙已关闭以节省内存。</div>"
"<div id=\"list\"></div>"
"<div class=\"card\"><button id=\"save\">保 存</button><div id=\"msg\"></div></div>"
"<div class=\"foot\">DAIKIN-kongqichuanganqi</div>"
"<script>"
"const ORDER=['temp','hum','co2'];let raw={};"
"function $(i){return document.getElementById(i)}"
"function fmt(v,ok){return ok?Number(v).toFixed(2):'--'}"
"function liveCorr(id){const r=raw[id];if(!r)return '--';"
"const o=parseFloat($(id+'_off').value)||0;const m=parseFloat($(id+'_mul').value)||1;"
"return (r.raw*m+o).toFixed(2)}"
"function upd(id){if(!raw[id])return;$(id+'_raw').textContent='修正前：'+fmt(raw[id].raw,raw[id].valid);$(id+'_corr').textContent='修正后：'+(raw[id].valid?liveCorr(id):'--')}"
"function render(d){"
"let h='';for(const id of ORDER){const s=d.sensors.find(x=>x.id===id);if(!s)continue;raw[id]=s;"
"h+='<div class=\"card\"><div class=\"name\">'+s.name+' <span class=\"unit\">'+s.unit+'</span></div>'"
"+'<div class=\"vals\"><span class=\"raw\" id=\"'+id+'_raw\">修正前：'+fmt(s.raw,s.valid)+'</span>'"
"+'<span class=\"corr\" id=\"'+id+'_corr\">修正后：'+fmt(s.corr,s.valid)+'</span></div>'"
"+'<div class=\"row\"><div><label>加减 offset</label><input id=\"'+id+'_off\" type=\"number\" step=\"0.01\" value=\"'+s.offset+'\"></div>'"
"+'<div><label>乘系数 mul</label><input id=\"'+id+'_mul\" type=\"number\" step=\"0.01\" value=\"'+s.mul+'\"></div></div></div>'}"
"$('list').innerHTML=h;"
"for(const id of ORDER){$(id+'_off').oninput=()=>upd(id);$(id+'_mul').oninput=()=>upd(id)}}"
"function refresh(){fetch('/api/status').then(r=>r.json()).then(d=>{"
"for(const id of ORDER){const s=d.sensors.find(x=>x.id===id);if(!s||!raw[id])continue;"
"raw[id].raw=s.raw;raw[id].valid=s.valid;raw[id].corr=s.corr;upd(id)}"
"}).catch(()=>{})}"
"$('save').onclick=()=>{const p=new URLSearchParams();"
"for(const id of ORDER){p.set(id+'_offset',$(id+'_off').value);p.set(id+'_mul',$(id+'_mul').value)}"
"fetch('/api/save',{method:'POST',body:p}).then(r=>r.json()).then(d=>{"
"const m=$('msg');if(d.ok){m.textContent='✅ 已保存，请重新拔插电源重启后生效';m.className='ok'}"
"else{m.textContent='❌ 保存失败';m.className='err'}}).catch(()=>{$('msg').textContent='❌ 网络错误';$('msg').className='err'})};"
"fetch('/api/status').then(r=>r.json()).then(render);setInterval(refresh,1500);"
"</script></body></html>";

/* ---------------- HTTP 处理函数 ---------------- */
static esp_err_t h_root(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* 未匹配的请求（含各系统的联网探测地址）一律回首页 → 触发 captive portal 弹窗 */
static esp_err_t h_404(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t h_status(httpd_req_t *req)
{
    daikin_raw_t r;
    raw_snapshot(&r);

    char buf[1024];
    const size_t cap = sizeof(buf);
    size_t n = (size_t)snprintf(buf, cap,
                     "{\"heap\":%u,\"saved\":true,\"ap\":\"%s\",\"sensors\":[",
                     (unsigned)esp_get_free_heap_size(), AP_SSID);
    if (n >= cap) n = cap - 1;
    /* 每个传感器：raw 取自最新读数，corr 用「已保存」校准算出（前端还会按输入实时重算） */
    const struct { const char *id; calib_sensor_t cal; float raw; bool valid; } items[] = {
        { "temp", CAL_TEMP, r.temp_c,  r.th_valid  },
        { "hum",  CAL_HUM,  r.hum_pct, r.th_valid  },
        { "co2",  CAL_CO2,  r.co2_ppm, r.co2_valid },
    };
    /* ★安全拼接：n 始终钳制在 [0, cap-1]，保证 cap-n 不会因 n 超界而下溢成巨值
     * （旧实现 int n 在 snprintf 截断后会 >sizeof(buf)，导致最后一行越界写）。 */
    for (int i = 0; i < 3; i++) {
        if (n >= cap - 1) break;
        const calib_item_t *ci = calib_get(items[i].cal);
        float corr = calib_apply(items[i].cal, items[i].raw);
        int w = snprintf(buf + n, cap - n,
                      "%s{\"id\":\"%s\",\"name\":\"%s\",\"unit\":\"%s\","
                      "\"valid\":%s,\"raw\":%.2f,\"corr\":%.2f,"
                      "\"offset\":%.2f,\"mul\":%.2f}",
                      i ? "," : "",
                      items[i].id, calib_name(items[i].cal), calib_unit(items[i].cal),
                      items[i].valid ? "true" : "false",
                      items[i].raw, corr,
                      ci ? ci->offset : 0.0f, ci ? ci->mul : 1.0f);
        if (w < 0) break;
        n += (size_t)w;
        if (n >= cap) { n = cap - 1; break; }
    }
    if (n < cap - 1) {
        int w = snprintf(buf + n, cap - n, "]}");
        if (w > 0) n += (size_t)w;
        if (n >= cap) n = cap - 1;
    }

    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_send(req, buf, n);
    return ESP_OK;
}

/* 从表单串里取 key 对应的值到 out；找不到返回空串 */
static void form_get(const char *body, const char *key, char *out, int outlen)
{
    char pat[24];
    snprintf(pat, sizeof(pat), "%s=", key);
    out[0] = '\0';
    const char *p = strstr(body, pat);
    if (!p) return;
    p += strlen(pat);
    int i = 0;
    while (*p && *p != '&' && *p != '\r' && *p != '\n' && i < outlen - 1) out[i++] = *p++;
    out[i] = '\0';
}

static esp_err_t h_save(httpd_req_t *req)
{
    /* 拒收异常大包：校准表单远小于 800B，过大说明异常/恶意，直接 400 */
    if (req->content_len >= 800) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body too large");
        return ESP_FAIL;
    }
    char body[800];
    int left = req->content_len;
    int off = 0;
    while (left > 0 && off < (int)sizeof(body) - 1) {
        int r = httpd_req_recv(req, body + off,
                               (left < (int)sizeof(body) - 1 - off) ? left : (int)sizeof(body) - 1 - off);
        if (r <= 0) break;
        off += r; left -= r;
    }
    body[off] = '\0';

    static const struct { const char *id; calib_sensor_t cal; } map[] = {
        { "temp", CAL_TEMP }, { "hum", CAL_HUM }, { "co2", CAL_CO2 },
    };
    char v[32];
    for (int i = 0; i < 3; i++) {
        char koff[24], kmul[24];
        snprintf(koff, sizeof(koff), "%s_offset", map[i].id);
        snprintf(kmul, sizeof(kmul), "%s_mul", map[i].id);
        form_get(body, koff, v, sizeof(v));
        float off_val = (v[0] == '\0') ? 0.0f : (float)atof(v);
        form_get(body, kmul, v, sizeof(v));
        float mul_val = (v[0] == '\0') ? 1.0f : (float)atof(v);
        calib_set(map[i].cal, off_val, mul_val);
    }

    bool ok = calib_commit();
    const char *resp = ok ? "{\"ok\":true}" : "{\"ok\":false}";
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    ESP_LOGI(TAG, "save %s", ok ? "ok" : "FAILED");
    return ESP_OK;
}

static httpd_handle_t s_server;

static void start_http(void)
{
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.max_uri_handlers = 4;
    c.lru_purge_enable = true;
    c.stack_size = 6144;
    if (httpd_start(&s_server, &c) != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed");
        return;
    }
    httpd_uri_t root   = { .uri = "/",          .method = HTTP_GET,  .handler = h_root };
    httpd_uri_t status = { .uri = "/api/status", .method = HTTP_GET,  .handler = h_status };
    httpd_uri_t save   = { .uri = "/api/save",  .method = HTTP_POST, .handler = h_save };
    httpd_register_uri_handler(s_server, &root);
    httpd_register_uri_handler(s_server, &status);
    httpd_register_uri_handler(s_server, &save);
    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, h_404);
    ESP_LOGI(TAG, "HTTP server up (/, /api/status, /api/save)");
}

/* ---------------- 对外接口 ---------------- */
void webportal_request_start(void) { s_req = true; }
bool webportal_active(void)         { return s_active; }

void webportal_poll_start(void)
{
    if (!s_req || s_active) return;
    s_req = false;
    s_active = true;

    s_raw_mtx = xSemaphoreCreateMutex();
    if (!s_raw_mtx) {
        ESP_LOGE(TAG, "xSemaphoreCreateMutex failed -> raw values won't update on page");
    }
    memset(&s_raw, 0, sizeof(s_raw));

    ESP_LOGW(TAG, "=== button pressed -> entering portal mode (BLE off, AP on) ===");
    shutdown_ble();
    start_wifi_ap();
    start_http();
    xTaskCreate(dns_task, "dns", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "captive portal ready: connect to \"%s\"", AP_SSID);
}
