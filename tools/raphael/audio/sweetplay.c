#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/time.h>

#define RATE 48000
int main(int argc, char **argv) {
    int ms = argc > 1 ? atoi(argv[1]) : 1000;
    int freq = argc > 2 ? atoi(argv[2]) : 1000;
    int amp = argc > 3 ? atoi(argv[3]) : 6000;
    int fd = open("/dev/sweet_audio", O_WRONLY);
    if (fd < 0) { perror("open /dev/sweet_audio"); return 1; }
    long total = (long)RATE * ms / 1000;
    int16_t buf[512 * 2];
    long done = 0;
    struct timeval t0;
    gettimeofday(&t0, NULL);
    while (done < total) {
        int n = (int)(total - done);
        if (n > 512) n = 512;
        for (int i = 0; i < n; i++) {
            double ph = 2.0 * M_PI * freq * (done + i) / RATE;
            int16_t s = (int16_t)(amp * sin(ph));
            buf[2 * i] = s;
            buf[2 * i + 1] = s;
        }
        ssize_t w = write(fd, buf, (size_t)n * 4);
        if (w < 0) { perror("write"); break; }
        done += n;
        struct timeval now;
        gettimeofday(&now, NULL);
        double want = (double)done / RATE;
        double el = (now.tv_sec - t0.tv_sec) + (now.tv_usec - t0.tv_usec) / 1e6;
        if (el < want) usleep((useconds_t)((want - el) * 1e6));
    }
    close(fd);
    printf("sweetplay: wrote %ld frames (freq=%d amp=%d)\n", done, freq, amp);
    return 0;
}
