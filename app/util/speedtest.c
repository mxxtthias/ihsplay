#include "speedtest.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "logging.h"
#include "util/applog.h"

#define WORKERS 3
#define WARM_MS 1000
#define RUN_MS 7000
#define MIN_MEASURED_MS 3000
#define CONNECT_TIMEOUT_MS 3000
#define RECV_SLICE_MS 400
#define IDLE_LIMIT_MS 2500
#define MAX_SERVERS 8
#define TAG "SpeedTest"

typedef struct url_t {
    char host[128];
    char port[8];
    char path[256];
} url_t;

/* Plain HTTP only (this app has no TLS). Easy to swap for another server with speedtest.txt next to the settings.
 * Only servers that answer a plain HTTP GET directly with the file are useful here: Cloudflare over HTTP sometimes
 * refuses with 403 and the others in this list only redirect to HTTPS or are gone. Order: thinkbroadband answered
 * in testing on the TV, then the closest big mirrors. */
static const char *const builtin_servers[] = {
        "http://ipv4.download.thinkbroadband.com/100MB.zip",
        "http://ping.online.net/100Mo.dat",
        "http://ash-speed.hetzner.com/100MB.bin",
        "http://speedtest.belwue.net/100M",
        "http://speed.cloudflare.com/__down?bytes=100000000",
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static speedtest_state_t state = SPEEDTEST_IDLE;
static volatile int stop_flag = 0;
static int64_t started_ms = 0;
static uint64_t attempt_bytes = 0;      // body bytes of the server being tried (atomic)
static int64_t attempt_start_ms = 0;
static int64_t warm_ms = -1;            // when the warm-up ended, -1 until then
static uint64_t warm_bytes = 0;
static int64_t last_ms = 0;
static double result_mbps = 0;
static char result_server[128] = "";

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool url_parse(const char *text, url_t *out) {
    if (strncmp(text, "http://", 7) != 0) {
        return false;
    }
    const char *host = text + 7;
    const char *slash = strchr(host, '/');
    size_t host_len = slash != NULL ? (size_t) (slash - host) : strlen(host);
    if (host_len == 0 || host_len >= sizeof(out->host)) {
        return false;
    }
    char hostport[sizeof(out->host)];
    memcpy(hostport, host, host_len);
    hostport[host_len] = '\0';
    char *colon = strchr(hostport, ':');
    if (colon != NULL) {
        *colon = '\0';
        snprintf(out->port, sizeof(out->port), "%s", colon + 1);
    } else {
        snprintf(out->port, sizeof(out->port), "80");
    }
    snprintf(out->host, sizeof(out->host), "%s", hostport);
    snprintf(out->path, sizeof(out->path), "%s", slash != NULL ? slash : "/");
    return out->host[0] != '\0' && out->port[0] != '\0';
}

/* Connects with a timeout. Returns a blocking socket with short receive timeouts, or -1. */
static int connect_to(const url_t *url) {
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *list = NULL;
    if (getaddrinfo(url->host, url->port, &hints, &list) != 0 || list == NULL) {
        return -1;
    }
    int fd = -1;
    for (struct addrinfo *ai = list; ai != NULL && fd < 0 && !stop_flag; ai = ai->ai_next) {
        int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0) {
            continue;
        }
        int rcvbuf = 512 * 1024;
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
        int flags = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(s, ai->ai_addr, ai->ai_addrlen);
        bool ok = rc == 0;
        if (rc < 0 && errno == EINPROGRESS) {
            int64_t until = now_ms() + CONNECT_TIMEOUT_MS;
            while (!stop_flag) {
                int64_t left = until - now_ms();
                if (left <= 0) {
                    break;
                }
                struct pollfd pfd = {.fd = s, .events = POLLOUT};
                int pr = poll(&pfd, 1, left < 200 ? (int) left : 200);
                if (pr > 0) {
                    int err = 0;
                    socklen_t len = sizeof(err);
                    ok = getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
                    break;
                }
            }
        }
        if (!ok) {
            close(s);
            continue;
        }
        fcntl(s, F_SETFL, flags);
        struct timeval tv = {.tv_sec = 0, .tv_usec = RECV_SLICE_MS * 1000};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        fd = s;
    }
    freeaddrinfo(list);
    return fd;
}

static void count_bytes(size_t n) {
    uint64_t total = __atomic_add_fetch(&attempt_bytes, n, __ATOMIC_RELAXED);
    int64_t now = now_ms();
    pthread_mutex_lock(&mutex);
    last_ms = now;
    if (warm_ms < 0 && now - attempt_start_ms >= WARM_MS) {
        warm_ms = now;
        warm_bytes = total;
    }
    pthread_mutex_unlock(&mutex);
}

/* One download after another until the time is up: a file that ends early is simply asked for again. Returns the
 * number of body bytes that arrived. */
static uint64_t download_loop(const url_t *url, int64_t deadline) {
    uint64_t total = 0;
    static const char request_fmt[] = "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: IHSplay\r\nAccept: */*\r\n"
                                      "Connection: close\r\n\r\n";
    while (!stop_flag && now_ms() < deadline) {
        int fd = connect_to(url);
        if (fd < 0) {
            break;
        }
        char request[512];
        int req_len = snprintf(request, sizeof(request), request_fmt, url->path, url->host);
        if (req_len <= 0 || send(fd, request, (size_t) req_len, MSG_NOSIGNAL) != req_len) {
            close(fd);
            break;
        }
        char buffer[64 * 1024];
        size_t header_len = 0;
        bool headers_done = false;
        int64_t last_data = now_ms();
        bool failed = false;
        while (!stop_flag && now_ms() < deadline) {
            size_t space = headers_done ? sizeof(buffer) : sizeof(buffer) - 1 - header_len;
            if (space == 0) {
                failed = true;
                break;
            }
            ssize_t n = recv(fd, buffer + (headers_done ? 0 : header_len), space, 0);
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                    if (now_ms() - last_data > IDLE_LIMIT_MS) {
                        failed = true;
                        break;
                    }
                    continue;
                }
                failed = true;
                break;
            }
            if (n == 0) {
                break; // The file ended
            }
            last_data = now_ms();
            if (headers_done) {
                total += (uint64_t) n;
                count_bytes((size_t) n);
                continue;
            }
            header_len += (size_t) n;
            buffer[header_len] = '\0';
            char *end = strstr(buffer, "\r\n\r\n");
            if (end == NULL) {
                continue;
            }
            int status = 0;
            if (sscanf(buffer, "HTTP/%*d.%*d %d", &status) != 1 || (status != 200 && status != 206)) {
                commons_log_warn(TAG, "%s answered %d, not a download", url->host, status);
                failed = true;
                break;
            }
            headers_done = true;
            size_t body = header_len - (size_t) (end + 4 - buffer);
            if (body > 0) {
                total += body;
                count_bytes(body);
            }
        }
        close(fd);
        if (failed) {
            break;
        }
    }
    return total;
}

typedef struct worker_arg_t {
    url_t url;
    int64_t deadline;
    uint64_t got;
} worker_arg_t;

static void *worker_main(void *arg) {
    worker_arg_t *w = arg;
    w->got = download_loop(&w->url, w->deadline);
    return NULL;
}

static int load_servers(url_t *out, int max) {
    int count = 0;
    FILE *file = app_data_fopen("speedtest.txt", "r", NULL, 0);
    if (file != NULL) {
        char line[400];
        while (count < max && fgets(line, sizeof(line), file) != NULL) {
            line[strcspn(line, "\r\n")] = '\0';
            char *start = line;
            while (*start == ' ' || *start == '\t') {
                start++;
            }
            if (*start == '\0' || *start == '#') {
                continue;
            }
            if (url_parse(start, &out[count])) {
                count++;
            } else {
                commons_log_warn(TAG, "Ignoring \"%s\" in speedtest.txt: only http:// URLs work", start);
            }
        }
        fclose(file);
    }
    for (size_t i = 0; i < sizeof(builtin_servers) / sizeof(builtin_servers[0]) && count < max; i++) {
        if (url_parse(builtin_servers[i], &out[count])) {
            count++;
        }
    }
    return count;
}

static void *boss_main(void *arg) {
    (void) arg;
    url_t servers[MAX_SERVERS];
    int server_count = load_servers(servers, MAX_SERVERS);
    bool done = false;
    double mbps = 0;
    char server_name[128] = "";
    for (int i = 0; i < server_count && !stop_flag && !done; i++) {
        int64_t begin = now_ms();
        pthread_mutex_lock(&mutex);
        attempt_start_ms = begin;
        warm_ms = -1;
        warm_bytes = 0;
        last_ms = begin;
        __atomic_store_n(&attempt_bytes, 0, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&mutex);

        worker_arg_t args[WORKERS];
        pthread_t threads[WORKERS];
        bool started[WORKERS];
        for (int k = 0; k < WORKERS; k++) {
            args[k].url = servers[i];
            args[k].deadline = begin + RUN_MS;
            args[k].got = 0;
            started[k] = pthread_create(&threads[k], NULL, worker_main, &args[k]) == 0;
        }
        for (int k = 0; k < WORKERS; k++) {
            if (started[k]) {
                pthread_join(threads[k], NULL);
            }
        }
        if (stop_flag) {
            break;
        }
        pthread_mutex_lock(&mutex);
        int64_t measured_ms = warm_ms >= 0 ? last_ms - warm_ms : 0;
        uint64_t measured_bytes = __atomic_load_n(&attempt_bytes, __ATOMIC_RELAXED) - warm_bytes;
        pthread_mutex_unlock(&mutex);
        if (warm_ms >= 0 && measured_ms >= MIN_MEASURED_MS && measured_bytes > 0) {
            mbps = (double) measured_bytes * 8.0 / ((double) measured_ms * 1000.0);
            snprintf(server_name, sizeof(server_name), "%s", servers[i].host);
            done = true;
            commons_log_info(TAG, "%.1f Mbps from %s (%llu bytes in %lld ms after the warm-up)", mbps, servers[i].host,
                             (unsigned long long) measured_bytes, (long long) measured_ms);
        } else {
            commons_log_warn(TAG, "No usable measurement from %s (%llu bytes), trying the next server", servers[i].host,
                             (unsigned long long) __atomic_load_n(&attempt_bytes, __ATOMIC_RELAXED));
        }
    }
    pthread_mutex_lock(&mutex);
    if (stop_flag) {
        state = SPEEDTEST_IDLE;
    } else if (done) {
        result_mbps = mbps;
        snprintf(result_server, sizeof(result_server), "%s", server_name);
        state = SPEEDTEST_DONE;
    } else {
        commons_log_warn(TAG, "No test server could be reached");
        state = SPEEDTEST_FAILED;
    }
    pthread_mutex_unlock(&mutex);
    return NULL;
}

bool speedtest_start(void) {
    pthread_mutex_lock(&mutex);
    if (state == SPEEDTEST_RUNNING) {
        pthread_mutex_unlock(&mutex);
        return false;
    }
    state = SPEEDTEST_RUNNING;
    stop_flag = 0;
    started_ms = now_ms();
    result_mbps = 0;
    result_server[0] = '\0';
    warm_ms = -1;
    __atomic_store_n(&attempt_bytes, 0, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&mutex);
    pthread_t thread;
    if (pthread_create(&thread, NULL, boss_main, NULL) != 0) {
        pthread_mutex_lock(&mutex);
        state = SPEEDTEST_FAILED;
        pthread_mutex_unlock(&mutex);
        return true;
    }
    pthread_detach(thread);
    return true;
}

void speedtest_cancel(void) {
    stop_flag = 1;
}

speedtest_state_t speedtest_state(void) {
    pthread_mutex_lock(&mutex);
    speedtest_state_t s = state;
    pthread_mutex_unlock(&mutex);
    return s;
}

void speedtest_reset(void) {
    pthread_mutex_lock(&mutex);
    if (state == SPEEDTEST_DONE || state == SPEEDTEST_FAILED) {
        state = SPEEDTEST_IDLE;
    }
    pthread_mutex_unlock(&mutex);
}

double speedtest_live_mbps(void) {
    pthread_mutex_lock(&mutex);
    double mbps = 0;
    if (state == SPEEDTEST_RUNNING && warm_ms >= 0) {
        int64_t span = now_ms() - warm_ms;
        uint64_t bytes = __atomic_load_n(&attempt_bytes, __ATOMIC_RELAXED) - warm_bytes;
        if (span >= 500) {
            mbps = (double) bytes * 8.0 / ((double) span * 1000.0);
        }
    }
    pthread_mutex_unlock(&mutex);
    return mbps;
}

double speedtest_elapsed_s(void) {
    pthread_mutex_lock(&mutex);
    double s = state == SPEEDTEST_RUNNING ? (double) (now_ms() - started_ms) / 1000.0 : 0;
    pthread_mutex_unlock(&mutex);
    return s;
}

double speedtest_result(char *server, size_t size) {
    pthread_mutex_lock(&mutex);
    double mbps = result_mbps;
    if (server != NULL && size > 0) {
        snprintf(server, size, "%s", result_server);
    }
    pthread_mutex_unlock(&mutex);
    return mbps;
}

int speedtest_recommend_bitrate_kbps(double mbps) {
    static const int choices[] = {5000, 8000, 12000, 16000, 20000};
    double usable_kbps = mbps * 1000.0 * 0.5;
    /* Measured fast enough for more than the proven 20 Mbit/s: Adaptive lets Steam use up to 30 Mbit/s but lower
     * the rate when packets are lost, which matters on Wi-Fi where large keyframes break up. */
    if (usable_kbps >= 30000.0) {
        return -2;
    }
    int pick = choices[0];
    for (size_t i = 0; i < sizeof(choices) / sizeof(choices[0]); i++) {
        if ((double) choices[i] <= usable_kbps) {
            pick = choices[i];
        }
    }
    return pick;
}
