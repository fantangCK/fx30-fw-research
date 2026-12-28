#pragma once
#include <stddef.h>
#include <stdint.h>

/* LCD 校色 — host contract only. 仅离线校验三通道曲线单调性和端点；须证明仅作用于面板，不影响 HDMI、录制或 NV。 */
typedef struct { uint16_t ramp[3][256]; } fx30_lcd_calibration_spec;

/* 照片预拍摄 — host contract only. 先用模拟帧验证半按、全按、取消、卡满与超时释放；不得复用 α6700 地址。 */
typedef struct { uint32_t window_ms, max_frames; size_t byte_limit; } fx30_pre_capture_spec;

/* 温度监视 — host contract only. 复用 checks 的按需读数，先确认温区归属和过期策略，不调风扇。 */
typedef struct { int zone, milli_c; uint64_t sampled_ms; } fx30_thermal_spec;

/* 伪色曝光 — host contract only. 先确认信号范围和伽马，再验证分段边界；不把 Y 码值标作 IRE。 */
typedef struct { uint8_t upper_y[8]; uint32_t rgb[8]; } fx30_false_color_spec;

/* 双斑马纹 — host contract only. 验证阈值、图案间距和原厂斑马纹互斥。 */
typedef struct { uint8_t low_y, high_y, period_px; } fx30_zebra_spec;

/* 对焦峰值 — host contract only. 用合成边缘验证噪声抑制，确认放大对焦坐标。 */
typedef struct { uint16_t edge_threshold; uint32_t rgb; } fx30_focus_peaking_spec;

/* 视频预录制 — host contract only. 独立于照片预拍；先离线验证关键帧、音画时间戳、容量上限和取消释放。 */
typedef struct { uint32_t window_ms; size_t byte_limit; } fx30_video_preroll_spec;
