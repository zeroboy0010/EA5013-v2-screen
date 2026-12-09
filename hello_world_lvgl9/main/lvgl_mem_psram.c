/**
 * @file lvgl_mem_psram.c
 * @brief (intentionally empty)
 *
 * The LVGL custom PSRAM allocator now lives in display.c, so that a plain
 * `ninja` relink picks it up without a CMake reconfigure (adding a brand-new
 * source file to CMakeLists requires CMake to re-run, which the bare ninja
 * build task does not trigger). This file is kept only so the CMakeLists entry
 * that references it still resolves; it defines nothing.
 */
