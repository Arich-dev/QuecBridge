#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <termios.h>
#include <unistd.h>

static int usb, master;
static void fail(const char *reason);

#ifdef SIM_ONLY
// Only forward complete commands for SIM and status queries in offline tests.
static int permitted(const char *line) {
    static const char *commands[] = {
        "AT", "ATI", "ATE0", "ATE0Q0V1", "AT+CMEE=1", "AT+CFUN?",
        "AT+CFUN=4", "AT+CPIN?", "AT+CIMI", "AT+QCCID", "AT+CCID",
        "AT+QINISTAT", "AT+QSIMSTAT?", "AT+QSIMCFG=\"ATR\"",
        "AT+QSIMCFG=\"app_type\"", "AT+QSIMCFG=\"slot_status\",1",
        "AT+QPINC?", "AT+CGSN", "AT+CGMR", "AT+CSUB;+CVERSION",
        "AT+QCFG=\"ims\"", "AT+QCFG=\"speed\"", "AT+CSQ", "AT+COPS?",
        "AT+CREG?", "AT+CGREG?", "AT+CEREG?", "AT+CGATT?", "AT+CLCC",
        "AT+QSPN", "AT+CPMS?", "AT+CMGF?", "AT+CNMI?", NULL
    };
    for (int i = 0; commands[i]; i++)
        if (!strcasecmp(line, commands[i])) return 1;
    if (!strncmp(line, "AT+CRSM=", 8)) {
        const char *args = line + 8;
        if (strspn(args, "0123456789ABCDEFabcdef, \"") != strlen(args)) return 0;
        return !strncmp(args, "176,", 4) || !strncmp(args, "178,", 4) ||
               !strncmp(args, "192,", 4);
    }
    return 0;
}

static ssize_t read_command(char *buffer, size_t size) {
    size_t length = 0;
    for (;;) {
        char byte;
        if (read(master, &byte, 1) != 1) fail("PTY read");
        if (byte == '\r' || byte == '\n') {
            if (!length) continue;
            buffer[length] = 0;
            if (permitted(buffer)) {
                buffer[length] = '\r';
                return length + 1;
            }
            if (write(master, "\r\nERROR\r\n", 9) != 9) fail("PTY error reply");
            length = 0;
        } else {
            if (!byte || length >= size - 1) _exit(2);
            buffer[length++] = byte;
        }
    }
}
#endif

static void fail(const char *reason) {
    perror(reason);
    _exit(1);
}

static void *receive(void *unused) {
    char buffer[4096];
    struct usbdevfs_bulktransfer in = {0x86, sizeof(buffer), 0, buffer};
    for (;;) {
        int count = ioctl(usb, USBDEVFS_BULK, &in);
        if (count < 0) fail("USB read");
        for (int offset = 0; offset < count;) {
            ssize_t sent = write(master, buffer + offset, count - offset);
            if (sent <= 0) fail("PTY write");
            offset += sent;
        }
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (getenv("QB_SUPERVISED") && prctl(PR_SET_PDEATHSIG, 9)) fail("supervisor");
    if (argc != 2) return 2;
    usb = open(argv[1], O_RDWR);
    if (usb < 0) fail("USB open");
    unsigned char descriptor[18];
    if (read(usb, descriptor, sizeof(descriptor)) != sizeof(descriptor) ||
        memcmp(descriptor + 8, "\x7c\x2c\x05\x60", 4)) {
        fputs("Expected 2c7c:6005\n", stderr);
        return 1;
    }
    unsigned int interface = 3;
    if (ioctl(usb, USBDEVFS_CLAIMINTERFACE, &interface)) fail("USB claim");
    master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0 || grantpt(master) || unlockpt(master)) fail("PTY setup");
    char *name = ptsname(master);
    if (!name) fail("ptsname");
    // Keep the slave open between clients so the master stays readable.
    int slave = open(name, O_RDWR | O_NOCTTY);
    struct termios settings;
    if (slave < 0 || tcgetattr(slave, &settings)) fail("PTY open");
    cfmakeraw(&settings);
    if (tcsetattr(slave, TCSANOW, &settings)) fail("PTY raw mode");
    pthread_t reader;
    int error = pthread_create(&reader, NULL, receive, NULL);
    if (error) {
        errno = error;
        fail("reader");
    }
    printf("%s\n", name);
    fflush(stdout);
    for (;;) {
        char buffer[4096];
#ifdef SIM_ONLY
        ssize_t count = read_command(buffer, sizeof(buffer));
#else
        ssize_t count = read(master, buffer, sizeof(buffer));
#endif
        if (count <= 0) fail("PTY read");
        struct usbdevfs_bulktransfer out = {0x0f, count, 2000, buffer};
        int sent = ioctl(usb, USBDEVFS_BULK, &out);
        if (sent < 0) fail("USB write");
        if (sent != count) {
            fputs("Short USB write\n", stderr);
            return 1;
        }
    }
}
