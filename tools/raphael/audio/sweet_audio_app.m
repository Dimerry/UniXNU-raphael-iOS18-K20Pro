#import <UIKit/UIKit.h>
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>

static void alog(NSString *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    FILE *f = fopen("/private/var/tmp/sweet_audio_app.log", "a");
    if (f) { fprintf(f, "%s\n", s.UTF8String); fclose(f); }
    NSLog(@"%@", s);
}
static void aqcb(void *ud, AudioQueueRef aq, AudioQueueBufferRef buf) { (void)ud; (void)aq; (void)buf; }

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (strong, nonatomic) UIWindow *window;
@property (strong, nonatomic) UILabel *label;
@property (nonatomic) AudioQueueRef aq;
@property (nonatomic) int plays;
@property (nonatomic) int fails;
@property (nonatomic) BOOL running;
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)opts {
    [UIApplication sharedApplication].idleTimerDisabled = YES;
    alog(@"app launched pid=%d", getpid());
    self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    UIViewController *vc = [UIViewController new];
    vc.view.backgroundColor = [UIColor colorWithRed:0.05 green:0.12 blue:0.08 alpha:1];
    UILabel *l = [[UILabel alloc] initWithFrame:CGRectMake(10, 120, 355, 420)];
    l.numberOfLines = 0; l.textColor = [UIColor whiteColor];
    l.font = [UIFont systemFontOfSize:16]; l.textAlignment = NSTextAlignmentLeft;
    self.label = l; [vc.view addSubview:l];
    self.window.rootViewController = vc;
    [self.window makeKeyAndVisible];
    [NSTimer scheduledTimerWithTimeInterval:1.5 target:self selector:@selector(tick) userInfo:nil repeats:YES];
    return YES;
}
- (void)tick {
    AVAudioSession *s = [AVAudioSession sharedInstance];
    NSError *err = nil;
    BOOL ok = [s setCategory:AVAudioSessionCategoryPlayback error:&err];
    if (!ok) alog(@"setCategory err=%@", err);
    err = nil; ok = [s setActive:YES error:&err];
    NSMutableString *outs = [NSMutableString string];
    for (AVAudioSessionPortDescription *p in s.currentRoute.outputs)
        [outs appendFormat:@"%@(%@) ", p.portName, p.portType];
    NSString *status = [NSString stringWithFormat:@"sr=%.0f outCh=%lu route=[%@] plays=%d fails=%d",
        s.sampleRate, (unsigned long)s.outputNumberOfChannels, outs, self.plays, self.fails];
    self.label.text = status;
    static int n;
    if ((n++ % 2) == 0) alog(@"%@ active=%d", status, ok);
    if (s.outputNumberOfChannels > 0 && !self.running) [self playTone];
}
- (void)playTone {
    if (self.aq) { AudioQueueStop(self.aq, true); AudioQueueDispose(self.aq, true); self.aq = NULL; }
    AudioStreamBasicDescription asbd; memset(&asbd, 0, sizeof(asbd));
    asbd.mSampleRate = 48000; asbd.mFormatID = kAudioFormatLinearPCM;
    asbd.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
    asbd.mBitsPerChannel = 16; asbd.mChannelsPerFrame = 2; asbd.mBytesPerFrame = 4;
    asbd.mFramesPerPacket = 1; asbd.mBytesPerPacket = 4;
    AudioQueueRef aq = NULL;
    OSStatus st = AudioQueueNewOutput(&asbd, aqcb, NULL, NULL, NULL, 0, &aq);
    alog(@"AudioQueueNewOutput st=%d", (int)st);
    if (st != 0) { self.fails++; return; }
    self.aq = aq;
    for (int b = 0; b < 4; b++) {
        AudioQueueBufferRef buf = NULL;
        st = AudioQueueAllocateBuffer(self.aq, 4800 * 4, &buf);
        if (st) break;
        int16_t *p = (int16_t *)buf->mAudioData;
        for (int i = 0; i < 4800; i++) {
            double t = (double)(b * 4800 + i) / 48000.0;
            int16_t v = (int16_t)(6000.0 * sin(2.0 * M_PI * 1000.0 * t));
            p[2*i] = v; p[2*i+1] = v;
        }
        buf->mAudioDataByteSize = 4800 * 4;
        AudioQueueEnqueueBuffer(self.aq, buf, 0, NULL);
    }
    st = AudioQueueStart(self.aq, NULL);
    alog(@"AudioQueueStart st=%d", (int)st);
    if (st == 0) { self.plays++; self.running = YES;
        [NSTimer scheduledTimerWithTimeInterval:0.8 target:self selector:@selector(doneTone) userInfo:nil repeats:NO];
    } else self.fails++;
}
- (void)doneTone { self.running = NO; }
@end
int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, @"AppDelegate"); }
}
