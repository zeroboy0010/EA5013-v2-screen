#ifndef TELEGRAM_BOT_H
#define TELEGRAM_BOT_H

#include <stdbool.h>

/**
 * @brief Initialize Telegram bot module.
 */
void telegram_bot_init(void);

/**
 * @brief Start Telegram polling task.
 */
void telegram_bot_start_task(void);

#endif // TELEGRAM_BOT_H
