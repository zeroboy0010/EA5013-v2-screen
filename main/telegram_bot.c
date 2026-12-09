#include "telegram_bot.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "clock_screen.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "telegram_config.h"
#include "wifi_config.h"

static const char *TAG = "TelegramBot";

static char s_response_buffer[8192];
static int s_response_len = 0;
static long s_update_offset = 0;
static char s_last_payment_summary[256] = "No payment detected yet.";
static int s_consecutive_connect_failures = 0;

static void log_group_message(long long chat_id, int message_id, const char *sender,
                              bool sender_is_bot, const char *text)
{
    if (text == NULL) {
        return;
    }

    char preview[201];
    size_t i = 0;
    for (; text[i] != '\0' && i < sizeof(preview) - 1; i++) {
        char ch = text[i];
        if (ch == '\r' || ch == '\n') {
            preview[i] = ' ';
        } else {
            preview[i] = ch;
        }
    }
    preview[i] = '\0';

    ESP_LOGI(TAG, "Group msg chat=%lld msg_id=%d from=%s sender_is_bot=%d text=%s",
             chat_id, message_id, sender != NULL ? sender : "unknown", sender_is_bot ? 1 : 0,
             preview);
}

static esp_err_t telegram_http_event_handler(esp_http_client_event_t *evt)
{
    switch (evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            if (s_response_len + evt->data_len < (int)sizeof(s_response_buffer)) {
                memcpy(s_response_buffer + s_response_len, evt->data, evt->data_len);
                s_response_len += evt->data_len;
                s_response_buffer[s_response_len] = '\0';
            }
            break;
        default:
            break;
    }
    return ESP_OK;
}

static void trim_spaces(char *s)
{
    if (s == NULL || s[0] == '\0') {
        return;
    }

    char *start = s;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }

    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }

    int len = (int)strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[len - 1] = '\0';
        len--;
    }
}

static const char *find_icase(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL || needle[0] == '\0') {
        return NULL;
    }

    size_t nlen = strlen(needle);
    for (const char *h = haystack; *h != '\0'; h++) {
        size_t i = 0;
        while (i < nlen && h[i] != '\0' &&
               tolower((unsigned char)h[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return h;
        }
    }

    return NULL;
}

static int extract_amount_before(const char *text, const char *limit)
{
    if (text == NULL || limit == NULL || limit <= text) {
        return 0;
    }

    int best = 0;
    const char *p = text;
    while (p < limit) {
        while (p < limit && !isdigit((unsigned char)*p)) {
            p++;
        }
        if (p >= limit) {
            break;
        }

        int amount = 0;
        const char *q = p;
        while (q < limit) {
            if (isdigit((unsigned char)*q)) {
                amount = amount * 10 + (*q - '0');
            } else if (*q == ',') {
                // Ignore separator.
            } else {
                break;
            }
            q++;
        }

        if (amount > best) {
            best = amount;
        }
        p = q + 1;
    }

    return best;
}

static void extract_between_icase(const char *text, const char *start_key, const char *end_key,
                                  char *out, size_t out_size)
{
    if (out == NULL || out_size == 0) {
        return;
    }
    out[0] = '\0';

    if (text == NULL || start_key == NULL || end_key == NULL) {
        return;
    }

    const char *start = find_icase(text, start_key);
    if (start == NULL) {
        return;
    }

    start += strlen(start_key);
    const char *end = find_icase(start, end_key);
    if (end == NULL || end <= start) {
        return;
    }

    size_t n = (size_t)(end - start);
    if (n >= out_size) {
        n = out_size - 1;
    }

    memcpy(out, start, n);
    out[n] = '\0';
    trim_spaces(out);
}

static int extract_amount_khr(const char *text)
{
    if (text == NULL) {
        return 0;
    }

    const char *p = text;
    while (*p && !isdigit((unsigned char)*p)) {
        p++;
    }

    if (!*p) {
        return 0;
    }

    int amount = 0;
    while (*p) {
        if (isdigit((unsigned char)*p)) {
            amount = amount * 10 + (*p - '0');
        } else if (*p == ',') {
            // Ignore thousands separator.
        } else {
            break;
        }
        p++;
    }

    return amount;
}

static void extract_between(const char *text, const char *start_key, const char *end_key,
                            char *out, size_t out_size)
{
    if (out == NULL || out_size == 0) {
        return;
    }

    out[0] = '\0';

    if (text == NULL || start_key == NULL || end_key == NULL) {
        return;
    }

    const char *start = strstr(text, start_key);
    if (start == NULL) {
        return;
    }

    start += strlen(start_key);
    const char *end = strstr(start, end_key);
    if (end == NULL || end <= start) {
        return;
    }

    size_t n = (size_t)(end - start);
    if (n >= out_size) {
        n = out_size - 1;
    }

    memcpy(out, start, n);
    out[n] = '\0';
    trim_spaces(out);
}

static bool parse_payment_message(const char *message, char *summary, size_t summary_size)
{
    if (message == NULL || summary == NULL || summary_size == 0) {
        return false;
    }

    summary[0] = '\0';

    const char *paid_by_pos = find_icase(message, "paid by");
    if (paid_by_pos == NULL) {
        return false;
    }

    int amount_khr = extract_amount_before(message, paid_by_pos);
    if (amount_khr <= 0) {
        amount_khr = extract_amount_khr(message);
    }
    char payer[96] = {0};
    char when[96] = {0};

    extract_between_icase(message, "paid by ", " on ", payer, sizeof(payer));
    extract_between_icase(message, " on ", " via ", when, sizeof(when));

    if (amount_khr <= 0) {
        return false;
    }

    if (payer[0] != '\0' && when[0] != '\0') {
        snprintf(summary, summary_size, "KHR %d | %s | %s", amount_khr, payer, when);
    } else if (payer[0] != '\0') {
        snprintf(summary, summary_size, "KHR %d | %s", amount_khr, payer);
    } else {
        // Fallback for messages where payer extraction fails but payment phrase exists.
        snprintf(summary, summary_size, "KHR %d | Payment received", amount_khr);
    }

    return true;
}

static bool telegram_send_message(long long chat_id, int reply_to_message_id, const char *text)
{
    if (text == NULL || text[0] == '\0') {
        return false;
    }

    char url[512];
    snprintf(url, sizeof(url), "https://api.telegram.org/bot%s/sendMessage", TELEGRAM_BOT_TOKEN);

    cJSON *body = cJSON_CreateObject();
    if (body == NULL) {
        return false;
    }

    cJSON_AddNumberToObject(body, "chat_id", (double)chat_id);
    cJSON_AddStringToObject(body, "text", text);
    if (reply_to_message_id > 0) {
        cJSON_AddNumberToObject(body, "reply_to_message_id", reply_to_message_id);
    }

    char *json_payload = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (json_payload == NULL) {
        return false;
    }

    s_response_len = 0;
    memset(s_response_buffer, 0, sizeof(s_response_buffer));

    esp_http_client_config_t config = {
        .url = url,
        .event_handler = telegram_http_event_handler,
        .timeout_ms = TELEGRAM_HTTP_SEND_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .method = HTTP_METHOD_POST,
        .keep_alive_enable = true,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, json_payload, (int)strlen(json_payload));

    esp_err_t err = esp_http_client_perform(client);
    int status_code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    free(json_payload);

    if (err != ESP_OK || status_code != 200) {
        ESP_LOGW(TAG, "Failed to send Telegram message: err=%s, status=%d",
                 esp_err_to_name(err), status_code);
        return false;
    }

    return true;
}

static bool handle_telegram_command(const char *message_text, long long chat_id, int message_id)
{
    if (message_text == NULL || message_text[0] != '/') {
        return false;
    }

    char cmd[64] = {0};
    size_t i = 0;
    while (message_text[i] && !isspace((unsigned char)message_text[i]) && i < sizeof(cmd) - 1) {
        cmd[i] = message_text[i];
        i++;
    }
    cmd[i] = '\0';

    char *at = strchr(cmd, '@');
    if (at != NULL) {
        *at = '\0';
    }

    const char *reply_text = NULL;
    char reply_buf[512];

    if (strcmp(cmd, "/start") == 0 || strcmp(cmd, "/help") == 0) {
        reply_text = "Payment tracker bot commands:\n"
                     "/status - bot and WiFi status\n"
                     "/last - last detected payment\n"
                     "/help - show this help";
    } else if (strcmp(cmd, "/status") == 0) {
        snprintf(reply_buf, sizeof(reply_buf), "Bot is running. WiFi: %s",
                 wifi_is_connected() ? "Connected" : "Disconnected");
        reply_text = reply_buf;
    } else if (strcmp(cmd, "/last") == 0) {
        snprintf(reply_buf, sizeof(reply_buf), "Last payment: %s", s_last_payment_summary);
        reply_text = reply_buf;
    } else {
        snprintf(reply_buf, sizeof(reply_buf),
                 "Unknown command: %s\nTry /help", cmd);
        reply_text = reply_buf;
    }

    if (reply_text == NULL) {
        return false;
    }

    return telegram_send_message(chat_id, message_id, reply_text);
}

static bool telegram_poll_updates(void)
{
    if (!wifi_is_connected()) {
        return false;
    }

    if (strcmp(TELEGRAM_BOT_TOKEN, "PUT_YOUR_TELEGRAM_BOT_TOKEN_HERE") == 0) {
        static bool warned = false;
        if (!warned) {
            ESP_LOGW(TAG, "TELEGRAM_BOT_TOKEN is not configured yet");
            warned = true;
        }
        return false;
    }

    s_response_len = 0;
    memset(s_response_buffer, 0, sizeof(s_response_buffer));

    char url[640];
    snprintf(url, sizeof(url),
             "https://api.telegram.org/bot%s/getUpdates?timeout=%d&offset=%ld&limit=20",
             TELEGRAM_BOT_TOKEN, TELEGRAM_LONG_POLL_TIMEOUT_SEC, s_update_offset);

    esp_http_client_config_t config = {
        .url = url,
        .event_handler = telegram_http_event_handler,
        .timeout_ms = TELEGRAM_HTTP_POLL_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_err_t err = esp_http_client_perform(client);
    if (err != ESP_OK) {
        if (err == ESP_ERR_HTTP_EAGAIN) {
            esp_http_client_cleanup(client);
            return true;
        }
        ESP_LOGW(TAG, "Telegram request failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return false;
    }

    int status_code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (status_code != 200) {
        ESP_LOGW(TAG, "Telegram HTTP status: %d", status_code);
        return false;
    }

    cJSON *root = cJSON_Parse(s_response_buffer);
    if (root == NULL) {
        ESP_LOGW(TAG, "Failed to parse Telegram response");
        return false;
    }

    cJSON *ok = cJSON_GetObjectItem(root, "ok");
    cJSON *result = cJSON_GetObjectItem(root, "result");

    if (!cJSON_IsTrue(ok) || !cJSON_IsArray(result)) {
        cJSON_Delete(root);
        return false;
    }

    bool found_payment = false;
    int count = cJSON_GetArraySize(result);
    for (int i = 0; i < count; i++) {
        cJSON *update = cJSON_GetArrayItem(result, i);
        if (!cJSON_IsObject(update)) {
            continue;
        }

        cJSON *update_id = cJSON_GetObjectItem(update, "update_id");
        if (cJSON_IsNumber(update_id)) {
            long id = (long)update_id->valuedouble;
            if (id >= s_update_offset) {
                s_update_offset = id + 1;
            }
        }

        cJSON *message = cJSON_GetObjectItem(update, "message");
        if (!cJSON_IsObject(message)) {
            message = cJSON_GetObjectItem(update, "edited_message");
        }
        if (!cJSON_IsObject(message)) {
            message = cJSON_GetObjectItem(update, "channel_post");
        }
        if (!cJSON_IsObject(message)) {
            message = cJSON_GetObjectItem(update, "edited_channel_post");
        }
        if (!cJSON_IsObject(message)) {
            continue;
        }

        cJSON *chat = cJSON_GetObjectItem(message, "chat");
        cJSON *text = cJSON_GetObjectItem(message, "text");
        if (!cJSON_IsString(text) || text->valuestring == NULL) {
            text = cJSON_GetObjectItem(message, "caption");
        }
        if (!cJSON_IsObject(chat) || !cJSON_IsString(text) || text->valuestring == NULL) {
            continue;
        }

        cJSON *message_id_item = cJSON_GetObjectItem(message, "message_id");
        int message_id = 0;
        if (cJSON_IsNumber(message_id_item)) {
            message_id = message_id_item->valueint;
        }

        cJSON *chat_id = cJSON_GetObjectItem(chat, "id");
        long long current_chat_id = 0;
        if (cJSON_IsNumber(chat_id)) {
            current_chat_id = (long long)chat_id->valuedouble;
        }

        const char *sender_name = "unknown";
        bool sender_is_bot = false;
        cJSON *from = cJSON_GetObjectItem(message, "from");
        if (cJSON_IsObject(from)) {
            cJSON *username = cJSON_GetObjectItem(from, "username");
            cJSON *first_name = cJSON_GetObjectItem(from, "first_name");
            cJSON *is_bot = cJSON_GetObjectItem(from, "is_bot");
            if (cJSON_IsString(username) && username->valuestring != NULL) {
                sender_name = username->valuestring;
            } else if (cJSON_IsString(first_name) && first_name->valuestring != NULL) {
                sender_name = first_name->valuestring;
            }
            if (cJSON_IsBool(is_bot)) {
                sender_is_bot = cJSON_IsTrue(is_bot);
            }
        }

        if (TELEGRAM_GROUP_CHAT_ID != 0LL && current_chat_id != TELEGRAM_GROUP_CHAT_ID) {
            ESP_LOGW(TAG,
                     "Skip msg_id=%d chat=%lld (configured chat=%lld) from=%s",
                     message_id, current_chat_id, (long long)TELEGRAM_GROUP_CHAT_ID, sender_name);
            continue;
        }

        log_group_message(current_chat_id, message_id, sender_name, sender_is_bot,
                          text->valuestring);

        handle_telegram_command(text->valuestring, current_chat_id, message_id);

        char summary[256];
        if (parse_payment_message(text->valuestring, summary, sizeof(summary))) {
            strncpy(s_last_payment_summary, summary, sizeof(s_last_payment_summary) - 1);
            s_last_payment_summary[sizeof(s_last_payment_summary) - 1] = '\0';
            clock_screen_update_payment(summary, text->valuestring);
            ESP_LOGI(TAG, "Payment detected: %s", summary);
            found_payment = true;
        }
    }

    cJSON_Delete(root);
    (void)found_payment;
    return true;
}

static void telegram_task(void *arg)
{
    (void)arg;

    while (1) {
        if (wifi_is_connected()) {
            bool ok = telegram_poll_updates();
            if (ok) {
                s_consecutive_connect_failures = 0;
            } else {
                s_consecutive_connect_failures++;
                if (s_consecutive_connect_failures >=
                    TELEGRAM_MAX_CONSECUTIVE_FAILS_BEFORE_WIFI_RECONNECT) {
                    ESP_LOGW(TAG,
                             "Telegram failures=%d, requesting WiFi reconnect",
                             s_consecutive_connect_failures);
                    wifi_reconnect();
                    s_consecutive_connect_failures = 0;
                }
            }
        } else {
            s_consecutive_connect_failures = 0;
        }

        vTaskDelay(pdMS_TO_TICKS(TELEGRAM_POLL_INTERVAL_MS));
    }
}

void telegram_bot_init(void)
{
    ESP_LOGI(TAG, "Telegram bot module initialized");
}

void telegram_bot_start_task(void)
{
    xTaskCreate(telegram_task, "telegram_poll", 8192, NULL, 6, NULL);
    ESP_LOGI(TAG, "Telegram polling task started");
}
