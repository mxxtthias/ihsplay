#pragma once

#include <stdbool.h>
#include <stddef.h>

/*
 * Download speed test, to suggest a streaming bitrate. It downloads a big file over plain HTTP (this app has no TLS)
 * on three connections for a few seconds and counts what arrives. That is the speed of this TV's connection to the
 * internet, not of the link between the TV and the PC that streams, which is what limits the stream: a clean Wi-Fi
 * with a slow internet plan reads low here, and a congested Wi-Fi can read high. The suggestion is half the speed
 * measured, so it errs on the low side.
 *
 * Servers: the built-in list, or one URL per line (# starts a comment) in a speedtest.txt next to the settings.
 */

typedef enum speedtest_state_t {
    SPEEDTEST_IDLE = 0,
    SPEEDTEST_RUNNING,
    SPEEDTEST_DONE,
    SPEEDTEST_FAILED,
} speedtest_state_t;

/** Start a test on background threads. @return false if one is still running (or still stopping). */
bool speedtest_start(void);

/** Stop a running test. The state goes back to IDLE once its threads are done. */
void speedtest_cancel(void);

/** Where the test is. DONE and FAILED stay until the next speedtest_start() (or speedtest_reset()). */
speedtest_state_t speedtest_state(void);

/** Back to IDLE after reading a DONE or FAILED result. */
void speedtest_reset(void);

/** The speed so far in Mbit/s, 0 until the first second (warm-up) has passed. */
double speedtest_live_mbps(void);

/** Seconds since the running test began. */
double speedtest_elapsed_s(void);

/** The speed of the last DONE test in Mbit/s. @param server receives the host it was measured against (optional) */
double speedtest_result(char *server, size_t size);

/** The streaming bitrate in kbit/s to suggest for a measured speed: the highest fixed choice of 5, 8, 12, 16 and
 * 20 Mbit/s that is at most half of it, or Adaptive (-2) when half of it reaches 30 Mbit/s (Adaptive lets Steam use
 * up to 30 Mbit/s and back off on loss). The measurement is of the TV's internet connection, not of the TV-to-PC
 * link, so the result is only a starting point; Adaptive or a lower fixed bitrate is safer on Wi-Fi. */
int speedtest_recommend_bitrate_kbps(double mbps);
