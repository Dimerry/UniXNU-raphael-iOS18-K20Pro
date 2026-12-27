/*
 * SweetMetal2.bundle: the Metal driver for the Adreno 640 on metal2vulkan + Turnip (boot-arg sweetmtl=2: the kernel's
 * SweetAccelerator names this bundle and class SweetMTL2Device). Metal.framework loads it in every process that asks
 * for a device; -initWithAcceleratorPort: hands back the frontend's device (NativeBridgeMetalFrontend.mm, UniXNU's,
 * over the bridge in bridge/, which drives Turnip, the libvulkan_freedreno.dylib inside this bundle, through the
 * kernel's v2 user client). Which processes get one: backboardd always, others when /var/local/mtl2-clients lists
 * them ("*" = all, "-NAME" excludes NAME); the rest get none, so their frameworks take their CPU paths.
 * Log: /dev/console and /var/local/mtl2.log (when it exists, mode 666), lines "MTL2[pid name]: ...".
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include "NativeBridgeMetalFrontend.h"
#include "bridge/NativeMetalObjects.h"

extern "C" void sm2_logs(const char *s)
{
	char buf[700];
	int n = snprintf(buf, sizeof(buf), "MTL2[%d %s]: %s\n", getpid(), getprogname(), s);
	if (n > (int)sizeof(buf) - 1)
		n = (int)sizeof(buf) - 1;
	static int console = -2, file = -2;
	if (console == -2)
		console = open("/dev/console", O_WRONLY | O_NOCTTY);
	if (file == -2) {
		file = open("/var/local/mtl2.log", O_WRONLY | O_APPEND);
		if (file < 0) {
			const char *home = getenv("HOME");
			char path[256];
			if (home && home[0]) {
				snprintf(path, sizeof(path), "%s/Library/Caches/mtl2.log", home);
				file = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
			}
		}
		if (file < 0)
			file = open("/private/var/empty/Library/Caches/mtl2.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
	}
	if (console >= 0)
		write(console, buf, (size_t)n);
	if (file >= 0)
		write(file, buf, (size_t)n);
}

static void sm2_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void sm2_log(const char *fmt, ...)
{
	char buf[600];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	sm2_logs(buf);
}

/*
 * The A640 does not snoop the CPU caches: libSystem's sys_dcache_flush (a no-op where the GPU is coherent) must
 * really clean and invalidate here. User space may (SCTLR_EL1.UCI). This definition wins at link time, for the
 * bridge and the frontend alike (IOSurface imports).
 */
extern "C" void sys_dcache_flush(void *start, size_t len)
{
	uintptr_t a = (uintptr_t)start & ~(uintptr_t)63, end = (uintptr_t)start + len;
	for (; a < end; a += 64)
		__asm__ volatile("dc civac, %0" :: "r"(a) : "memory");
	__asm__ volatile("dsb sy" ::: "memory");
}

/* Metal validation failures abort by default; frameworks with Apple-GPU-only kernels (MPS) report one on any other device. */
__attribute__((constructor)) static void sm2_error_mode(void)
{
	void (*set)(unsigned, unsigned) = (void (*)(unsigned, unsigned))dlsym(RTLD_DEFAULT, "MTLFailureTypeSetErrorModeType");
	for (unsigned t = 0; set && t < 5; t++)
		set(t, 5);	/* 5 = NSLog */
}

/* Selectors the frontend lacks, each logged once (the frontend then raises the usual unrecognised-selector exception) */
static void missing(const char *cls, const char *sel)
{
	static NSMutableSet *seen;
	static dispatch_once_t once;
	dispatch_once(&once, ^{
		seen = [NSMutableSet new];
	});
	NSString *k = [NSString stringWithFormat:@"%s %s", cls, sel];
	@synchronized(seen) {
		if ([seen containsObject:k])
			return;
		[seen addObject:k];
	}
	sm2_log("MISSING %s -%s", cls, sel);
}

@interface NBDeviceMethods : NSObject
@end

/* iOS 16's QuartzCore asks for its precompiled pipeline archive (Apple GPU code): none, it builds its pipelines itself. */
@interface NBDeviceMethods (SweetMetal2)
@end
@implementation NBDeviceMethods (SweetMetal2)
- (id)newPipelineLibraryWithFilePath:(NSString *)path error:(NSError **)error
{
	if (error)
		*error = [NSError errorWithDomain:@"SweetMetal2" code:1 userInfo:@{ NSLocalizedDescriptionKey : @"no pipeline libraries" }];
	return nil;
}
@end

static bool listed(NSString *bundle)
{
	const char *name = getprogname();
	/* Always-denied clients, even when '*' or mtl2-all is present: WebKit's GPU process breaks Safari
	   rendering with a Metal device, WebContent must stay on the CPU/10-bit-surface path, chronod's CPU
	   widget path is the working one, and AegirPoster aborts in NanoUniverse. */
	static const char *const denied[] = { "com.apple.WebKit.GPU", "com.apple.WebKit.WebContent", "chronod", "AegirPoster", NULL };
	for (int i = 0; denied[i]; i++)
		if (!strcmp(name, denied[i]))
			return false;
	if (!strcmp(name, "backboardd"))
		return access("/var/local/mtl2-bb-allow", F_OK) == 0;
	/* Key system processes; some are sandboxed and cannot read the external list. */
	static const char *const builtin[] = { "iconservicesagent", "Preferences", "Settings", "SpringBoard", NULL };
	for (int i = 0; builtin[i]; i++)
		if (!strcmp(name, builtin[i]))
			return true;
	if (bundle && access([bundle stringByAppendingPathComponent:@"mtl2-all"].UTF8String, F_OK) == 0)
		return true;
	NSString *paths[2] = { bundle ? [bundle stringByAppendingPathComponent:@"mtl2-clients"] : nil, @"/var/local/mtl2-clients" };
	for (int i = 0; i < 2; i++) {
		NSString *path = paths[i];
		FILE *f = path ? fopen(path.UTF8String, "r") : NULL;
		if (!f)
			continue;
		char text[2048] = { 0 };
		size_t n = fread(text, 1, sizeof(text) - 1, f);
		fclose(f);
		text[n] = 0;
		char *save = NULL;
		bool yes = false;
		for (char *tok = strtok_r(text, " ,\t\r\n", &save); tok; tok = strtok_r(NULL, " ,\t\r\n", &save)) {
			if (tok[0] == '-' && !strcmp(tok + 1, name))
				return false;
			if (!strcmp(tok, "*") || !strcmp(tok, name))
				yes = true;
		}
		if (yes)
			return true;
	}
	return false;
}

@interface _MTLDevice : NSObject
@end

/*
 * andromeda (phone/metal2/patches/0001): the base class's limits table
 * (-[_MTLDevice limits], ivar _limits) stays zero, because the frontend's
 * -initLimits is empty on purpose. PhotosUICore reads the 2D texture size
 * straight from it: PXGMetalCompatibleImageByRedrawingCGImage redrew an image
 * at 0x0 and Photos aborted in PXGCreateContext (2026-11-08). Fill the fields
 * whose getters were read in Metal of iOS 16.7.16 (uint32 each:
 * maxTextureWidth2D 0x84, maxTextureHeight2D 0x88, maxTextureDepth3D 0x94,
 * maxTextureDimensionCube 0x98, maxTextureLayers 0x9c) with the device's own
 * answers, where the table still holds 0. Not in backboardd and SpringBoard,
 * which compose correctly without them. SWEETMETAL2_LIMITS=0 (in
 * /var/local/mtl2-env) turns it off, =all includes those two.
 */
static void sm2_fill_limits(id device)
{
	const char *mode = getenv("SWEETMETAL2_LIMITS");
	if (mode && !strcmp(mode, "0"))
		return;
	bool all = mode && !strcmp(mode, "all");
	if (!all && (!strcmp(getprogname(), "backboardd") || !strcmp(getprogname(), "SpringBoard")))
		return;
	SEL lsel = sel_registerName("limits");
	if (![device respondsToSelector:lsel])
		return;
	uint8_t *limits = ((uint8_t * (*)(id, SEL))objc_msgSend)(device, lsel);
	if (!limits)
		return;
	static const struct {
		const char *sel;
		unsigned off;
	} fields[] = {
		{ "maxTextureWidth2D", 0x84 }, { "maxTextureHeight2D", 0x88 }, { "maxTextureDepth3D", 0x94 },
		{ "maxTextureDimensionCube", 0x98 }, { "maxTextureLayers", 0x9c },
	};
	char text[300] = "limits table:";
	for (const auto &f : fields) {
		SEL s = sel_registerName(f.sel);
		if (![device respondsToSelector:s])
			continue;
		NSUInteger v = ((NSUInteger(*)(id, SEL))objc_msgSend)(device, s);
		uint32_t *slot = (uint32_t *)(limits + f.off);
		if (*slot == 0 && v > 0 && v <= UINT32_MAX)
			*slot = (uint32_t)v;
		size_t used = strlen(text);
		snprintf(text + used, sizeof(text) - used, " %s %u", f.sel, *slot);
	}
	sm2_logs(text);
}


@interface SweetMTL2Device : _MTLDevice
- (id)initWithAcceleratorPort:(mach_port_t)port;
@end

@implementation SweetMTL2Device
- (id)initWithAcceleratorPort:(mach_port_t)port
{
	/* this object is dropped for the frontend's device: initialised, so its -[_MTLDevice dealloc] has queues to release */
	if (!(self = [super init]))
		return nil;
	static id device;
	static dispatch_once_t once;
	dispatch_once(&once, ^{
		NSString *bundle = [[NSBundle bundleForClass:[SweetMTL2Device class]] bundlePath];
		bool allow = listed(bundle);
		sm2_log("init pid=%d name=%s listed=%d bundle=%s", getpid(), getprogname(), allow, bundle ? bundle.UTF8String : "(nil)");
		if (!allow) {
			sm2_log("not listed (/var/local/mtl2-clients): no Metal device");
			return;
		}
		NSString *turnip = [bundle stringByAppendingPathComponent:@"libvulkan_freedreno.dylib"];
		char cache[256];
		mkdir("/var/local/m2v-cache", 0777);
		chmod("/var/local/m2v-cache", 0777);
		snprintf(cache, sizeof(cache), "/var/local/m2v-cache/%s", getprogname());
		mkdir(cache, 0777);
		if (access(cache, W_OK) != 0) {
			/* a sandboxed process: its own caches directory */
			char dir[256];
			if (confstr(_CS_DARWIN_USER_CACHE_DIR, dir, sizeof(dir) - 8)) {
				snprintf(cache, sizeof(cache), "%sm2v", dir);
				mkdir(cache, 0700);
			}
		}
		/* plain rows everywhere: no Apple framebuffer compression, no 10-bit deep framebuffer */
		setenv("CA_DISABLE_FRAMEBUFFER_COMPRESSION", "1", 1);
		CFPreferencesSetAppValue(CFSTR("CAEnableFramebufferCompression"), kCFBooleanFalse, kCFPreferencesCurrentApplication);
		CFPreferencesSetAppValue(CFSTR("CAEnableIOSurfaceCompression"), kCFBooleanFalse, kCFPreferencesCurrentApplication);
		CFPreferencesSetAppValue(CFSTR("CAEnableDeepFramebuffer"), kCFBooleanFalse, kCFPreferencesCurrentApplication);
		/* the runtime's VkPipeline makings count into the telemetry (V row) */
		setenv("METAL2VULKAN_LOG_PIPELINES", "1", 0);
		/* debugging: KEY=VALUE lines of /var/local/mtl2-env into this process's environment */
		if (FILE *ef = fopen("/var/local/mtl2-env", "r")) {
			char line[256];
			while (fgets(line, sizeof(line), ef)) {
				line[strcspn(line, "\r\n")] = 0;
				char *eq = strchr(line, '=');
				if (line[0] != '#' && eq) {
					*eq = 0;
					setenv(line, eq + 1, 1);
					sm2_log("env %s=%s", line, eq + 1);
				}
			}
			fclose(ef);
		}
		/* debugging: Turnip options for this process from /var/local/mtl2-tu-debug (TU_DEBUG), its log to /var/local/turnip-<proc>.log */
		{
			char opts[128] = { 0 };
			FILE *f = fopen("/var/local/mtl2-tu-debug", "r");
			if (f) {
				if (fgets(opts, sizeof(opts), f))
					opts[strcspn(opts, "\r\n")] = 0;
				fclose(f);
			}
			if (opts[0]) {
				char path[128];
				snprintf(path, sizeof(path), "/var/local/turnip-%s.log", getprogname());
				setenv("TU_DEBUG", opts, 1);
				setenv("MESA_LOG_FILE", path, 1);
				sm2_log("TU_DEBUG=%s, log %s", opts, path);
			}
		}
		uint64_t registryID = 0;
		IORegistryEntryGetRegistryEntryID(port, &registryID);
		double t0 = CFAbsoluteTimeGetCurrent();
		@try {
			device = native_bridge_metal_open(turnip.UTF8String, cache, registryID, missing);
		} @catch (NSException *e) {
			sm2_log("device: exception %s", e.reason.UTF8String);
			device = nil;
		}
		sm2_log("device %s in %.0f ms (cache %s)%s%s", device ? [[device name] UTF8String] : "refused",
			(CFAbsoluteTimeGetCurrent() - t0) * 1000, cache, device ? "" : ": ", device ? "" : nmb_last_error());
		/*
		 * Extended-range (XR10) formats: the frontend withholds them so backboardd keeps an 8-bit framebuffer; other
		 * processes may render into them (AegirPoster's CAMetalLayer throws "unsupported extended range format" without).
		 */
		if (device && strcmp(getprogname(), "backboardd") != 0)
			class_replaceMethod(object_getClass(device), sel_registerName("supportsExtendedXR10Formats"),
					    imp_implementationWithBlock(^BOOL(id me) { (void)me; return YES; }), "B16@0:8");
		if (device)
			sm2_fill_limits(device);
		/* image bases, for symbolicating pstack samples (atos -o out/SweetMetal2.dSYM -l BASE ADDR) */
		Dl_info self = { 0 }, tu = { 0 };
		dladdr((void *)sm2_logs, &self);
		void *th = dlopen(turnip.UTF8String, RTLD_NOW | RTLD_NOLOAD);
		void *vk = th ? dlsym(th, "vk_icdGetInstanceProcAddr") : NULL;
		if (vk)
			dladdr(vk, &tu);
		sm2_log("images: SweetMetal2 %p, libvulkan_freedreno %p", self.dli_fbase, tu.dli_fbase);
		/* backboardd: the frontend's counters every 10 s, into /var/local/mtl2.log only (with /var/local/mtl2-telemetry) */
		if (device && !strcmp(getprogname(), "backboardd"))
			dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
				for (;;) {
					sleep(10);
					if (access("/var/local/mtl2-telemetry", F_OK) != 0)
						continue;
					static char text[8192];
					native_bridge_metal_telemetry(text, sizeof(text));
					int fd = open("/var/local/mtl2.log", O_WRONLY | O_APPEND);
					if (fd >= 0) {
						dprintf(fd, "MTL2[%d %s]: telemetry\n%s", getpid(), getprogname(), text);
						close(fd);
					}
				}
			});
	});
	return device;
}
@end
