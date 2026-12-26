#include <AudioToolbox/AudioServices.h>
#include <unistd.h>
#include <stdio.h>
int main(int argc, char **argv) {
    SystemSoundID sid = argc > 1 ? (SystemSoundID)atoi(argv[1]) : 1007;
    AudioServicesPlaySystemSound(sid);
    sleep(2);
    printf("played %u\n", (unsigned)sid);
    return 0;
}
