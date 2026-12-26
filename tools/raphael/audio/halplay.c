#include <CoreAudio/CoreAudioTypes.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <stdlib.h>

typedef uint32_t AudioDeviceID, AudioObjectID, AudioDeviceIOProcID;
typedef struct { uint32_t mSelector, mScope, mElement; } AOPA;
typedef OSStatus (*AudioDeviceIOProc)(AudioDeviceID, const AudioTimeStamp *, const AudioBufferList *, const AudioTimeStamp *, AudioBufferList *, const AudioTimeStamp *, void *);
extern OSStatus AudioObjectGetPropertyData(AudioObjectID, const AOPA*, uint32_t, const void*, uint32_t*, void*);
extern OSStatus AudioDeviceCreateIOProcID(AudioDeviceID, AudioDeviceIOProc, void*, AudioDeviceIOProcID*);
extern OSStatus AudioDeviceStart(AudioDeviceID, AudioDeviceIOProcID);
extern OSStatus AudioDeviceStop(AudioDeviceID, AudioDeviceIOProcID);
extern OSStatus AudioDeviceDestroyIOProcID(AudioDeviceID, AudioDeviceIOProcID);
#define FC(a,b,c,d) ((uint32_t)(a)<<24|(uint32_t)(b)<<16|(uint32_t)(c)<<8|(uint32_t)(d))
#define GLOB FC('g','l','o','b')
#define MAIN 0
static double phase = 0;
static OSStatus proc(AudioDeviceID dev, const AudioTimeStamp *now, const AudioBufferList *in,
    const AudioTimeStamp *inTime, AudioBufferList *out, const AudioTimeStamp *outTime, void *ud) {
    (void)dev; (void)now; (void)in; (void)inTime; (void)outTime; (void)ud;
    if (!out || out->mNumberBuffers < 1 || !out->mBuffers[0].mData) return 0;
    float *p = (float *)out->mBuffers[0].mData;
    uint32_t frames = out->mBuffers[0].mDataByteSize / 8;
    for (uint32_t i = 0; i < frames; i++) {
        float v = 0.18f * sinf((float)phase);
        phase += 2.0 * M_PI * 1000.0 / 48000.0;
        p[2*i] = v; p[2*i+1] = v;
    }
    return 0;
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    double secs = argc > 1 ? atof(argv[1]) : 1.5;
    AOPA da = {FC('d','O','u','t'), GLOB, MAIN};
    AudioDeviceID dev = 0; uint32_t sz = sizeof(dev);
    OSStatus st = AudioObjectGetPropertyData(1, &da, 0, NULL, &sz, &dev);
    printf("default out st=%d dev=%u\n", (int)st, (unsigned)dev);
    if (st || !dev) return 1;
    AudioDeviceIOProcID procid = 0;
    st = AudioDeviceCreateIOProcID(dev, proc, NULL, &procid);
    printf("CreateIOProcID st=%d proc=%u\n", (int)st, (unsigned)procid);
    if (st || !procid) return 1;
    st = AudioDeviceStart(dev, procid);
    printf("AudioDeviceStart st=%d\n", (int)st);
    if (st) return 1;
    usleep((useconds_t)(secs * 1e6));
    st = AudioDeviceStop(dev, procid);
    printf("AudioDeviceStop st=%d\n", (int)st);
    AudioDeviceDestroyIOProcID(dev, procid);
    return 0;
}
