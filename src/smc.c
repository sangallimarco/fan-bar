#include "smc.h"
#include <IOKit/IOKitLib.h>
#include <math.h>
#include <string.h>
#include <sys/sysctl.h>

typedef struct {
    uint32_t key;
    struct { uint8_t a, b, c, d; uint16_t r; } vers;
    struct { uint16_t a, b; uint32_t c, d, e; } limits;
    struct { uint32_t size, type; uint8_t attr; } info;
    uint8_t result, status, cmd;
    uint32_t data32;
    uint8_t bytes[32];
} SMCParam;
_Static_assert(sizeof(SMCParam) == 80, "SMC struct layout");

enum { CMD_READ = 5, CMD_WRITE = 6, CMD_INFO = 9 };
#define FOURCC(s) ((uint32_t)(s)[0] << 24 | (uint32_t)(s)[1] << 16 | (uint32_t)(s)[2] << 8 | (uint32_t)(s)[3])

static io_connect_t conn;

bool smc_open(void) {
    if (conn) return true;
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSMC"));
    if (!s) return false;
    kern_return_t r = IOServiceOpen(s, mach_task_self(), 0, &conn);
    IOObjectRelease(s);
    if (r != KERN_SUCCESS) conn = 0;
    return conn != 0;
}

static bool call(SMCParam *in, SMCParam *out) {
    size_t n = sizeof *out;
    memset(out, 0, n);
    return IOConnectCallStructMethod(conn, 2, in, sizeof *in, out, &n) == KERN_SUCCESS && out->result == 0;
}

static bool key_info(const char *key, uint32_t *size, uint32_t *type) {
    SMCParam in = {0}, out;
    in.key = FOURCC(key); in.cmd = CMD_INFO;
    if (!call(&in, &out)) return false;
    *size = out.info.size; *type = out.info.type;
    return true;
}

static bool read_key(const char *key, const char *type, void *dst, uint32_t want) {
    uint32_t size, t;
    SMCParam in = {0}, out;
    if (!key_info(key, &size, &t) || size != want || t != FOURCC(type)) return false;
    in.key = FOURCC(key); in.info.size = size; in.cmd = CMD_READ;
    if (!call(&in, &out)) return false;
    memcpy(dst, out.bytes, want);
    return true;
}

static bool write_key(const char *key, const char *type, const void *src, uint32_t len) {
    uint32_t size, t;
    SMCParam in = {0}, out;
    if (!key_info(key, &size, &t) || size != len || t != FOURCC(type)) return false;
    in.key = FOURCC(key); in.info.size = size; in.cmd = CMD_WRITE;
    memcpy(in.bytes, src, len);
    return call(&in, &out);
}

static bool read_float(const char *key, float *v) {
    return read_key(key, "flt ", v, 4) && isfinite(*v);
}

// "F0Ac" for fan 0, "F1Ac" for fan 1.
static const char *fan_key(char buf[5], int fan, const char *what) {
    buf[0] = 'F'; buf[1] = (char)('0' + fan); buf[2] = what[0]; buf[3] = what[1]; buf[4] = 0;
    return buf;
}

static int fan_count(void) {
    uint8_t n;
    return smc_open() && read_key("FNum", "ui8 ", &n, 1) && n >= 1 && n <= MAX_FANS ? n : 0;
}

bool smc_read_fan(FanInfo *f) {
    char k[5];
    *f = (FanInfo){.count = fan_count(), .max = 10000};
    for (int i = 0; i < f->count; i++) {
        uint8_t m;
        float min, max;
        if (!read_float(fan_key(k, i, "Ac"), &f->rpm[i]) || !read_float(fan_key(k, i, "Mn"), &min) ||
            !read_float(fan_key(k, i, "Mx"), &max) || !read_float(fan_key(k, i, "Tg"), &f->target[i]) ||
            !read_key(fan_key(k, i, "Md"), "ui8 ", &m, 1)) return false;
        f->mode[i] = m;
        f->min = fmaxf(f->min, min);
        f->max = fminf(f->max, max);
    }
    return f->count > 0 && f->min >= 500 && f->max > f->min;
}

// Sensor names differ per chip, and one name can mean something else on another chip, so each
// model has its own list. Only add a model after checking its sensors under load.
#define MAX_SENSORS 10
static const struct { const char *model, *avg[MAX_SENSORS], *peak[MAX_SENSORS]; } models[] = {
    // Mac mini, M1. The Tp?b / Tp?z keys read a fixed 7-15 C above these, so they are not used.
    {"Macmini9,1",
     {"Tp2a", "Tp3a", "Tp4a", "Tp5a", "Tp7a", "Tp8a", "Tp9a"},
     {"Tp2x", "Tp3x", "Tp4x", "Tp5x", "Tp7x", "Tp8x", "Tp9x"}},
    // MacBook Pro 14", M2 Max: eight performance cores, then the efficiency cores. An idle performance
    // core powers off and reads under 10 C, which hottest() skips. The efficiency cores stay on.
    {"Mac14,5",
     {"Tp01", "Tp05", "Tp09", "Tp0D", "Tp0X", "Tp0b", "Tp0f", "Tp0j", "Te05"},
     {"Tp02", "Tp06", "Tp0A", "Tp0E", "Tp0Y", "Tp0c", "Tp0g", "Tp0k", "Te06"}},
};

static int model_index(void) {
    static int found = -2;
    if (found != -2) return found;
    char name[64] = "";
    size_t n = sizeof name - 1;
    sysctlbyname("hw.model", name, &n, NULL, 0);
    int r = -1;
    for (int i = 0; i < (int)(sizeof models / sizeof *models); i++)
        if (!strcmp(name, models[i].model)) r = i;
    return found = r;
}

static bool hottest(const char *const *keys, float *out) {
    float best = 0, v;
    for (int i = 0; i < MAX_SENSORS && keys[i]; i++)
        if (read_float(keys[i], &v) && v > 10 && v < 130 && v > best) best = v;
    *out = best;
    return best > 0;
}

bool smc_read_temps(float *avg, float *hot) {
    int m = model_index();
    return m >= 0 && smc_open() && hottest(models[m].avg, avg) && hottest(models[m].peak, hot);
}

bool smc_set_auto(void) {
    char k[5];
    uint8_t m = 0;
    int n = fan_count();
    bool ok = n > 0;
    for (int i = 0; i < n; i++) ok = write_key(fan_key(k, i, "Md"), "ui8 ", &m, 1) && ok;   // try every fan
    return ok;
}

bool smc_set_rpm(float rpm) {
    FanInfo f;
    char k[5];
    uint8_t m = 1;
    if (!isfinite(rpm) || !smc_read_fan(&f)) return false;
    rpm = fminf(fmaxf(rpm, f.min), f.max);
    for (int i = 0; i < f.count; i++) {
        if ((f.mode[i] != 1 && !write_key(fan_key(k, i, "Md"), "ui8 ", &m, 1)) ||
            !write_key(fan_key(k, i, "Tg"), "flt ", &rpm, 4)) {
            smc_set_auto();                    // never leave one fan manual and the other not
            return false;
        }
    }
    return true;
}
