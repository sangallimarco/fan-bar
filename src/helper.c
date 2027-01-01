// Root helper. Owns the fan rule and every safety check. Hands the fan back to macOS when in doubt.
// Commands (one per connection): status | auto | fixed <rpm> | curve <startC> <fullC>
#include "smc.h"
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_SOCKET "/var/run/macminifan.sock"
#define HOT_ON 100.0f     // peak sensor, two readings in a row: full speed in any manual mode
#define HOT_OFF 92.0f
#define SMOOTH 0.3f       // share of each new reading, so brief spikes do not move the fan
#define STEP_DOWN 150.0f  // rpm per tick, so the fan slows gently
#define BACKOFF 30.0      // seconds on Auto after an error

typedef enum { AUTO, FIXED, CURVE } Mode;
static const char *const mode_name[] = {"auto", "fixed", "curve"};

static Mode mode = AUTO;
static float fixed_rpm, lo_c, hi_c, applied, temp_avg, temp_hot, temp_smooth;
static FanInfo fan;
static bool sensors_ok, overheat, controlling, sleeping;
static int reverts, hot_count;
static double last_beat, blocked_until;
static const char *err = "none";

static bool dry;
static double beat_timeout = 10;
static const char *fake_file;   // dry run only: "<avg> <peak> [writefail|revert|stomp|stomp2]" or "fail"
static char fake_flag[16];
static int fake_mode, fake_fans = 1;
static float fake_target;

static const char *sock_path = DEFAULT_SOCKET;
static io_connect_t power_port;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static bool hw_auto(void) {
    if (!dry) return smc_set_auto();
    fake_mode = 0;
    return true;
}
static bool hw_rpm(float rpm) {
    if (!dry) return smc_set_rpm(rpm);
    if (!strcmp(fake_flag, "writefail")) return false;
    fake_mode = strcmp(fake_flag, "revert") ? 1 : 0;
    fake_target = rpm;
    return true;
}
static bool hw_read(void) {
    if (fake_file) {
        fan = (FanInfo){.count = fake_fans, .min = 1700, .max = 4499};
        for (int i = 0; i < fan.count; i++) { fan.rpm[i] = fake_mode ? fake_target : 1700; fan.target[i] = 1700; }
    }
    else if (!smc_read_fan(&fan)) return false;
    for (int i = 0; dry && i < fan.count; i++) {
        bool stomped = !strcmp(fake_flag, "stomp") || (i == 1 && !strcmp(fake_flag, "stomp2"));
        fan.mode[i] = fake_mode;
        if (fake_mode) fan.target[i] = stomped ? 1000 : fake_target;
    }
    if (fake_file) {
        FILE *f = fopen(fake_file, "r");
        fake_flag[0] = 0;
        int n = f ? fscanf(f, "%f %f %15s", &temp_avg, &temp_hot, fake_flag) : 0;
        if (f) fclose(f);
        return n >= 2;
    }
    return smc_read_temps(&temp_avg, &temp_hot);
}

// True when every fan is manual and aims at the speed we set.
static bool fans_as_set(void) {
    for (int i = 0; i < fan.count; i++)
        if (fan.mode[i] != 1 || fabsf(fan.target[i] - applied) >= 25) return false;
    return true;
}
static bool any_manual(void) {
    for (int i = 0; i < fan.count; i++) if (fan.mode[i] == 1) return true;
    return false;
}

static void release_fan(void) {
    if (controlling && !hw_auto()) { err = "could-not-restore-auto"; return; }  // retried next tick
    if (controlling && !strcmp(err, "could-not-restore-auto")) err = "none";
    controlling = false;
    applied = 0;
    reverts = 0;
}
static void fail(const char *why) {
    fprintf(stderr, "error: %s, returning to auto\n", why);
    err = why;
    mode = AUTO;
    blocked_until = now() + BACKOFF;
    release_fan();
}

static void tick(void) {
    sensors_ok = hw_read();
    if (sensors_ok) temp_smooth = temp_smooth > 0 ? temp_smooth + SMOOTH * (temp_avg - temp_smooth) : temp_avg;
    if (mode != AUTO && now() - last_beat > beat_timeout) {
        fprintf(stderr, "app stopped responding, returning to auto\n");
        mode = AUTO;
    }
    if (mode == AUTO) { overheat = false; hot_count = 0; release_fan(); return; }
    if (!sensors_ok) { fail("sensor-failure"); return; }

    if (controlling) {                       // did macOS, or another fan app, take over?
        if (!fans_as_set()) { if (++reverts >= 3) { fail("control-taken-back"); return; } }
        else reverts = 0;
    }
    hot_count = temp_hot >= HOT_ON ? hot_count + 1 : 0;
    overheat = overheat ? temp_hot >= HOT_OFF : hot_count >= 2;
    float want;
    if (overheat) want = fan.max;
    else if (mode == FIXED) want = fixed_rpm;
    else want = fan.min + (temp_smooth - lo_c) / (hi_c - lo_c) * (fan.max - fan.min);
    want = fminf(fmaxf(want, fan.min), fan.max);
    if (mode == CURVE && applied > 0 && want < applied - STEP_DOWN) want = applied - STEP_DOWN;

    if (!controlling || fabsf(want - applied) >= 25 || !fans_as_set()) {
        controlling = true;                  // set first, so a half-finished write is undone
        if (!hw_rpm(want)) { fail("write-rejected"); return; }
        applied = want;
    }
}

static void handle(char *line, char *reply, size_t n) {
    float a, b;
    char extra;
    Mode want = mode;
    const char *bad = NULL;
    if (!strcmp(line, "status")) goto report;
    if (!strcmp(line, "auto")) { mode = AUTO; err = "none"; blocked_until = 0; tick(); goto report; }
    if (sscanf(line, "fixed %f %c", &a, &extra) == 1 && isfinite(a)) {
        if (a < fan.min || a > fan.max) bad = "rpm-out-of-range";
        else { want = FIXED; }
    } else if (sscanf(line, "curve %f %f %c", &a, &b, &extra) == 2 && isfinite(a) && isfinite(b)) {
        if (a < 40 || b > 95 || b - a < 5) bad = "bad-temperatures";
        else { want = CURVE; }
    } else bad = "unknown-command";
    if (!bad && (sleeping || now() < blocked_until)) goto report;   // err still says why
    if (bad) { snprintf(reply, n, "error %s\n", bad); return; }

    bool changed = want != mode || (want == FIXED ? a != fixed_rpm : (a != lo_c || b != hi_c));
    if (want == FIXED) fixed_rpm = a; else { lo_c = a; hi_c = b; }
    mode = want;
    err = "none";
    last_beat = now();
    if (changed) tick();
report:;
    char second[48] = "";
    if (fan.count > 1) snprintf(second, sizeof second, " rpm2=%.0f target2=%.0f", fan.rpm[1], fan.target[1]);
    snprintf(reply, n, "ok mode=%s temp=%.1f peak=%.1f rpm=%.0f target=%.0f min=%.0f max=%.0f manual=%d overheat=%d sensors=%d err=%s%s\n",
             mode_name[mode], temp_avg, temp_hot, fan.rpm[0], fan.target[0], fan.min, fan.max, any_manual(), overheat, sensors_ok, err, second);
}

static void serve(int listener, uid_t allowed) {
    int c = accept(listener, NULL, NULL);
    if (c < 0) return;
    uid_t uid; gid_t gid;
    char buf[64], reply[320];
    struct timeval tv = {.tv_usec = 300000};
    fcntl(c, F_SETFL, 0);
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (getpeereid(c, &uid, &gid) == 0 && (uid == allowed || uid == 0)) {
        ssize_t n = read(c, buf, sizeof buf - 1);
        if (n > 0) {
            buf[n] = 0;
            buf[strcspn(buf, "\r\n")] = 0;
            handle(buf, reply, sizeof reply);
            write(c, reply, strlen(reply));
        }
    }
    close(c);
}

static void quit(void) {
    mode = AUTO;
    bool ok = hw_auto();
    unlink(sock_path);
    fprintf(stderr, ok ? "stopped, fan is on auto\n" : "stopped, but could not restore auto\n");
    exit(ok ? 0 : 1);
}

static void going_to_sleep(void) { sleeping = true; mode = AUTO; release_fan(); }
static void woke_up(void) { sleeping = false; }   // the app's next message restores its mode

static void power_event(void *ctx, io_service_t s, natural_t type, void *arg) {
    (void)ctx; (void)s;
    if (type == kIOMessageSystemWillSleep) going_to_sleep();
    if (type == kIOMessageSystemHasPoweredOn || type == kIOMessageSystemWillNotSleep) woke_up();
    if (type == kIOMessageSystemWillSleep || type == kIOMessageCanSystemSleep)
        IOAllowPowerChange(power_port, (long)arg);
}

int main(int argc, char **argv) {
    long uid = -1;
    bool reset = false;
    const char *alt_socket = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--dry-run")) dry = true;
        else if (!strcmp(argv[i], "--reset")) reset = true;
        else if (i + 1 < argc && !strcmp(argv[i], "--uid")) uid = atol(argv[++i]);
        else if (i + 1 < argc && !strcmp(argv[i], "--socket")) alt_socket = argv[++i];
        else if (i + 1 < argc && !strcmp(argv[i], "--fake")) fake_file = argv[++i];
        else if (i + 1 < argc && !strcmp(argv[i], "--fake-fans")) fake_fans = atoi(argv[++i]) == 2 ? 2 : 1;
        else if (i + 1 < argc && !strcmp(argv[i], "--timeout")) beat_timeout = atof(argv[++i]);
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (!dry && (alt_socket || fake_file || fake_fans != 1 || beat_timeout != 10)) { fputs("test options need --dry-run\n", stderr); return 2; }
    if (!dry && geteuid() != 0) { fputs("must run as root (or use --dry-run)\n", stderr); return 1; }
    if (!fake_file && !smc_open()) { fputs("cannot open the fan controller\n", stderr); return 1; }
    if (reset) return hw_auto() ? 0 : 1;
    if (uid <= 0) { fputs("--uid is required\n", stderr); return 2; }
    if (alt_socket) sock_path = alt_socket;

    signal(SIGPIPE, SIG_IGN);
    if (!hw_auto()) { err = "could-not-restore-auto"; controlling = true; }  // also cleans up after a crash

    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if (strlen(sock_path) >= sizeof addr.sun_path) { fputs("socket path too long\n", stderr); return 2; }
    strcpy(addr.sun_path, sock_path);
    unlink(sock_path);
    int l = socket(AF_UNIX, SOCK_STREAM, 0);
    umask(0177);
    if (l < 0 || bind(l, (struct sockaddr *)&addr, sizeof addr) || chown(sock_path, (uid_t)uid, (gid_t)-1) || listen(l, 8)) {
        perror("socket"); return 1;
    }
    fcntl(l, F_SETFL, O_NONBLOCK);

    dispatch_queue_t q = dispatch_queue_create("fan", DISPATCH_QUEUE_SERIAL);   // everything runs on this queue
    dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, q);
    dispatch_source_set_timer(t, DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC, NSEC_PER_SEC / 5);
    dispatch_source_set_event_handler(t, ^{ tick(); });
    dispatch_source_t a = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)l, 0, q);
    dispatch_source_set_event_handler(a, ^{ serve(l, (uid_t)uid); });
    int sigs[] = {SIGTERM, SIGINT, SIGHUP};
    for (int i = 0; i < 3; i++) {
        signal(sigs[i], SIG_IGN);
        dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)sigs[i], 0, q);
        dispatch_source_set_event_handler(s, ^{ quit(); });
        dispatch_resume(s);
    }
    for (int i = 0; dry && i < 2; i++) {     // tests: USR1 = going to sleep, USR2 = woke up
        int sig = i ? SIGUSR2 : SIGUSR1;
        signal(sig, SIG_IGN);
        dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)sig, 0, q);
        dispatch_source_set_event_handler(s, ^{ if (i) woke_up(); else going_to_sleep(); });
        dispatch_resume(s);
    }
    IONotificationPortRef port;
    io_object_t notifier;
    power_port = IORegisterForSystemPower(NULL, &port, power_event, &notifier);
    if (power_port) IONotificationPortSetDispatchQueue(port, q);
    dispatch_resume(t);
    dispatch_resume(a);
    dispatch_main();
}
