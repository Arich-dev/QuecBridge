// Pixel 8a test bridge. Audio stays in memory, 20 ms per transfer.
#include <stdint.h>
extern int dprintf(int, const char *, ...);
extern char *getenv(const char *);
extern int atoi(const char *);
extern unsigned alarm(unsigned);
extern int prctl(int, ...);
extern void _exit(int) __attribute__((noreturn));
typedef long pthread_t;
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);

typedef struct Stream Stream;
typedef struct Builder Builder;
extern int AAudio_createStreamBuilder(Builder **);
extern int AAudioStreamBuilder_delete(Builder *);
extern void AAudioStreamBuilder_setDeviceId(Builder *, int);
extern void AAudioStreamBuilder_setDirection(Builder *, int);
extern void AAudioStreamBuilder_setFormat(Builder *, int);
extern void AAudioStreamBuilder_setChannelCount(Builder *, int);
extern void AAudioStreamBuilder_setSampleRate(Builder *, int);
extern void AAudioStreamBuilder_setInputPreset(Builder *, int);
extern void AAudioStreamBuilder_setUsage(Builder *, int);
extern int AAudioStreamBuilder_openStream(Builder *, Stream **);
extern int AAudioStream_requestStart(Stream *);
extern int AAudioStream_getDeviceId(Stream *);
extern int AAudioStream_read(Stream *, void *, int, int64_t);
extern int AAudioStream_write(Stream *, const void *, int, int64_t);
extern const char *AAudio_convertResultToText(int);

typedef struct Pcm Pcm;
struct Config {
    unsigned channels, rate, period_size, periods, format;
    unsigned thresholds[16];
};
extern Pcm *pcm_open(unsigned, unsigned, unsigned, struct Config *);
extern int pcm_is_ready(Pcm *);
extern const char *pcm_get_error(Pcm *);
extern int pcm_read(Pcm *, void *, unsigned);
extern int pcm_write(Pcm *, const void *, unsigned);

static Pcm *capture, *playback;
static Stream *mic, *earpiece;
static int card, output_id, mic_id;
enum { FRAMES = 160, TIMEOUT_NS = 500000000 };

static void check(int result, const char *step) {
    if (result >= 0) return;
    dprintf(2, "%s: %s\n", step, AAudio_convertResultToText(result));
    _exit(1);
}

static Pcm *usb(unsigned flags) {
    struct Config config = {1, 8000, FRAMES, 4, 0, {0}};
    Pcm *p = pcm_open(card, 0, flags, &config);
    if (!p || !pcm_is_ready(p)) {
        dprintf(2, "USB %x: %s\n", flags, p ? pcm_get_error(p) : "open failed");
        _exit(2);
    }
    return p;
}

static Stream *phone(int input, int device) {
    Builder *b;
    Stream *stream;
    check(AAudio_createStreamBuilder(&b), "builder");
    AAudioStreamBuilder_setDeviceId(b, device);
    AAudioStreamBuilder_setDirection(b, input);
    AAudioStreamBuilder_setFormat(b, 1); // signed 16-bit
    AAudioStreamBuilder_setSampleRate(b, 8000);
    AAudioStreamBuilder_setChannelCount(b, 1);
    if (input) AAudioStreamBuilder_setInputPreset(b, 7); // VOICE_COMMUNICATION
    else AAudioStreamBuilder_setUsage(b, 2); // VOICE_COMMUNICATION
    check(AAudioStreamBuilder_openStream(b, &stream), input ? "microphone" : "earpiece");
    AAudioStreamBuilder_delete(b);
    return stream;
}

static void *downlink(void *unused) {
    int16_t data[FRAMES];
    for (int frame = 0;; ++frame) {
        if (pcm_read(capture, data, sizeof(data))) _exit(3);
        if (AAudioStream_getDeviceId(earpiece) != output_id) _exit(4);
        int sent = AAudioStream_write(earpiece, data, FRAMES, TIMEOUT_NS);
        if (sent != FRAMES) _exit(5);
        if (frame == 50) dprintf(2, "Downlink active\n");
    }
}

void _start(void) {
    if (prctl(1, 9, 0, 0, 0)) _exit(9); // stop if the call watcher exits
    if (!getenv("QB_CARD")) alarm(900);
    card = getenv("QB_CARD") ? atoi(getenv("QB_CARD")) : 1;
    output_id = getenv("QB_OUT") ? atoi(getenv("QB_OUT")) : 2;
    mic_id = getenv("QB_MIC") ? atoi(getenv("QB_MIC")) : 21;
    if (card <= 0 || output_id <= 0 || mic_id <= 0) _exit(10);
    capture = usb(0x10000000); // PCM_IN
    playback = usb(0);
    dprintf(2, "USB duplex open\n");
    earpiece = phone(0, output_id);
    mic = phone(1, mic_id);
    dprintf(2, "Phone streams open\n");
    if (!getenv("QB_CALL")) _exit(0);
    check(AAudioStream_requestStart(earpiece), "start earpiece");
    check(AAudioStream_requestStart(mic), "start mic");
    pthread_t reader;
    if (pthread_create(&reader, 0, downlink, 0)) _exit(6);
    int16_t data[FRAMES];
    for (int frame = 0;; ++frame) {
        int n = AAudioStream_read(mic, data, FRAMES, TIMEOUT_NS);
        if (n != FRAMES || AAudioStream_getDeviceId(mic) != mic_id) _exit(7);
        if (pcm_write(playback, data, sizeof(data))) _exit(8);
        if (frame == 50) dprintf(2, "Uplink active\n");
    }
}
