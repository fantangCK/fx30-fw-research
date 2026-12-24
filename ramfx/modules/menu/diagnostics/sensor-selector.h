#ifndef RAMFX_SENSOR_SELECTOR_H
#define RAMFX_SENSOR_SELECTOR_H
#include <stddef.h>
typedef int (*adc14_stable_reader)(void *, unsigned, void *, size_t);
struct selector_sample { unsigned init, gate, extra, valid; };
int selector_guard(void *ctx, adc14_stable_reader read_line);
void selector_read(struct selector_sample *s, void *ctx, adc14_stable_reader read_line);
void selector_labels(const struct selector_sample s[3], char labels[4][32]);
#endif
