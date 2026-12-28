// SPDX-License-Identifier: GPL-3.0-only
/* pilot_videomodel - FX30 6.01 video modes: 4K Open Gate + HD oversampling.
 *
 * RAM-only. Everything is verify-before-write with rollback, following the
 * camera-validated layer order of fx30-open-gate-test:
 *   apply:   CP tables -> stored records -> output size -> av-cam encoder
 *            data (/dev/mem) -> libmpr (in-process) -> lcd screen
 *   restore: exact reverse.
 * Native Sony settings are checked, never normalized. 4K playback is
 * provided by the separate Playback and Display module.
 *
 * The patch sites, byte values, layer order and guard layout are from the
 * camera-validated design JSONs of fx30-open-gate-test, the work of
 * Arcane Lantern (https://github.com/ArcaneLantern) and its NOTICE
 * contributors, GPL-3.0-only. This module is based on Arcane Lantern's work.
 */
/* Implementation is split into small ordered fragments to keep each file below 1000 lines. */
#include "videomodel_core.inc"
#include "videomodel_recording.inc"
#include "videomodel_layers.inc"
#include "videomodel_menu.inc"