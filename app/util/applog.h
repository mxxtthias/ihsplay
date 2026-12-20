#pragma once

/*
 * Log file next to the app's other data (SDL_GetPrefPath), written in addition to PmLog, which a TV owner can't read
 * without root. Every message that goes through commons_log_* ends up here: the build wraps commons_log_vprintf
 * (-Wl,--wrap), so SDL, LVGL, SS4S and ihslib messages are included without touching the commons submodule.
 *
 * Files: ihsplay.log (current run) and ihsplay.1.log (the run before, or the part that overflowed).
 * Level: Info; Debug if an empty file `debug` exists. On webOS SDL_GetPrefPath has no trailing slash, so the names
 * are glued to the app folder's: applications/org.mariotaku.ihsplayihsplay.log and org.mariotaku.ihsplaydebug.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/** Open the log. Messages logged before this are held back (up to 16 KiB) and written first. */
void applog_open(void);

/**
 * Install handlers for SIGSEGV, SIGABRT, SIGBUS, SIGILL and SIGFPE that write "CRASH: signal ..." and, where the C
 * library can, a stack trace to the log file before the app dies, so a crash leaves a trace instead of a log that just
 * stops (the TV only shows the home screen). Call after applog_open.
 */
void applog_install_crash_handler(void);

/** Flush and close. Messages logged afterwards go to PmLog only. */
void applog_close(void);

/** Full path of the current log file, or NULL if no file could be opened. */
const char *applog_path(void);

/** Full path of the file that turns on Debug (read at start), or NULL if there is no log directory. */
const char *applog_debug_marker_path(void);

/** True if this run logs at Debug level. */
bool applog_is_debug(void);

/**
 * Copy the most recent warnings and errors (at most the last few, newest last) that were logged in the last
 * max_age_s seconds into out, one "tag: message" per line, each cut to a length that fits a dialog.
 * @return the number of lines written (0 if there was nothing recent)
 */
int applog_recent_issues(char *out, size_t size, int max_age_s);

/**
 * Copy the last lines of the log (the same lines the log file gets, cut to a screen width) into out, oldest first.
 * @return the number of bytes written, without the terminator
 */
size_t applog_snapshot(char *out, size_t size);

/**
 * Open a small file that has to survive between runs (settings, host keys). The places are tried in the order the log
 * file uses: for reading, the first one where the file exists; for writing, the first one where it can be created.
 * @param used_path if not NULL, receives the path that was opened
 * @return the file, or NULL if it exists nowhere (reading) or can be written nowhere (writing)
 */
FILE *app_data_fopen(const char *name, const char *mode, char *used_path, size_t used_size);
