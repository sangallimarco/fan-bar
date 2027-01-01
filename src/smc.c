#include "smc.h"
#include <IOKit/IOKitLib.h>
#include <math.h>
#include <string.h>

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

bool smc_read_fan(FanInfo *f) {
    uint8_t m;
    if (!smc_open()) return false;
    if (!read_float("F0Ac", &f->rpm) || !read_float("F0Mn", &f->min) || !read_float("F0Mx", &f->max) ||
        !read_float("F0Tg", &f->target) || !read_key("F0Md", "ui8 ", &m, 1)) return false;
    f->mode = m;
    return f->min >= 500 && f->max > f->min && f->max <= 10000;
}

static bool hottest(const char *const *keys, int n, float *out) {
    float best = 0, v;
    for (int i = 0; i < n; i++)
        if (read_float(keys[i], &v) && v > 10 && v < 130 && v > best) best = v;
    *out = best;
    return best > 0;
}

// The Tp?b / Tp?z keys read a fixed 7-15 C above these, so they are not used.
bool smc_read_temps(float *avg, float *hot) {
    static const char *const a[] = {"Tp2a", "Tp3a", "Tp4a", "Tp5a", "Tp7a", "Tp8a", "Tp9a"};
    static const char *const x[] = {"Tp2x", "Tp3x", "Tp4x", "Tp5x", "Tp7x", "Tp8x", "Tp9x"};
    return smc_open() && hottest(a, 7, avg) && hottest(x, 7, hot);
}

bool smc_set_auto(void) {
    uint8_t m = 0;
    return smc_open() && write_key("F0Md", "ui8 ", &m, 1);
}

bool smc_set_rpm(float rpm) {
    FanInfo f;
    uint8_t m = 1;
    if (!isfinite(rpm) || !smc_read_fan(&f)) return false;
    rpm = fminf(fmaxf(rpm, f.min), f.max);
    if (f.mode != 1 && !write_key("F0Md", "ui8 ", &m, 1)) return false;
    if (write_key("F0Tg", "flt ", &rpm, 4)) return true;
    smc_set_auto();
    return false;
}
