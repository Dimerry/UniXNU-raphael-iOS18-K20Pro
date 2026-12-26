#include <AudioToolbox/AudioToolbox.h>
#include <AudioToolbox/AudioSession.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>

#define RATE 48000
#define FRAMES 4800
#define NBUF 10

static void
cb(void *ud, AudioQueueRef aq, AudioQueueBufferRef buf)
{
    (void)ud; (void)aq; (void)buf;
}

int main(int argc, char **argv) {
    int freq = argc > 1 ? atoi(argv[1]) : 1000;
    AudioSessionInitialize(NULL, NULL, NULL, NULL);
    UInt32 cat = kAudioSessionCategory_MediaPlayback;
    AudioSessionSetProperty(kAudioSessionProperty_AudioCategory, sizeof(cat), &cat);
    AudioSessionSetActive(true);

    AudioStreamBasicDescription asbd;
    memset(&asbd, 0, sizeof(asbd));
    asbd.mSampleRate = RATE;
    asbd.mFormatID = kAudioFormatLinearPCM;
    asbd.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
    asbd.mBitsPerChannel = 16;
    asbd.mChannelsPerFrame = 2;
    asbd.mBytesPerFrame = 4;
    asbd.mFramesPerPacket = 1;
    asbd.mBytesPerPacket = 4;

    AudioQueueRef aq = NULL;
    OSStatus st = AudioQueueNewOutput(&asbd, cb, NULL, NULL, NULL, 0, &aq);
    printf("AudioQueueNewOutput st=%d\n", (int)st);
    if (st != 0) return 1;
    for (int b = 0; b < NBUF; b++) {
        AudioQueueBufferRef buf = NULL;
        st = AudioQueueAllocateBuffer(aq, FRAMES * 4, &buf);
        if (st != 0) { printf("alloc st=%d\n", (int)st); return 1; }
        int16_t *p = (int16_t *)buf->mAudioData;
        for (int i = 0; i < FRAMES; i++) {
            double t = (double)(b * FRAMES + i) / RATE;
            int16_t s = (int16_t)(5000.0 * sin(2.0 * M_PI * freq * t));
            p[2 * i] = s; p[2 * i + 1] = s;
        }
        buf->mAudioDataByteSize = FRAMES * 4;
        st = AudioQueueEnqueueBuffer(aq, buf, 0, NULL);
        if (st != 0) { printf("enqueue st=%d\n", (int)st); return 1; }
    }
    st = AudioQueueStart(aq, NULL);
    printf("AudioQueueStart st=%d\n", (int)st);
    usleep(1300 * 1000);
    AudioQueueStop(aq, true);
    AudioQueueDispose(aq, true);
    AudioSessionSetActive(false);
    printf("done\n");
    return 0;
}
