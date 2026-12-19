#ifndef _LED_STATUS_H_
#define _LED_STATUS_H_

#include <stdint.h>

void led_status_init(void);
void led_set_configured(uint8_t configured);
void led_notify_activity(void);
void led_notify_error(void);
void led_status_task(uint64_t now_ms);

#endif /* _LED_STATUS_H_ */
