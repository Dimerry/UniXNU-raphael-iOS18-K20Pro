/*
 * SweetAudio AudioServerPlugIn HAL driver for the raphael TFA9874 speaker.
 *
 * Presents a 48 kHz stereo Float32 output device (Thunderbolt transport so
 * the audio server's routing layer treats it as a driver device with its own
 * ports), plus output volume and mute controls, to audiomxd/VirtualAudio.
 * WriteMix buffers are converted to interleaved S16_LE and sent to
 * /dev/sweet_audio, where the SWEET kernel driver bit-bangs I2S into TFA9874.
 *
 * The property/control layout follows the UniXNU-sheng ShengAudioPlugIn.c
 * (BSD-2-Clause) workarounds for the iOS 18 audio server: answer every
 * property it asks for (including private accs/auto/cust/box#/clk#/taps), and
 * patch CoreAudio's 24 MHz host-clock constant to the board's 19.2 MHz timer.
 */
#include <CoreAudio/AudioServerPlugIn.h>
#include <CoreAudio/AudioHardwareBase.h>
#include <CoreAudio/CoreAudioTypes.h>
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach_time.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <time.h>
#if __has_feature(ptrauth_calls)
#include <ptrauth.h>
#endif

#ifndef kAudioDevicePropertyStreamConfiguration
#define kAudioDevicePropertyStreamConfiguration 'slay'
#endif
#ifndef kAudioDevicePropertyBufferFrameSize
#define kAudioDevicePropertyBufferFrameSize 'fsiz'
#endif
#ifndef kAudioDevicePropertyBufferFrameSizeRange
#define kAudioDevicePropertyBufferFrameSizeRange 'fsz#'
#endif
#ifndef kAudioDevicePropertyVolumeScalar
#define kAudioDevicePropertyVolumeScalar 'volm'
#endif
#ifndef kAudioDevicePropertyMute
#define kAudioDevicePropertyMute 'mute'
#endif
#ifndef kAudioDevicePropertyAllowsAutoRoute
#define kAudioDevicePropertyAllowsAutoRoute 'auto'
#endif

#define SWEET_IOCTL_SET_HOST_CLOCK 0x80085301u

enum { kPlugIn = 1, kDevice = 2, kOutStream = 3, kInStream = 4, kVolume = 5, kInVolume = 6, kMute = 7 };

#define SW_RATE          48000.0
#define SW_ZERO_PERIOD   24000u
#define SW_MAX_FRAMES    16384u
#define SWEET_FACTORY_UUID "7E57A0D1-4A55-4C0D-9E5D-535745455441"

/*
 * VirtualAudio DeviceFactory_Aspen selects the built-in speaker class
 * (Device_Speaker_Aspen, ports pspk/pmbi) by matching the HAL device UID
 * against "Speaker"; a Thunderbolt UID lands in Device_Thunderbolt_Aspen,
 * whose ptbo/ptbi ports are rejected by D22 routing.
 */
#define SW_DEVICE_UID    "Speaker"
#define SW_MODEL_UID     "SweetAudioSpeakerModel"

typedef struct SweetAudioDriver {
	AudioServerPlugInDriverInterface *interface;
	AudioServerPlugInHostRef host;
	volatile int refCount;
	int fd;
	uint32_t ioCount;
	bool started;
	uint64_t anchorHost;
	uint64_t seed;
	uint32_t bufferFrames;
	Float32 volume;
	bool muted;
	uint64_t mixCalls;
	uint64_t totalFrames;
	double hostTicksPerFrame;
	uint64_t wrCallsLogged;
} SweetAudioDriver;

static SweetAudioDriver gDriver;
static int gLogFd = -1;
static int16_t gMix16[SW_MAX_FRAMES * 2];
static uint64_t gDiagUnknown;

static void
sw_log(const char *fmt, ...)
{
	char buf[512];
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	int n = snprintf(buf, sizeof(buf), "[%ld.%03ld] ", (long)ts.tv_sec,
	    ts.tv_nsec / 1000000L);
	if (n < 0) return;
	va_list ap;
	va_start(ap, fmt);
	int m = vsnprintf(buf + n, sizeof(buf) - (size_t)n, fmt, ap);
	va_end(ap);
	if (m < 0) return;
	size_t len = (size_t)n + (size_t)m;
	if (len >= sizeof(buf)) len = sizeof(buf) - 1;
	buf[len++] = '\n';
	if (gLogFd < 0) {
		gLogFd = open("/private/var/tmp/sweet_audio_hal.log",
		    O_WRONLY | O_CREAT | O_APPEND, 0644);
	}
	if (gLogFd >= 0) {
		(void)write(gLogFd, buf, len);
	}
}

static uint64_t
sw_ticks_per_second(void)
{
	mach_timebase_info_data_t tb;
	mach_timebase_info(&tb);
	return (uint64_t)((1000000000.0 * (double)tb.denom) / (double)tb.numer);
}

static AudioStreamBasicDescription
sw_format(UInt32 channels)
{
	AudioStreamBasicDescription f;
	memset(&f, 0, sizeof(f));
	f.mSampleRate = SW_RATE;
	f.mFormatID = kAudioFormatLinearPCM;
	f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
	f.mBytesPerPacket = 4 * channels;
	f.mFramesPerPacket = 1;
	f.mBytesPerFrame = 4 * channels;
	f.mChannelsPerFrame = channels;
	f.mBitsPerChannel = 32;
	return f;
}

static Float32
sw_to_db(Float32 scalar)
{
	if (scalar <= 0.0f) return -40.0f;
	Float32 db = 20.0f * log10f(scalar);
	if (db < -40.0f) db = -40.0f;
	if (db > 0.0f) db = 0.0f;
	return db;
}

static Float32
sw_to_scalar(Float32 db)
{
	if (db <= -40.0f) return 0.0f;
	if (db >= 0.0f) return 1.0f;
	Float32 s = powf(10.0f, db / 20.0f);
	return s < 0 ? 0 : s > 1 ? 1 : s;
}

/* CoreAudio's host clock frequency constant is 24 MHz for Apple SoCs; this
 * board's timer is 19.2 MHz.  The constant lives in the dyld shared cache on
 * a read-only code page, so find its address via AudioGetHostClockFrequency
 * and ask the kernel driver to rewrite the shared page (same approach as
 * ShengAudioPlugIn.c). */
static void
sw_patch_host_clock(void)
{
	void *sym = dlsym(RTLD_DEFAULT, "AudioGetHostClockFrequency");
	if (!sym) {
		sw_log("host clock: AudioGetHostClockFrequency not found");
		return;
	}
#if __has_feature(ptrauth_calls)
	const uintptr_t symbol = (uintptr_t)ptrauth_strip(sym, ptrauth_key_function_pointer);
#else
	const uintptr_t symbol = (uintptr_t)sym & (((uintptr_t)1 << 47) - 1);
#endif
	const uint32_t *code = (const uint32_t *)symbol;
	const uint32_t adrp = code[0], ldr = code[1];
	if ((adrp & 0x9f000000u) != 0x90000000u ||
	    (ldr & 0xffc00000u) != 0xfd400000u ||
	    ((ldr >> 5) & 31) != (adrp & 31)) {
		sw_log("host clock: unexpected AudioGetHostClockFrequency code %08x %08x",
		    adrp, ldr);
		return;
	}
	int64_t page = (int64_t)(((adrp >> 5) & 0x7ffffu) << 2 | ((adrp >> 29) & 3u));
	if (page & (1 << 20)) page -= 1 << 21;
	uint64_t address = ((uintptr_t)code & ~(uintptr_t)0xfff) +
	    (uint64_t)(page << 12) + ((ldr >> 10) & 0xfffu) * 8;
	Float64 before = ((Float64 (*)(void))sym)();
	if (gDriver.fd < 0) {
		gDriver.fd = open("/dev/sweet_audio", O_WRONLY);
	}
	int r = -1, e = 0;
	if (gDriver.fd >= 0) {
		errno = 0;
		r = ioctl(gDriver.fd, SWEET_IOCTL_SET_HOST_CLOCK, &address);
		if (r < 0) e = errno;
	} else {
		e = errno;
	}
	Float64 after = ((Float64 (*)(void))sym)();
	sw_log("host clock: addr=%#llx ioctl=%d errno=%d before=%.0f after=%.0f",
	    (unsigned long long)address, r, e, before, after);
}

/* ------------------------------------------------------------------ */
#pragma mark COM

static HRESULT
SW_QueryInterface(void *inDriver, REFIID inUUID, LPVOID *outInterface)
{
	CFUUIDRef requested = CFUUIDCreateFromUUIDBytes(NULL, inUUID);
	HRESULT r = E_NOINTERFACE;
	if (requested) {
		if (CFEqual(requested, kAudioServerPlugInDriverInterfaceUUID)) {
			*outInterface = inDriver;
			gDriver.refCount++;
			r = S_OK;
		}
		CFRelease(requested);
	}
	if (r != S_OK) {
		*outInterface = NULL;
		sw_log("QueryInterface: unsupported UUID");
	}
	return r;
}

static ULONG
SW_AddRef(void *inDriver)
{
	(void)inDriver;
	return (ULONG)++gDriver.refCount;
}

static ULONG
SW_Release(void *inDriver)
{
	(void)inDriver;
	int r = --gDriver.refCount;
	return (ULONG)(r > 0 ? r : 0);
}

static OSStatus
SW_Initialize(AudioServerPlugInDriverRef inDriver, AudioServerPlugInHostRef inHost)
{
	(void)inDriver;
	gDriver.host = inHost;
	gDriver.refCount = 1;
	gDriver.bufferFrames = 512;
	gDriver.volume = 1.0f;
	gDriver.muted = false;
	gDriver.started = false;
	gDriver.ioCount = 0;
	gDriver.seed = 1;
	gDriver.fd = open("/dev/sweet_audio", O_WRONLY);
	mach_timebase_info_data_t tb;
	mach_timebase_info(&tb);
	gDriver.hostTicksPerFrame = (1e9 / SW_RATE) * (double)tb.denom / (double)tb.numer;
	sw_log("Initialize pid=%d host=%p fd=%d tps=%llu ticks/frame=%.3f",
	    getpid(), inHost, gDriver.fd,
	    (unsigned long long)sw_ticks_per_second(), gDriver.hostTicksPerFrame);
	sw_patch_host_clock();
	return kAudioHardwareNoError;
}

static OSStatus
SW_CreateDevice(AudioServerPlugInDriverRef inDriver, CFDictionaryRef inDescription,
    const AudioServerPlugInClientInfo *inClientInfo, AudioObjectID *outDeviceObjectID)
{
	(void)inDriver; (void)inDescription; (void)inClientInfo; (void)outDeviceObjectID;
	return kAudioHardwareUnsupportedOperationError;
}

static OSStatus
SW_DestroyDevice(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID)
{
	(void)inDriver; (void)inDeviceObjectID;
	return kAudioHardwareUnsupportedOperationError;
}

static OSStatus
SW_AddDeviceClient(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    const AudioServerPlugInClientInfo *inClientInfo)
{
	(void)inDriver; (void)inDeviceObjectID;
	if (inClientInfo) {
		sw_log("AddDeviceClient id=%u pid=%d", inClientInfo->mClientID,
		    (int)inClientInfo->mProcessID);
	}
	return kAudioHardwareNoError;
}

static OSStatus
SW_RemoveDeviceClient(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    const AudioServerPlugInClientInfo *inClientInfo)
{
	(void)inDriver; (void)inDeviceObjectID;
	if (inClientInfo) {
		sw_log("RemoveDeviceClient id=%u pid=%d", inClientInfo->mClientID,
		    (int)inClientInfo->mProcessID);
	}
	return kAudioHardwareNoError;
}

static OSStatus
SW_PerformDeviceConfigurationChange(AudioServerPlugInDriverRef inDriver,
    AudioObjectID inDeviceObjectID, UInt64 inChangeAction, void *inChangeInfo)
{
	(void)inDriver; (void)inDeviceObjectID; (void)inChangeAction; (void)inChangeInfo;
	return kAudioHardwareNoError;
}

static OSStatus
SW_AbortDeviceConfigurationChange(AudioServerPlugInDriverRef inDriver,
    AudioObjectID inDeviceObjectID, UInt64 inChangeAction, void *inChangeInfo)
{
	(void)inDriver; (void)inDeviceObjectID; (void)inChangeAction; (void)inChangeInfo;
	return kAudioHardwareNoError;
}

/* ------------------------------------------------------------------ */
#pragma mark Properties

#define REPLY(type, value) do { \
	if (inDataSize < sizeof(type)) return kAudioHardwareBadPropertySizeError; \
	*(type *)outData = (value); *outDataSize = sizeof(type); return 0; \
} while (0)
#define REPLY_STR(text) REPLY(CFStringRef, CFSTR(text))

static UInt32
sw_object_list(AudioObjectID o, AudioObjectPropertyScope scope, AudioObjectID *list)
{
	UInt32 n = 0;
	if (o == kPlugIn) {
		list[n++] = kDevice;
	} else if (o == kDevice) {
		if (scope != kAudioObjectPropertyScopeInput) {
			list[n++] = kOutStream;
			list[n++] = kVolume;
			list[n++] = kMute;
		}
		if (scope != kAudioObjectPropertyScopeOutput) {
			list[n++] = kInStream;
			list[n++] = kInVolume;
		}
	}
	return n;
}

static OSStatus
sw_property_data(AudioObjectID o, const AudioObjectPropertyAddress *a,
    UInt32 qs, const void *q, UInt32 inDataSize, UInt32 *outDataSize, void *outData)
{
	(void)qs; (void)q;
	const AudioObjectPropertySelector s = a->mSelector;
	{
		static uint32_t logged;
		if (logged < 260) {
			logged++;
			sw_log("prop pid=%d obj=%u sel=%c%c%c%c scope=%c%c%c%c el=%u", getpid(),
			    o, (char)(s >> 24), (char)(s >> 16), (char)(s >> 8), (char)s,
			    (char)(a->mScope >> 24), (char)(a->mScope >> 16),
			    (char)(a->mScope >> 8), (char)a->mScope, a->mElement);
		}
	}

	/* Empty/list properties the audio server and routing layer probe. */
	if ((s == kAudioObjectPropertyCustomPropertyInfoList) ||
	    ((s == kAudioPlugInPropertyBoxList || s == kAudioPlugInPropertyClockDeviceList) && o == kPlugIn) ||
	    (s == 'taps' && (o == kOutStream || o == kInStream))) {
		*outDataSize = 0;
		return 0;
	}
	if (o == kPlugIn) {
		switch (s) {
		case kAudioObjectPropertyBaseClass: REPLY(AudioClassID, kAudioObjectClassID);
		case kAudioObjectPropertyClass: REPLY(AudioClassID, kAudioPlugInClassID);
		case kAudioObjectPropertyOwner: REPLY(AudioObjectID, kAudioObjectUnknown);
		case kAudioObjectPropertyManufacturer: REPLY_STR("SWEET");
		case kAudioObjectPropertyName: REPLY_STR("SweetAudio");
		case kAudioObjectPropertyModelName: REPLY_STR("SweetAudio");
		case kAudioPlugInPropertyBundleID: REPLY_STR("com.sweet.audio.SweetAudio");
		case kAudioPlugInPropertyResourceBundle: REPLY_STR("");
		case kAudioObjectPropertyOwnedObjects:
		case kAudioPlugInPropertyDeviceList: {
			if (inDataSize < sizeof(AudioObjectID)) {
				return kAudioHardwareBadPropertySizeError;
			}
			((AudioObjectID *)outData)[0] = kDevice;
			*outDataSize = sizeof(AudioObjectID);
			return 0;
		}
		case kAudioPlugInPropertyTranslateUIDToDevice: {
			CFStringRef uid = qs >= sizeof(CFStringRef) ? *(const CFStringRef *)q : NULL;
			REPLY(AudioObjectID, uid && CFStringCompare(uid, CFSTR(SW_DEVICE_UID), 0) == kCFCompareEqualTo ?
			    kDevice : kAudioObjectUnknown);
		}
		default: return kAudioHardwareUnknownPropertyError;
		}
	}
	if (o == kDevice) {
		switch (s) {
		case kAudioObjectPropertyBaseClass: REPLY(AudioClassID, kAudioObjectClassID);
		case kAudioObjectPropertyClass: REPLY(AudioClassID, kAudioDeviceClassID);
		case kAudioObjectPropertyOwner: REPLY(AudioObjectID, kPlugIn);
		case kAudioObjectPropertyName: REPLY_STR("Redmi K20 Pro Speaker");
		case kAudioObjectPropertyManufacturer: REPLY_STR("SWEET");
		case kAudioDevicePropertyDeviceUID: REPLY_STR(SW_DEVICE_UID);
		case kAudioDevicePropertyModelUID: REPLY_STR(SW_MODEL_UID);
		case kAudioObjectPropertyModelName: REPLY_STR("Redmi K20 Pro Speaker");
		case kAudioObjectPropertySerialNumber: REPLY_STR("0001");
		case kAudioObjectPropertyFirmwareVersion: REPLY_STR("1.0");
		case kAudioObjectPropertyIdentify: REPLY(UInt32, 0);
		case kAudioObjectPropertyElementName: REPLY_STR("");
		case 'accs': REPLY(UInt32, 0);
		case 'auto': REPLY(UInt32, 0);
		case kAudioObjectPropertyElementCategoryName: REPLY_STR("");
		case kAudioObjectPropertyElementNumberName: REPLY_STR("");
		case 'siso': REPLY(UInt32, 0);
		case 'drte': REPLY(UInt32, 0);
		case kAudioDevicePropertyConfigurationApplication: REPLY_STR("com.apple.Preferences");
		case kAudioDevicePropertyTransportType: REPLY(UInt32, kAudioDeviceTransportTypeThunderbolt);
		case kAudioDevicePropertyRelatedDevices: REPLY(AudioObjectID, kDevice);
		case kAudioDevicePropertyClockDomain: REPLY(UInt32, 0);
		case kAudioDevicePropertyDeviceIsAlive: REPLY(UInt32, 1);
		case kAudioDevicePropertyDeviceIsRunning: REPLY(UInt32, gDriver.ioCount > 0);
		case kAudioDevicePropertyDeviceCanBeDefaultDevice: REPLY(UInt32, 1);
		case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice: REPLY(UInt32, 1);
		case kAudioDevicePropertyLatency:
			REPLY(UInt32, a->mScope == kAudioObjectPropertyScopeInput ? 128 : 256);
		case kAudioDevicePropertySafetyOffset:
			REPLY(UInt32, a->mScope == kAudioObjectPropertyScopeInput ? 64 : 128);
		case kAudioDevicePropertyNominalSampleRate: REPLY(Float64, SW_RATE);
		case kAudioDevicePropertyAvailableNominalSampleRates:
			REPLY(AudioValueRange, ((AudioValueRange){SW_RATE, SW_RATE}));
		case kAudioDevicePropertyIsHidden: REPLY(UInt32, 0);
		case kAudioDevicePropertyZeroTimeStampPeriod: REPLY(UInt32, SW_ZERO_PERIOD);
		case kAudioDevicePropertyClockIsStable: REPLY(UInt32, 1);
		case kAudioDevicePropertyClockAlgorithm: REPLY(UInt32, kAudioDeviceClockAlgorithmRaw);
		case kAudioDevicePropertyBufferFrameSize: REPLY(UInt32, gDriver.bufferFrames);
		case kAudioDevicePropertyBufferFrameSizeRange:
			REPLY(AudioValueRange, ((AudioValueRange){64, 4096}));
		case kAudioDevicePropertyPreferredChannelsForStereo: {
			if (inDataSize < 2 * sizeof(UInt32)) return kAudioHardwareBadPropertySizeError;
			((UInt32 *)outData)[0] = 1;
			((UInt32 *)outData)[1] = a->mScope == kAudioObjectPropertyScopeInput ? 1 : 2;
			*outDataSize = 2 * sizeof(UInt32);
			return 0;
		}
		case kAudioDevicePropertyPreferredChannelLayout: {
			const UInt32 channels = a->mScope == kAudioObjectPropertyScopeInput ? 1 : 2;
			const UInt32 bytes = (UInt32)(offsetof(AudioChannelLayout, mChannelDescriptions) +
			    channels * sizeof(AudioChannelDescription));
			if (inDataSize < bytes) return kAudioHardwareBadPropertySizeError;
			AudioChannelLayout *l = outData;
			memset(l, 0, bytes);
			l->mChannelLayoutTag = kAudioChannelLayoutTag_UseChannelDescriptions;
			l->mNumberChannelDescriptions = channels;
			l->mChannelDescriptions[0].mChannelLabel = channels == 1 ?
			    kAudioChannelLabel_Mono : kAudioChannelLabel_Left;
			if (channels == 2) {
				l->mChannelDescriptions[1].mChannelLabel = kAudioChannelLabel_Right;
			}
			*outDataSize = bytes;
			return 0;
		}
		case kAudioObjectPropertyOwnedObjects:
		case kAudioDevicePropertyStreams:
		case kAudioObjectPropertyControlList: {
			AudioObjectID list[8];
			UInt32 n = sw_object_list(kDevice, a->mScope, list), out = 0;
			for (UInt32 i = 0; i < n; ++i) {
				const Boolean control = list[i] == kVolume || list[i] == kInVolume || list[i] == kMute;
				if (s == kAudioDevicePropertyStreams && control) continue;
				if (s == kAudioObjectPropertyControlList && !control) continue;
				if ((out + 1) * sizeof(AudioObjectID) > inDataSize) break;
				((AudioObjectID *)outData)[out++] = list[i];
			}
			*outDataSize = out * (UInt32)sizeof(AudioObjectID);
			return 0;
		}
		case kAudioDevicePropertyStreamConfiguration: {
			const UInt32 channels = a->mScope == kAudioObjectPropertyScopeInput ? 1 : 2;
			const UInt32 bytes = (UInt32)(offsetof(AudioBufferList, mBuffers) + sizeof(AudioBuffer));
			if (inDataSize < bytes) return kAudioHardwareBadPropertySizeError;
			AudioBufferList *abl = (AudioBufferList *)outData;
			memset(abl, 0, bytes);
			abl->mNumberBuffers = 1;
			abl->mBuffers[0].mNumberChannels = channels;
			abl->mBuffers[0].mDataByteSize = gDriver.bufferFrames * 4 * channels;
			abl->mBuffers[0].mData = NULL;
			*outDataSize = bytes;
			return 0;
		}
		case kAudioDevicePropertyVolumeScalar: REPLY(Float32, gDriver.muted ? 0.0f : gDriver.volume);
		case kAudioDevicePropertyMute: REPLY(UInt32, gDriver.muted ? 1 : 0);
		default: return kAudioHardwareUnknownPropertyError;
		}
	}
	if (o == kOutStream || o == kInStream) {
		const UInt32 channels = o == kOutStream ? 2 : 1;
		switch (s) {
		case kAudioObjectPropertyBaseClass: REPLY(AudioClassID, kAudioObjectClassID);
		case kAudioObjectPropertyClass: REPLY(AudioClassID, kAudioStreamClassID);
		case kAudioObjectPropertyOwner: REPLY(AudioObjectID, kDevice);
		case kAudioObjectPropertyName: if (o == kOutStream) REPLY_STR("Speaker"); REPLY_STR("Microphone");
		case kAudioObjectPropertyOwnedObjects:
		case kAudioObjectPropertyControlList: *outDataSize = 0; return 0;
		case kAudioStreamPropertyIsActive: REPLY(UInt32, 1);
		case kAudioStreamPropertyDirection: REPLY(UInt32, o == kInStream);
		case kAudioStreamPropertyTerminalType:
			REPLY(UInt32, o == kOutStream ? kAudioStreamTerminalTypeSpeaker : kAudioStreamTerminalTypeMicrophone);
		case kAudioStreamPropertyStartingChannel: REPLY(UInt32, 1);
		case kAudioStreamPropertyLatency: REPLY(UInt32, 0);
		case kAudioStreamPropertyVirtualFormat:
		case kAudioStreamPropertyPhysicalFormat: REPLY(AudioStreamBasicDescription, sw_format(channels));
		case kAudioStreamPropertyAvailableVirtualFormats:
		case kAudioStreamPropertyAvailablePhysicalFormats: {
			AudioStreamRangedDescription r = {sw_format(channels), {SW_RATE, SW_RATE}};
			REPLY(AudioStreamRangedDescription, r);
		}
		default: return kAudioHardwareUnknownPropertyError;
		}
	}
	if (o == kVolume) {
		switch (s) {
		case kAudioObjectPropertyBaseClass: REPLY(AudioClassID, kAudioLevelControlClassID);
		case kAudioObjectPropertyClass: REPLY(AudioClassID, kAudioVolumeControlClassID);
		case kAudioObjectPropertyOwner: REPLY(AudioObjectID, kDevice);
		case kAudioObjectPropertyOwnedObjects: *outDataSize = 0; return 0;
		case kAudioControlPropertyScope: REPLY(AudioObjectPropertyScope, kAudioObjectPropertyScopeOutput);
		case kAudioControlPropertyElement: REPLY(AudioObjectPropertyElement, kAudioObjectPropertyElementMain);
		case kAudioLevelControlPropertyScalarValue: REPLY(Float32, gDriver.volume);
		case kAudioLevelControlPropertyDecibelValue: REPLY(Float32, sw_to_db(gDriver.volume));
		case kAudioLevelControlPropertyDecibelRange:
			REPLY(AudioValueRange, ((AudioValueRange){-40.0, 0.0}));
		case kAudioLevelControlPropertyConvertScalarToDecibels:
			if (inDataSize < sizeof(Float32)) return kAudioHardwareBadPropertySizeError;
			*(Float32 *)outData = sw_to_db(*(Float32 *)outData);
			*outDataSize = sizeof(Float32);
			return 0;
		case kAudioLevelControlPropertyConvertDecibelsToScalar:
			if (inDataSize < sizeof(Float32)) return kAudioHardwareBadPropertySizeError;
			*(Float32 *)outData = sw_to_scalar(*(Float32 *)outData);
			*outDataSize = sizeof(Float32);
			return 0;
		default: return kAudioHardwareUnknownPropertyError;
		}
	}
	if (o == kInVolume) {
		switch (s) {
		case kAudioObjectPropertyBaseClass: REPLY(AudioClassID, kAudioLevelControlClassID);
		case kAudioObjectPropertyClass: REPLY(AudioClassID, kAudioVolumeControlClassID);
		case kAudioObjectPropertyOwner: REPLY(AudioObjectID, kDevice);
		case kAudioObjectPropertyOwnedObjects: *outDataSize = 0; return 0;
		case kAudioControlPropertyScope: REPLY(AudioObjectPropertyScope, kAudioObjectPropertyScopeInput);
		case kAudioControlPropertyElement: REPLY(AudioObjectPropertyElement, kAudioObjectPropertyElementMain);
		case kAudioLevelControlPropertyScalarValue: REPLY(Float32, 0.75f);
		case kAudioLevelControlPropertyDecibelValue: REPLY(Float32, 0.0f);
		case kAudioLevelControlPropertyDecibelRange:
			REPLY(AudioValueRange, ((AudioValueRange){-20.0, 20.0}));
		case kAudioLevelControlPropertyConvertScalarToDecibels:
			if (inDataSize < sizeof(Float32)) return kAudioHardwareBadPropertySizeError;
			*(Float32 *)outData = 0.0f; *outDataSize = sizeof(Float32); return 0;
		case kAudioLevelControlPropertyConvertDecibelsToScalar:
			if (inDataSize < sizeof(Float32)) return kAudioHardwareBadPropertySizeError;
			*(Float32 *)outData = 0.75f; *outDataSize = sizeof(Float32); return 0;
		default: return kAudioHardwareUnknownPropertyError;
		}
	}
	if (o == kMute) {
		switch (s) {
		case kAudioObjectPropertyBaseClass: REPLY(AudioClassID, kAudioBooleanControlClassID);
		case kAudioObjectPropertyClass: REPLY(AudioClassID, kAudioMuteControlClassID);
		case kAudioObjectPropertyOwner: REPLY(AudioObjectID, kDevice);
		case kAudioObjectPropertyOwnedObjects: *outDataSize = 0; return 0;
		case kAudioControlPropertyScope: REPLY(AudioObjectPropertyScope, kAudioObjectPropertyScopeOutput);
		case kAudioControlPropertyElement: REPLY(AudioObjectPropertyElement, kAudioObjectPropertyElementMain);
		case kAudioBooleanControlPropertyValue: REPLY(UInt32, gDriver.muted ? 1 : 0);
		default: return kAudioHardwareUnknownPropertyError;
		}
	}
	return kAudioHardwareBadObjectError;
}

static Boolean
SW_HasProperty(AudioServerPlugInDriverRef inDriver, AudioObjectID inObjectID,
    pid_t inClientProcessID, const AudioObjectPropertyAddress *inAddress)
{
	(void)inDriver; (void)inClientProcessID;
	if (!inAddress) return false;
	UInt8 scratch[1024];
	UInt32 size = 0;
	OSStatus r = sw_property_data(inObjectID, inAddress, 0, NULL, sizeof(scratch),
	    &size, scratch);
	if (r != 0) {
		UInt32 sel = inAddress->mSelector;
		sw_log("HasProp fail pid=%d obj=%u sel=%c%c%c%c r=%d", getpid(), inObjectID,
		    (char)(sel >> 24), (char)(sel >> 16), (char)(sel >> 8), (char)sel, (int)r);
	}
	return r == 0;
}

static OSStatus
SW_IsPropertySettable(AudioServerPlugInDriverRef inDriver, AudioObjectID inObjectID,
    pid_t inClientProcessID, const AudioObjectPropertyAddress *inAddress,
    Boolean *outIsSettable)
{
	(void)inDriver; (void)inClientProcessID;
	if (!inAddress || !outIsSettable) return kAudioHardwareBadObjectError;
	*outIsSettable = false;
	AudioObjectPropertySelector s = inAddress->mSelector;
	if (inObjectID == kDevice) {
		if (s == kAudioDevicePropertyNominalSampleRate ||
		    s == kAudioDevicePropertyBufferFrameSize ||
		    s == kAudioDevicePropertyVolumeScalar ||
		    s == kAudioDevicePropertyMute) {
			*outIsSettable = true;
		}
	} else if (inObjectID == kVolume) {
		if (s == kAudioLevelControlPropertyScalarValue ||
		    s == kAudioLevelControlPropertyDecibelValue) {
			*outIsSettable = true;
		}
	} else if (inObjectID == kInVolume) {
		if (s == kAudioLevelControlPropertyScalarValue ||
		    s == kAudioLevelControlPropertyDecibelValue) {
			*outIsSettable = true;
		}
	} else if (inObjectID == kMute) {
		if (s == kAudioBooleanControlPropertyValue) *outIsSettable = true;
	} else if (inObjectID == kOutStream || inObjectID == kInStream) {
		if (s == kAudioStreamPropertyVirtualFormat ||
		    s == kAudioStreamPropertyPhysicalFormat ||
		    s == kAudioStreamPropertyIsActive) {
			*outIsSettable = true;
		}
	}
	return SW_HasProperty(inDriver, inObjectID, 0, inAddress) ? 0 :
	    kAudioHardwareUnknownPropertyError;
}

static OSStatus
SW_GetPropertyDataSize(AudioServerPlugInDriverRef inDriver, AudioObjectID inObjectID,
    pid_t inClientProcessID, const AudioObjectPropertyAddress *inAddress,
    UInt32 inQualifierDataSize, const void *inQualifierData, UInt32 *outDataSize)
{
	(void)inDriver; (void)inClientProcessID;
	if (!inAddress || !outDataSize) return kAudioHardwareBadObjectError;
	UInt8 scratch[1024];
	UInt32 written = 0;
	OSStatus r = sw_property_data(inObjectID, inAddress, inQualifierDataSize,
	    inQualifierData, sizeof(scratch), &written, scratch);
	if (r == 0) *outDataSize = written;
	else {
		UInt32 sel = inAddress->mSelector;
		sw_log("GetSize fail pid=%d obj=%u sel=%c%c%c%c r=%d", getpid(), inObjectID,
		    (char)(sel >> 24), (char)(sel >> 16), (char)(sel >> 8), (char)sel, (int)r);
	}
	return r;
}

static OSStatus
SW_GetPropertyData(AudioServerPlugInDriverRef inDriver, AudioObjectID inObjectID,
    pid_t inClientProcessID, const AudioObjectPropertyAddress *inAddress,
    UInt32 inQualifierDataSize, const void *inQualifierData,
    UInt32 inDataSize, UInt32 *outDataSize, void *outData)
{
	(void)inDriver; (void)inClientProcessID;
	if (!inAddress || !outDataSize || !outData) return kAudioHardwareBadObjectError;
	OSStatus r = sw_property_data(inObjectID, inAddress, inQualifierDataSize,
	    inQualifierData, inDataSize, outDataSize, outData);
	if (r != 0) {
		UInt32 sel = inAddress->mSelector, sc = inAddress->mScope;
		sw_log("GetData fail pid=%d obj=%u sel=%c%c%c%c scope=%c%c%c%c r=%d", getpid(),
		    inObjectID, (char)(sel >> 24), (char)(sel >> 16), (char)(sel >> 8), (char)sel,
		    (char)(sc >> 24), (char)(sc >> 16), (char)(sc >> 8), (char)sc, (int)r);
	}
	if (r == kAudioHardwareUnknownPropertyError && gDiagUnknown < 16) {
		gDiagUnknown++;
		UInt32 sel = inAddress->mSelector, sc = inAddress->mScope;
		sw_log("unknown prop pid=%d obj=%u sel=%c%c%c%c scope=%c%c%c%c el=%u",
		    getpid(), inObjectID, (char)(sel >> 24), (char)(sel >> 16),
		    (char)(sel >> 8), (char)sel, (char)(sc >> 24), (char)(sc >> 16),
		    (char)(sc >> 8), (char)sc, inAddress->mElement);
	}
	return r;
}

static OSStatus
SW_SetPropertyData(AudioServerPlugInDriverRef inDriver, AudioObjectID inObjectID,
    pid_t inClientProcessID, const AudioObjectPropertyAddress *inAddress,
    UInt32 inQualifierDataSize, const void *inQualifierData,
    UInt32 inDataSize, const void *inData)
{
	(void)inDriver; (void)inClientProcessID; (void)inQualifierDataSize; (void)inQualifierData;
	if (!inAddress || !inData) return kAudioHardwareBadObjectError;
	AudioObjectPropertySelector s = inAddress->mSelector;
	if (inObjectID == kDevice) {
		if (s == kAudioDevicePropertyBufferFrameSize && inDataSize >= sizeof(UInt32)) {
			UInt32 v = *(const UInt32 *)inData;
			if (v < 64 || v > 4096) return kAudioHardwareIllegalOperationError;
			gDriver.bufferFrames = v;
			return 0;
		}
		if (s == kAudioDevicePropertyNominalSampleRate && inDataSize >= sizeof(Float64)) {
			return *(const Float64 *)inData == SW_RATE ? 0 : kAudioHardwareIllegalOperationError;
		}
		if (s == kAudioDevicePropertyVolumeScalar && inDataSize >= sizeof(Float32)) {
			Float32 v = *(const Float32 *)inData;
			gDriver.volume = v < 0 ? 0 : v > 1 ? 1 : v;
			return 0;
		}
		if (s == kAudioDevicePropertyMute && inDataSize >= sizeof(UInt32)) {
			gDriver.muted = *(const UInt32 *)inData != 0;
			return 0;
		}
	} else if (inObjectID == kVolume && inDataSize >= sizeof(Float32)) {
		Float32 v = *(const Float32 *)inData;
		if (s == kAudioLevelControlPropertyScalarValue) {
			gDriver.volume = v < 0 ? 0 : v > 1 ? 1 : v;
			return 0;
		}
		if (s == kAudioLevelControlPropertyDecibelValue) {
			gDriver.volume = sw_to_scalar(v);
			return 0;
		}
	} else if (inObjectID == kInVolume && inDataSize >= sizeof(Float32) &&
	    (s == kAudioLevelControlPropertyScalarValue || s == kAudioLevelControlPropertyDecibelValue)) {
		return 0;
	} else if (inObjectID == kMute && s == kAudioBooleanControlPropertyValue &&
	    inDataSize >= sizeof(UInt32)) {
		gDriver.muted = *(const UInt32 *)inData != 0;
		return 0;
	} else if (inObjectID == kOutStream || inObjectID == kInStream) {
		const UInt32 channels = inObjectID == kOutStream ? 2 : 1;
		if ((s == kAudioStreamPropertyVirtualFormat || s == kAudioStreamPropertyPhysicalFormat) &&
		    inDataSize >= sizeof(AudioStreamBasicDescription)) {
			const AudioStreamBasicDescription *f = inData;
			if (f->mSampleRate == SW_RATE && f->mFormatID == kAudioFormatLinearPCM &&
			    f->mChannelsPerFrame == channels) return 0;
			return kAudioDeviceUnsupportedFormatError;
		}
		if (s == kAudioStreamPropertyIsActive && inDataSize >= sizeof(UInt32)) {
			return 0;
		}
	}
	return kAudioHardwareUnsupportedOperationError;
}

/* ------------------------------------------------------------------ */
#pragma mark IO

static OSStatus
SW_StartIO(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    UInt32 inClientID)
{
	(void)inDriver;
	if (inDeviceObjectID != kDevice) return kAudioHardwareBadObjectError;
	if (gDriver.ioCount++ == 0) {
		if (gDriver.fd < 0) gDriver.fd = open("/dev/sweet_audio", O_WRONLY);
		gDriver.anchorHost = mach_absolute_time();
		gDriver.seed++;
		gDriver.started = true;
		gDriver.mixCalls = 0;
		gDriver.totalFrames = 0;
		sw_patch_host_clock();
		sw_log("StartIO client=%u fd=%d anchor=%llu seed=%llu", inClientID,
		    gDriver.fd, (unsigned long long)gDriver.anchorHost,
		    (unsigned long long)gDriver.seed);
	}
	return kAudioHardwareNoError;
}

static OSStatus
SW_StopIO(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    UInt32 inClientID)
{
	(void)inDriver;
	if (inDeviceObjectID != kDevice) return kAudioHardwareBadObjectError;
	if (gDriver.ioCount > 0) gDriver.ioCount--;
	if (gDriver.ioCount == 0) {
		gDriver.started = false;
		sw_log("StopIO client=%u mixes=%llu frames=%llu", inClientID,
		    (unsigned long long)gDriver.mixCalls,
		    (unsigned long long)gDriver.totalFrames);
	}
	return kAudioHardwareNoError;
}

static OSStatus
SW_GetZeroTimeStamp(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    UInt32 inClientID, Float64 *outSampleTime, UInt64 *outHostTime, UInt64 *outSeed)
{
	(void)inDriver; (void)inDeviceObjectID; (void)inClientID;
	if (!outSampleTime || !outHostTime || !outSeed) return kAudioHardwareBadObjectError;
	uint64_t now = mach_absolute_time();
	uint64_t origin = gDriver.anchorHost;
	double tpf = gDriver.hostTicksPerFrame;
	if (tpf <= 0) tpf = 400.0;
	double elapsed = now > origin ? (double)(now - origin) : 0.0;
	double totalFrames = elapsed / tpf;
	uint64_t zs = (uint64_t)(totalFrames / SW_ZERO_PERIOD) * SW_ZERO_PERIOD;
	uint64_t zh = origin + (uint64_t)((double)zs * tpf);
	*outSampleTime = (Float64)zs;
	*outHostTime = zh;
	*outSeed = gDriver.seed;
	return kAudioHardwareNoError;
}

static OSStatus
SW_WillDoIOOperation(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    UInt32 inClientID, UInt32 inOperationID, Boolean *outWillDo, Boolean *outWillDoInPlace)
{
	(void)inDriver; (void)inDeviceObjectID; (void)inClientID;
	if (!outWillDo || !outWillDoInPlace) return kAudioHardwareBadObjectError;
	if (inOperationID == kAudioServerPlugInIOOperationWriteMix ||
	    inOperationID == kAudioServerPlugInIOOperationReadInput) {
		*outWillDo = true;
		*outWillDoInPlace = true;
	} else {
		*outWillDo = false;
		*outWillDoInPlace = false;
	}
	return kAudioHardwareNoError;
}

static OSStatus
SW_BeginIOOperation(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    UInt32 inClientID, UInt32 inOperationID, UInt32 inIOBufferFrameSize,
    const AudioServerPlugInIOCycleInfo *inIOCycleInfo)
{
	(void)inDriver; (void)inDeviceObjectID; (void)inClientID; (void)inOperationID;
	(void)inIOBufferFrameSize; (void)inIOCycleInfo;
	return kAudioHardwareNoError;
}

static OSStatus
SW_DoIOOperation(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    AudioObjectID inStreamObjectID, UInt32 inClientID, UInt32 inOperationID,
    UInt32 inIOBufferFrameSize, const AudioServerPlugInIOCycleInfo *inIOCycleInfo,
    void *ioMainBuffer, void *ioSecondaryBuffer)
{
	(void)inDriver; (void)inClientID; (void)inIOCycleInfo; (void)ioSecondaryBuffer;
	if (inOperationID == kAudioServerPlugInIOOperationReadInput) {
		if (inDeviceObjectID != kDevice || inStreamObjectID != kInStream || !ioMainBuffer)
			return kAudioHardwareBadObjectError;
		uint32_t frames = inIOBufferFrameSize;
		if (frames > SW_MAX_FRAMES) frames = SW_MAX_FRAMES;
		memset(ioMainBuffer, 0, (size_t)frames * 4);
		return kAudioHardwareNoError;
	}
	if (inOperationID != kAudioServerPlugInIOOperationWriteMix) return kAudioHardwareNoError;
	if (inDeviceObjectID != kDevice || inStreamObjectID != kOutStream || !ioMainBuffer)
		return kAudioHardwareBadObjectError;
	uint32_t frames = inIOBufferFrameSize;
	if (frames > SW_MAX_FRAMES) frames = SW_MAX_FRAMES;
	uint32_t nsamp = frames * 2;
	const float *src = (const float *)ioMainBuffer;
	float vol = gDriver.muted ? 0.0f : gDriver.volume;
	for (uint32_t i = 0; i < nsamp; ++i) {
		float v = src[i] * vol;
		if (v > 1.0f) v = 1.0f;
		if (v < -1.0f) v = -1.0f;
		gMix16[i] = (int16_t)(v * 32767.0f);
	}
	ssize_t w = -1;
	if (gDriver.fd < 0) gDriver.fd = open("/dev/sweet_audio", O_WRONLY);
	if (gDriver.fd >= 0) {
		w = write(gDriver.fd, gMix16, (size_t)nsamp * sizeof(int16_t));
	}
	gDriver.mixCalls++;
	gDriver.totalFrames += frames;
	if (gDriver.wrCallsLogged < 6 || (gDriver.wrCallsLogged % 500) == 0) {
		sw_log("WriteMix #%llu frames=%u f0=%g f1=%g f2=%g f3=%g write=%zd",
		    (unsigned long long)gDriver.wrCallsLogged, frames,
		    src[0], nsamp > 1 ? src[1] : 0.0f,
		    nsamp > 2 ? src[2] : 0.0f, nsamp > 3 ? src[3] : 0.0f, w);
	}
	gDriver.wrCallsLogged++;
	return kAudioHardwareNoError;
}

static OSStatus
SW_EndIOOperation(AudioServerPlugInDriverRef inDriver, AudioObjectID inDeviceObjectID,
    UInt32 inClientID, UInt32 inOperationID, UInt32 inIOBufferFrameSize,
    const AudioServerPlugInIOCycleInfo *inIOCycleInfo)
{
	(void)inDriver; (void)inDeviceObjectID; (void)inClientID; (void)inOperationID;
	(void)inIOBufferFrameSize; (void)inIOCycleInfo;
	return kAudioHardwareNoError;
}

static AudioServerPlugInDriverInterface gInterface = {
	NULL,
	SW_QueryInterface,
	SW_AddRef,
	SW_Release,
	SW_Initialize,
	SW_CreateDevice,
	SW_DestroyDevice,
	SW_AddDeviceClient,
	SW_RemoveDeviceClient,
	SW_PerformDeviceConfigurationChange,
	SW_AbortDeviceConfigurationChange,
	SW_HasProperty,
	SW_IsPropertySettable,
	SW_GetPropertyDataSize,
	SW_GetPropertyData,
	SW_SetPropertyData,
	SW_StartIO,
	SW_StopIO,
	SW_GetZeroTimeStamp,
	SW_WillDoIOOperation,
	SW_BeginIOOperation,
	SW_DoIOOperation,
	SW_EndIOOperation,
};

void *
SweetAudioFactory(CFAllocatorRef inAllocator, CFUUIDRef inRequestedTypeUUID)
{
	(void)inAllocator;
	if (inRequestedTypeUUID &&
	    !CFEqual(inRequestedTypeUUID, kAudioServerPlugInTypeUUID)) {
		CFUUIDRef f = CFUUIDCreateFromString(NULL, CFSTR(SWEET_FACTORY_UUID));
		if (!f || !CFEqual(inRequestedTypeUUID, f)) {
			if (f) CFRelease(f);
			return NULL;
		}
		CFRelease(f);
	}
	gDriver.interface = &gInterface;
	gDriver.refCount = 1;
	sw_log("SweetAudioFactory pid=%d -> %p", getpid(), &gDriver);
	return &gDriver;
}
