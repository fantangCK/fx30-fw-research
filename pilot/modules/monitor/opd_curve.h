#pragma once
#include <stdint.h>
/* Adapted from Pilot Canvas canvas_cp_sensors.c (827b900).
MIT License

Copyright (c) 2026 Himpq

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
/* BT.709 OETF: 12-bit linear [0..4095] -> [0..255] (= 0..100 IRE)
 * Checkpoints: 0% -> 0 IRE, 18% -> 41 IRE, 50% -> 71 IRE, 100% -> 100 IRE */
static const uint8_t meter_lut_rec709[257] = {
      0u,   4u,   9u,  13u,  18u,  22u,  27u,  30u,  34u,  37u,  40u,  43u,  45u,  48u,  51u,  53u,
     55u,  57u,  60u,  62u,  64u,  66u,  68u,  70u,  71u,  73u,  75u,  77u,  78u,  80u,  82u,  83u,
     85u,  86u,  88u,  89u,  91u,  92u,  94u,  95u,  96u,  98u,  99u, 100u, 102u, 103u, 104u, 105u,
    107u, 108u, 109u, 110u, 112u, 113u, 114u, 115u, 116u, 117u, 118u, 120u, 121u, 122u, 123u, 124u,
    125u, 126u, 127u, 128u, 129u, 130u, 131u, 132u, 133u, 134u, 135u, 136u, 137u, 138u, 139u, 140u,
    141u, 142u, 143u, 144u, 144u, 145u, 146u, 147u, 148u, 149u, 150u, 151u, 152u, 152u, 153u, 154u,
    155u, 156u, 157u, 158u, 158u, 159u, 160u, 161u, 162u, 162u, 163u, 164u, 165u, 166u, 166u, 167u,
    168u, 169u, 169u, 170u, 171u, 172u, 173u, 173u, 174u, 175u, 176u, 176u, 177u, 178u, 178u, 179u,
    180u, 181u, 181u, 182u, 183u, 183u, 184u, 185u, 186u, 186u, 187u, 188u, 188u, 189u, 190u, 190u,
    191u, 192u, 192u, 193u, 194u, 194u, 195u, 196u, 196u, 197u, 198u, 198u, 199u, 200u, 200u, 201u,
    202u, 202u, 203u, 203u, 204u, 205u, 205u, 206u, 207u, 207u, 208u, 208u, 209u, 210u, 210u, 211u,
    212u, 212u, 213u, 213u, 214u, 215u, 215u, 216u, 216u, 217u, 217u, 218u, 219u, 219u, 220u, 220u,
    221u, 222u, 222u, 223u, 223u, 224u, 224u, 225u, 226u, 226u, 227u, 227u, 228u, 228u, 229u, 229u,
    230u, 231u, 231u, 232u, 232u, 233u, 233u, 234u, 234u, 235u, 235u, 236u, 237u, 237u, 238u, 238u,
    239u, 239u, 240u, 240u, 241u, 241u, 242u, 242u, 243u, 243u, 244u, 244u, 245u, 245u, 246u, 246u,
    247u, 247u, 248u, 249u, 249u, 250u, 250u, 251u, 251u, 252u, 252u, 253u, 253u, 254u, 254u, 255u,
    255u,
};

/* Sony S-Log3 OETF (legal IRE, 0.18 -> 41 IRE, 0.90 -> 61 IRE, 1.00 -> 62.4 IRE):
 * Exact Sony S-Log3 formula on linear [0..1] (same exposure reference as meter_lut_rec709). */
static const uint8_t meter_lut_slog3[257] = {
      9u,  17u,  24u,  32u,  37u,  42u,  46u,  50u,  53u,  56u,  59u,  61u,  64u,  66u,  68u,  70u,
     72u,  74u,  75u,  77u,  78u,  80u,  81u,  82u,  84u,  85u,  86u,  87u,  88u,  89u,  90u,  91u,
     92u,  93u,  94u,  95u,  96u,  97u,  98u,  98u,  99u, 100u, 101u, 101u, 102u, 103u, 104u, 104u,
    105u, 106u, 106u, 107u, 107u, 108u, 109u, 109u, 110u, 110u, 111u, 111u, 112u, 112u, 113u, 113u,
    114u, 114u, 115u, 115u, 116u, 116u, 117u, 117u, 118u, 118u, 119u, 119u, 119u, 120u, 120u, 121u,
    121u, 122u, 122u, 122u, 123u, 123u, 123u, 124u, 124u, 125u, 125u, 125u, 126u, 126u, 126u, 127u,
    127u, 127u, 128u, 128u, 128u, 129u, 129u, 129u, 130u, 130u, 130u, 130u, 131u, 131u, 131u, 132u,
    132u, 132u, 133u, 133u, 133u, 133u, 134u, 134u, 134u, 134u, 135u, 135u, 135u, 136u, 136u, 136u,
    136u, 137u, 137u, 137u, 137u, 138u, 138u, 138u, 138u, 138u, 139u, 139u, 139u, 139u, 140u, 140u,
    140u, 140u, 141u, 141u, 141u, 141u, 141u, 142u, 142u, 142u, 142u, 142u, 143u, 143u, 143u, 143u,
    144u, 144u, 144u, 144u, 144u, 145u, 145u, 145u, 145u, 145u, 145u, 146u, 146u, 146u, 146u, 146u,
    147u, 147u, 147u, 147u, 147u, 148u, 148u, 148u, 148u, 148u, 148u, 149u, 149u, 149u, 149u, 149u,
    149u, 150u, 150u, 150u, 150u, 150u, 150u, 151u, 151u, 151u, 151u, 151u, 151u, 152u, 152u, 152u,
    152u, 152u, 152u, 153u, 153u, 153u, 153u, 153u, 153u, 153u, 154u, 154u, 154u, 154u, 154u, 154u,
    154u, 155u, 155u, 155u, 155u, 155u, 155u, 155u, 156u, 156u, 156u, 156u, 156u, 156u, 156u, 157u,
    157u, 157u, 157u, 157u, 157u, 157u, 158u, 158u, 158u, 158u, 158u, 158u, 158u, 158u, 159u, 159u,
    159u,
};

static inline uint8_t meter_encode12(int32_t raw, const uint8_t *lut)
{
    if (raw <= 0)
        return lut[0];
    if (raw >= 4095)
        return lut[256];
    uint32_t idx = (uint32_t)raw >> 4;
    uint32_t frac = (uint32_t)raw & 0xFu;
    uint32_t a = lut[idx];
    uint32_t b = lut[idx + 1u];
    return (uint8_t)(a + (((b - a) * frac + 8u) >> 4));
}
