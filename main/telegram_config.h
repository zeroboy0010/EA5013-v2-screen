#ifndef TELEGRAM_CONFIG_H
#define TELEGRAM_CONFIG_H

// Telegram bot token from @BotFather
// Format example: 123456789:AAAbbbCCCdddEEEfffGGGhhhIIIjjj
#define TELEGRAM_BOT_TOKEN "8605438456:AAHDzAm65KAYszhyABlIwBl1-CNf8KExAxA"

// Optional group chat ID filter. Set to 0 to accept messages from any chat.
// Group IDs are usually negative numbers (e.g. -1001234567890).
#define TELEGRAM_GROUP_CHAT_ID 0

// Poll interval and long-poll timeout (seconds)
#define TELEGRAM_POLL_INTERVAL_MS 1000
#define TELEGRAM_LONG_POLL_TIMEOUT_SEC 8

// HTTP behavior tuning for unstable networks
#define TELEGRAM_HTTP_SEND_TIMEOUT_MS 12000
#define TELEGRAM_HTTP_POLL_TIMEOUT_MS ((TELEGRAM_LONG_POLL_TIMEOUT_SEC + 8) * 1000)
#define TELEGRAM_MAX_CONSECUTIVE_FAILS_BEFORE_WIFI_RECONNECT 3

#endif // TELEGRAM_CONFIG_H
