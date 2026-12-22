#ifndef RAMFX_ADC14_H
#define RAMFX_ADC14_H
const char *ramfx_adc14_select(unsigned mode);
const char *ramfx_adc14_status(void);
int ramfx_adc14_decode(const unsigned char data[64]);
/* Reader must return 1 only after two matching reads of the entire line. */
typedef int (*adc14_stable_reader)(void *, unsigned, unsigned char *, unsigned);
int ramfx_adc14_bridge(void *ctx, adc14_stable_reader read_line);
int ramfx_adc14_probe(void);
#ifdef RAMFX_ADC14_LAB
typedef int (*adc14_replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned);
int ramfx_adc14_transaction(void *, unsigned, adc14_stable_reader, adc14_replace);
int ramfx_adc14_change(unsigned mode);
int ramfx_adc14_force(unsigned mode);
#endif
#endif
