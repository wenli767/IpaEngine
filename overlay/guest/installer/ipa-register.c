// SPDX-License-Identifier: GPL-3.0-or-later
// ipa-register.dylib: registers one app with Launch Services, in iDroid's unified daemon.
// After each install the embedded installer asks LSApplicationWorkspace to rebuild its whole database
// (rebuildRegistration in guest/installer/idroid-installd.m), then asks whether the app is
// installed. This library, loaded by the unified daemon job (tools/fwprep/launchd.go),
// replaces those two methods in its process: the rebuild waits for the question, which names
// the app, and that app alone is registered, as installd does after an install:
//   ICLWorkspace containerizedAppBundleRecordsForIdentity:... (installd reads the bundle)
//   LSApplicationWorkspace registerContainerizedApplicationWithInstallInfo:... (lsd stores it)
// Where that fails, or the app is gone from its container, the whole database is rebuilt.
// The daemon keeps its original VPhoneDaemon.entitlements. Results go to
// /private/var/tmp/ipa-register.log.
//
// Built as ipa-board is: no iOS SDK, libSystem alone, the rest through dlopen and dlsym.

typedef unsigned long size_t;
typedef long ssize_t;
typedef void *id;
typedef void *SEL;
typedef void *Class;
typedef void *Method;
typedef void (*IMP)(void);
typedef signed char BOOL;

extern void *dlopen(const char *path, int mode);
extern void *dlsym(void *handle, const char *symbol);
extern int open(const char *path, int flags, ...);
extern ssize_t write(int fd, const void *buf, size_t n);
extern int close(int fd);
extern int vsnprintf(char *buf, size_t n, const char *fmt, __builtin_va_list ap);
extern int gettimeofday(void *tv, void *tz);
extern void *pthread_self(void);

#define RTLD_NOW 0x2
#define RTLD_DEFAULT ((void *)-2)
#define O_WRONLY 1
#define O_APPEND 0x8
#define O_CREAT 0x200

static const char kLog[] = "/private/var/tmp/ipa-register.log";
static const char kCoreServices[] = "/System/Library/Frameworks/CoreServices.framework/CoreServices";
static const char kContent[] =
    "/System/Library/PrivateFrameworks/InstalledContentLibrary.framework/InstalledContentLibrary";
static const char kRebuild[] = "_LSPrivateRebuildApplicationDatabasesForSystemApps:internal:user:";
static const char kInstalled[] = "applicationIsInstalled:";
static const char kRecords[] = "containerizedAppBundleRecordsForIdentity:inDomain:options:withError:";
static const char kRegister[] =
    "registerContainerizedApplicationWithInstallInfo:operationUUID:requestContext:saveObserver:registrationError:";
// MIInstallationDomainSystemShared: the containers of MCMAppContainer, where the installer
// puts its apps.
enum { kDomain = 2 };

static id (*getClass)(const char *);
static SEL (*selector)(const char *);
static void *msgSend;

// objc_msgSend with 0 or 1 arguments of the given types.
#define M0(R, o, s) ((R(*)(id, SEL))msgSend)((id)(o), selector(s))
#define M1(R, o, s, T1, a) ((R(*)(id, SEL, T1))msgSend)((id)(o), selector(s), a)

typedef BOOL (*Rebuild)(id, SEL, BOOL, BOOL, BOOL);
typedef BOOL (*Installed)(id, SEL, id);
static Rebuild g_rebuild;
static Installed g_installed;
// The thread whose rebuild waits for its applicationIsInstalled:, or 0.
static void *volatile g_waiting;

static long nowMs(void) {
  struct { long sec; int usec; } tv;
  gettimeofday(&tv, 0);
  return tv.sec * 1000 + tv.usec / 1000;
}

static void rlog(const char *fmt, ...) {
  char buf[512];
  __builtin_va_list ap;
  __builtin_va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf - 1, fmt, ap);
  __builtin_va_end(ap);
  if (n < 0) return;
  if (n > (int)sizeof buf - 2) n = sizeof buf - 2;
  buf[n++] = '\n';
  int fd = open(kLog, O_WRONLY | O_APPEND | O_CREAT, 0644);
  if (fd < 0) return;
  write(fd, buf, n);
  close(fd);
}

static int can(id o, const char *s) {
  if (o && M1(BOOL, o, "respondsToSelector:", SEL, selector(s))) return 1;
  rlog("missing: %s", s);
  return 0;
}

static const char *text(id o) {
  id s = o ? M0(id, o, "description") : 0;
  const char *c = s ? M0(const char *, s, "UTF8String") : 0;
  return c ? c : "?";
}

static int same(const char *a, const char *b) {
  if (!a || !b) return 0;
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}

// The path of a file URL, without /private: /var is a link to /private/var.
static const char *pathOf(id url) {
  id path = url ? M0(id, url, "path") : 0;
  const char *p = path ? M0(const char *, path, "UTF8String") : 0;
  static const char kPrivate[] = "/private/";
  if (!p) return 0;
  int i = 0;
  while (kPrivate[i] && p[i] == kPrivate[i]) i++;
  return kPrivate[i] ? p : p + i - 1;
}

// Whether Launch Services has `ident` at the record's path, with its build number.
static int registered(id ident, id record) {
  id proxy = M1(id, getClass("LSApplicationProxy"), "applicationProxyForIdentifier:", id, ident);
  if (!can(proxy, "bundleURL") || !can(proxy, "bundleVersion")) return 0;
  if (!same(pathOf(M0(id, proxy, "bundleURL")), pathOf(M0(id, record, "bundleURL")))) return 0;
  id build = M0(id, record, "bundleVersion"), now = M0(id, proxy, "bundleVersion");
  return !build || (now && M1(BOOL, now, "isEqual:", id, build));
}

// Registers the app `ident` and its extensions. 0 where it could not.
static int registerApp(id ws, id ident) {
  dlopen(kContent, RTLD_NOW);
  id content = getClass("ICLWorkspace"), identities = getClass("MIAppIdentity"), infos = getClass("LSInstallInfo");
  if (!ident || !content || !identities || !infos) {
    rlog("missing: %s", !content ? "ICLWorkspace" : !identities ? "MIAppIdentity" : !infos ? "LSInstallInfo" : "bundle ID");
    return 0;
  }
  id source = M0(id, content, "defaultWorkspace");
  if (!can(source, kRecords) || !can(ws, kRegister)) return 0;

  id identity = M0(id, identities, "alloc");
  if (!can(identity, "initWithBundleID:")) return 0;
  identity = M1(id, identity, "initWithBundleID:", id, ident);
  id err = 0;
  id records = ((id(*)(id, SEL, id, unsigned long, id, id *))msgSend)(source, selector(kRecords), identity,
                                                                    kDomain, 0, &err);
  M0(void, identity, "release");
  if (!records || !M0(unsigned long, records, "count")) {
    rlog("%s: no records: %s", text(ident), text(err));
    return 0;
  }

  id info = M0(id, infos, "alloc");
  if (!can(info, "initWithICLBundleRecordsInferringPersonas:")) return 0;
  info = M1(id, info, "initWithICLBundleRecordsInferringPersonas:", id, records);
  id record = can(info, "appOrPlaceholderRecord") ? M0(id, info, "appOrPlaceholderRecord") : 0;
  int ok = 0;
  if (!can(record, "isPlaceholder") || M0(BOOL, record, "isPlaceholder")) {
    rlog("%s: no app in its records", text(ident));
  } else {
    err = 0;
    ((id(*)(id, SEL, id, id, id, id, id *))msgSend)(ws, selector(kRegister), info,
                                                    M0(id, getClass("NSUUID"), "UUID"), 0, 0, &err);
    if (err) rlog("%s: not registered: %s", text(ident), text(err));
    else if (!(ok = registered(ident, record))) rlog("%s: registered, but not at its path and build", text(ident));
  }
  if (info) M0(void, info, "release");
  return ok;
}

static BOOL rebuild(id self, SEL cmd, BOOL system, BOOL internal, BOOL user) {
  if (!system || internal || user || g_waiting) return g_rebuild(self, cmd, system, internal, user);
  g_waiting = pthread_self();
  return 1;
}

static BOOL isInstalled(id self, SEL cmd, id ident) {
  if (g_waiting == pthread_self()) {
    g_waiting = 0;
    long t0 = nowMs();
    int alone = registerApp(self, ident);
    BOOL ok = alone || g_rebuild(self, selector(kRebuild), 1, 0, 0);
    rlog("%s: %s in %ld ms", text(ident), alone ? "registered" : ok ? "all apps registered" : "rebuild failed",
         nowMs() - t0);
  }
  return g_installed(self, cmd, ident);
}

__attribute__((constructor)) static void start(void) {
  dlopen(kCoreServices, RTLD_NOW);
  getClass = (id(*)(const char *))dlsym(RTLD_DEFAULT, "objc_getClass");
  selector = (SEL(*)(const char *))dlsym(RTLD_DEFAULT, "sel_registerName");
  msgSend = dlsym(RTLD_DEFAULT, "objc_msgSend");
  Method (*method)(Class, SEL) = (Method(*)(Class, SEL))dlsym(RTLD_DEFAULT, "class_getInstanceMethod");
  IMP (*replace)(Method, IMP) = (IMP(*)(Method, IMP))dlsym(RTLD_DEFAULT, "method_setImplementation");
  IMP (*implementation)(Method) = (IMP(*)(Method))dlsym(RTLD_DEFAULT, "method_getImplementation");
  if (!getClass || !selector || !msgSend || !method || !replace || !implementation) return;
  Class ws = getClass("LSApplicationWorkspace");
  Method all = ws ? method(ws, selector(kRebuild)) : 0, one = ws ? method(ws, selector(kInstalled)) : 0;
  if (!all || !one) {
    rlog("missing: LSApplicationWorkspace's methods");
    return;
  }
  g_rebuild = (Rebuild)implementation(all);
  g_installed = (Installed)implementation(one);
  replace(one, (IMP)isInstalled);
  replace(all, (IMP)rebuild);
}
