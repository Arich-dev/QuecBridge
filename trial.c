// Standalone trials are timed. Module sessions are owned by the supervisor.
extern int prctl(int, ...);
extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);
extern char *dlerror(void);
extern int dprintf(int, const char *, ...);
extern char *getenv(const char *);
extern void exit(int) __attribute__((noreturn));
extern unsigned alarm(unsigned);
extern unsigned sleep(unsigned);
extern int pause(void);
extern int strcmp(const char *, const char *);
static int (*read_property)(const char *, char *, const char *);

// V4.7 adds ".0" for Android 9..16, then assumes a dot exists.
int property_get(const char *key, char *value, const char *fallback) {
    int length = read_property(key, value, fallback);
    if (length == 2 && !strcmp(key, "ro.build.version.release") && !strcmp(value, "17")) {
        value[2] = '.';
        value[3] = '0';
        value[4] = 0;
        return 4;
    }
    return length;
}

// V4.7 calls the legacy Android DHCP API on its data worker.
extern void *popen(const char *, const char *);
extern char *fgets(char *, int, void *);
extern int pclose(void *);
extern int sscanf(const char *, const char *, ...);
extern int inet_pton(int, const char *, void *);
static unsigned ip, gw, bits, dns1, dns2, server, lease;
static int bound;
int do_dhcp(const char *interface) {
    bound = 0;
    if (!interface || strcmp(interface,"rmnet_usb0")) return -1;
    void *p = popen("unset LD_LIBRARY_PATH; exec /system/bin/timeout 12 /data/adb/ksu/bin/busybox udhcpc -i rmnet_usb0 -f -q -n -t 4 -T 2 -s /data/adb/modules/quecbridge/lease.sh", "r");
    if (!p) return -1;
    char line[256], a[16], b[16], c[16], d[16], e[16];
    int ok = 0;
    while (fgets(line,sizeof line,p)) {
        if (sscanf(line,"QB %15s %15s %u %15s %15s %15s %u",a,b,&bits,c,d,e,&lease)!=7) continue;
        ok = bits && bits<=32 && inet_pton(2,a,&ip)==1 && ip && inet_pton(2,b,&gw)==1 &&
             inet_pton(2,c,&dns1)==1 && inet_pton(2,d,&dns2)==1 && inet_pton(2,e,&server)==1;
    }
    bound = pclose(p)==0 && ok;
    dprintf(2,"ECM DHCP bound=%d\n",bound);
    return bound ? 0 : -1;
}
int get_dhcp_info(unsigned *a,unsigned *b,unsigned *n,unsigned *c,unsigned *d,unsigned *e,unsigned *t) {
    if (!bound) return -1;
    if (a) *a=ip;
    if (b) *b=gw;
    if (n) *n=bits;
    if (c) *c=dns1;
    if (d) *d=dns2;
    if (e) *e=server;
    if (t) *t=lease;
    return 0;
}

static void *required(void *handle, const char *symbol) {
    void *address = handle ? dlsym(handle, symbol) : 0;
    if (!address) {
        dprintf(2, "%s: %s\n", symbol, dlerror());
        exit(1);
    }
    return address;
}

static void *env[4];
typedef void (*Request)(int, void *, unsigned long, void *);
typedef void (*Complete)(void *, int, void *, unsigned long);
// Android RIL v12, single SIM. Keep the original table owned by Quectel.
struct RadioFunctions {
    int version;
    Request request;
    void *state, *supports, *cancel, *version_string;
};
static struct RadioFunctions checked;
static Request vendor_request;

static void on_request(int code, void *data, unsigned long length, void *token) {
    // Android can clear initial attach APN. V4.7 dereferences data unconditionally.
    // This AIDL3 build uses its own command table (0x43 in setInitialAttachApn).
    if (code == 0x43 && !data) {
        dprintf(2, "Empty initial attach APN declined\n");
        ((Complete)env[0])(token, 6, 0, 0); // RIL_E_REQUEST_NOT_SUPPORTED
        return;
    }
    vendor_request(code, data, length, token);
}
static char *args[] = {"rild", "-d", 0, "-B", "115200", "-C", "0", 0};

void _start(void) {
    const char *session = getenv("QB_SESSION");
    int supervised = session && !strcmp(session, "module");
    if (supervised) {
        if (prctl(1, 9, 0, 0, 0)) exit(4);
    } else {
        alarm(session && !strcmp(session, "interactive") ? 930 : 60);
    }
    args[2] = getenv("QB_PORT");
    if (!args[2]) exit(2);
    read_property = required(dlopen("libcutils.so", 2), "property_get");
    void (*start_pool)(void) = required(dlopen("libbinder_ndk.so", 2),
                                        "ABinderProcess_startThreadPool");
    start_pool();
    void *ril = dlopen("./libril.so", 2);
    void (*start)(void) = required(ril, "RIL_startEventLoop");
    void (*register_radio)(const void *) = required(ril, "RIL_register");
    env[0] = required(ril, "RIL_onRequestComplete");
    env[1] = required(ril, "RIL_onUnsolicitedResponse");
    env[2] = required(ril, "RIL_requestTimedCallback");
    env[3] = required(ril, "RIL_onRequestAck");
    void *vendor = dlopen("./libreference-ril.so", 2);
    const void *(*init)(void *, int, char **) = required(vendor, "RIL_Init");
    dprintf(2, "Starting RIL on %s\n", args[2]);
    start();
    const void *callbacks = init(env, 7, args);
    if (!callbacks) exit(3);
    // Let the modem worker finish detecting the module before Telephony sends APN requests.
    if (supervised || (session && !strcmp(session, "interactive"))) sleep(6);
    dprintf(2, "Registering services\n");
    if (supervised) {
        checked = *(const struct RadioFunctions *)callbacks;
        if (checked.version != 12 || !checked.request) exit(5);
        vendor_request = checked.request;
        checked.request = on_request;
        register_radio(&checked);
    } else {
        register_radio(callbacks);
    }
    for (;;) pause();
}
