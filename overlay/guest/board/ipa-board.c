// SPDX-License-Identifier: GPL-3.0-or-later
// ipa-board: app mode's system app in place of SpringBoard (docs/ipa-board.md in IpaEngine).
// It starts FrontBoard's system shell, creates a scene for the app /private/var/idroid/app-mode
// names, shows it full screen and brings it to the foreground: FrontBoard launches the app.
// When the app ends it is launched again, up to kMaxFails runs in a row that were short or
// never drew; then the next request to open it launches it.
// A byte in the FIFO /private/var/idroid/app-open says that app-mode names another app: it ends
// the app that runs and launches that one. The byte 'B' there is Android's back: ipa-board asks
// ipa-back.dylib in the app for it and writes the answer into the FIFO app-back beside it.
// It runs iOS's keyboard arbiter, which apps ask for the on-screen keyboard, and gives the app
// the keys (startKeyboard, updateFocus).
// It takes iOS's questions (CFUserNotification: may the app use the camera?) as SpringBoard does
// and has the Android app ask them (startAsks): the file ask-N beside app-open is a question,
// answer-N the button, and the byte 'A' in app-open says that there is an answer.
// It answers for com.apple.geod, with nothing (startGeo).
// No Home Screen, Lock Screen, wallpaper or widgets. It logs to /private/var/tmp/ipa-board.log.
// After an uninstall (the Android app writes /private/var/idroid/ls-rebuild) it rebuilds
// Launch Services' database, which then drops the deleted app.
//
// Built as ipa-launch is (scripts/build-board.sh): no iOS SDK, libSystem alone; UIKit,
// FrontBoard and the Objective-C runtime through dlopen and dlsym; blocks with -fblocks.
// The calls: FBSystemShellInitialize, UIApplicationMain with a UISystemShellApplication
// subclass, FBSceneWorkspace createScene:, UIRootWindowScenePresentationBinder addScene:,
// FBScene performUpdate:, FBProcessManager addObserver:.

typedef unsigned long size_t;
typedef long ssize_t;
typedef void *id;
typedef void *SEL;
typedef void *Class;
typedef signed char BOOL;
typedef struct { double x, y, w, h; } CGRect;

extern void *dlopen(const char *path, int mode);
extern void *dlsym(void *handle, const char *symbol);
extern int open(const char *path, int flags, ...);
extern char *getenv(const char *name);
extern ssize_t read(int fd, void *buf, size_t n);
extern ssize_t write(int fd, const void *buf, size_t n);
extern int close(int fd);
extern int vsnprintf(char *buf, size_t n, const char *fmt, __builtin_va_list ap);
extern int gettimeofday(void *tv, void *tz);
extern unsigned notify_post(const char *name);
extern unsigned notify_register_dispatch(const char *name, int *token, void *queue, void *handler);
extern unsigned notify_get_state(int token, unsigned long *state);
extern char _dispatch_main_q[];
extern int unlink(const char *path);
extern int mkfifo(const char *path, unsigned short mode);
extern int pthread_create(void **thread, const void *attr, void *(*start)(void *), void *arg);

#define RTLD_NOW 0x2
#define RTLD_DEFAULT ((void *)-2)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_NONBLOCK 0x4
#define O_APPEND 0x8
#define O_CREAT 0x200

static const char kConfig[] = "/private/var/idroid/app-mode";
static const char kLog[] = "/private/var/tmp/ipa-board.log";
static const char kOpen[] = "/private/var/idroid/app-open";
static const char kBack[] = "/private/var/idroid/app-back";
static const char kRebuild[] = "/private/var/idroid/ls-rebuild";
static const char kTurns[] = "/private/var/idroid/app-turns";

static id (*getClass)(const char *);
static SEL (*selector)(const char *);
static void *msgSend;
static Class (*allocateClassPair)(Class, const char *, size_t);
static void (*registerClassPair)(Class);
static BOOL (*addMethod)(Class, SEL, void *, const char *);
static Class (*classOf)(id);
static void *(*poolPush)(void);
static void (*poolPop)(void *);

// objc_msgSend with 0, 1 or 2 arguments of the given types.
#define M0(R, o, s) ((R(*)(id, SEL))msgSend)((id)(o), selector(s))
#define M1(R, o, s, T1, a) ((R(*)(id, SEL, T1))msgSend)((id)(o), selector(s), a)
#define M2(R, o, s, T1, a, T2, b) ((R(*)(id, SEL, T1, T2))msgSend)((id)(o), selector(s), a, b)

static int quietLog;

static void blog(const char *fmt, ...) {
  if (quietLog) return;
  struct { long sec; int usec; } tv;
  gettimeofday(&tv, 0);
  char buf[512];
  int n = 0;
  long ms = tv.sec % 100000 * 1000 + tv.usec / 1000;
  // "SSSSS.mmm " then the message.
  for (long d = 10000000; d; d /= 10) {
    buf[n++] = (char)('0' + ms / d % 10);
    if (d == 1000) buf[n++] = '.';
  }
  buf[n++] = ' ';
  __builtin_va_list ap;
  __builtin_va_start(ap, fmt);
  int m = vsnprintf(buf + n, sizeof buf - n - 1, fmt, ap);
  __builtin_va_end(ap);
  if (m < 0) return;
  n += m < (int)(sizeof buf) - n - 1 ? m : (int)(sizeof buf) - n - 2;
  buf[n++] = '\n';
  int fd = open(kLog, O_WRONLY | O_APPEND | O_CREAT, 0644);
  if (fd < 0) return;
  write(fd, buf, n);
  close(fd);
}

static id str(const char *s) { return M1(id, getClass("NSString"), "stringWithUTF8String:", const char *, s); }

static int can(id o, const char *s) {
  if (o && M1(BOOL, o, "respondsToSelector:", SEL, selector(s))) return 1;
  blog("missing: %s on %p", s, o);
  return 0;
}

static id make(const char *cls) { return M0(id, M0(id, getClass(cls), "alloc"), "init"); }

// The bundle ID in kConfig, up to its first space or newline; 0 when there is none.
static int bundleID(char *out, size_t cap) {
  int fd = open(kConfig, O_RDONLY);
  if (fd < 0) return 0;
  ssize_t n = read(fd, out, cap - 1);
  close(fd);
  if (n <= 0) return 0;
  ssize_t i = 0;
  while (i < n && out[i] > ' ') i++;
  out[i] = 0;
  return i > 0;
}

static char g_ident[256];
static id g_workspace, g_scene, g_binder, g_layoutElement;

// The app's runs. All on the main queue.
enum { kMaxFails = 5, kShortRunMs = 60000, kRelaunchMs = 1000 };
// How long an app may take to its first content (watchLaunch): iOS's files it needs may still
// be downloading (the lazy store).
enum { kLaunchS = 180 };
// The boot ends at the app's first content, or this long after its launch: later than the
// launch's limit, so that the start screen stays while the app is launched again.
enum { kContentMs = (kLaunchS + 10) * 1000, kContentPollMs = 250, kContentReady = 2 };
static int g_launches, g_fails, g_relaunching, g_ready;
static int g_gaveUp;  // the app ended too often and is not launched again
static long g_launchedAt, g_contentState;
static int g_drew;  // this run of the app has had content

// Opening another app. All on the main queue. g_app counts the apps opened: what was put off
// for an earlier one (a relaunch, the wait for its content) is dropped.
enum { kCloseMs = 3000, kKillReasonUser = 1 };
static long g_app = 1, g_watched;
static id g_closing;  // the last app process ended for another app, retained
static int g_waiting;  // for g_closing to end

static long nowMs(void) {
  struct { long sec; int usec; } tv;
  gettimeofday(&tv, 0);
  return tv.sec * 1000 + tv.usec / 1000;
}

static void format(char *out, size_t cap, const char *fmt, ...) {
  __builtin_va_list ap;
  __builtin_va_start(ap, fmt);
  vsnprintf(out, cap, fmt, ap);
  __builtin_va_end(ap);
}

// Runs fn(arg) on the main queue `ms` from now.
static int onMain(long ms, void (*fn)(void *), void *arg) {
  static void (*after)(unsigned long, void *, void *, void (*)(void *));
  static unsigned long (*at)(unsigned long, long);
  static void *mainQueue;
  if (!after) {
    at = (unsigned long (*)(unsigned long, long))dlsym(RTLD_DEFAULT, "dispatch_time");
    mainQueue = dlsym(RTLD_DEFAULT, "_dispatch_main_q");
    if (at && mainQueue)
      after = (void (*)(unsigned long, void *, void *, void (*)(void *)))dlsym(RTLD_DEFAULT, "dispatch_after_f");
  }
  if (!after) {
    blog("no main queue");
    return 0;
  }
  after(at(0, ms * 1000000), mainQueue, arg, fn);
  return 1;
}

// What SpringBoard posts once its Home Screen is up: the Android app takes it as the end of the
// boot and its start screen away (guest/installer writes home-ready). Once.
static void bootDone(void) {
  if (g_ready) return;
  g_ready = 1;
  notify_post("com.apple.springboard.finishedstartup");
}

// Ends the boot when the app's scene has content. arg: the app (g_app) it waits for.
static void watchContent(void *arg) {
  if (g_ready || (long)arg != g_app) return;
  long state = g_scene ? M0(long, g_scene, "contentState") : 0;
  if (state != g_contentState) blog("app content state %ld", state);
  g_contentState = state;
  if (state == kContentReady) g_drew = 1;
  if (state == kContentReady || nowMs() - g_launchedAt >= kContentMs || !onMain(kContentPollMs, watchContent, arg))
    bootDone();
}

static void showApp(void);
static void setHeld(void *arg);
static void writeTurns(long mask);
static long g_turns;

static void relaunch(void *arg) {
  if ((long)arg != g_app) return;
  g_relaunching = 0;
  showApp();
}

static void appEnded(void) {
  if (g_relaunching) return;
  long ran = nowMs() - g_launchedAt;
  if (ran >= kShortRunMs && g_drew) g_fails = 0;
  if (++g_fails > kMaxFails) {
    blog("app %s ended after %ld ms; not launched again", g_ident, ran);
    g_gaveUp = 1;
    bootDone();
    return;
  }
  blog("app %s ended after %ld ms; launching it again (%d of %d)", g_ident, ran, g_fails, kMaxFails);
  g_relaunching = onMain(kRelaunchMs, relaunch, (void *)g_app);
}

// kConfig's "-": no app (IpaApps.NONE).
static int isNone(const char *ident) { return ident[0] == '-' && !ident[1]; }

static void dropScene(void);

// The app that ran is gone: launches the one g_ident names now, if any.
static void openNext(void) {
  g_waiting = 0;
  g_fails = g_gaveUp = 0;
  if (isNone(g_ident)) {
    dropScene();
    bootDone();
    return;
  }
  showApp();
}

static void closeTimeout(void *arg) {
  if (!g_waiting || arg != g_closing) return;
  blog("the last app did not end in %d ms", kCloseMs);
  openNext();
}

// Ends the app that runs, then launches the app kConfig names, if any. arg: unused.
static void openOther(void *arg) {
  (void)arg;
  char next[sizeof g_ident];
  if (!bundleID(next, sizeof next) || (isNone(next) && isNone(g_ident))) return;
  if (M1(BOOL, str(next), "isEqualToString:", id, str(g_ident)) && !g_waiting) {
    if (g_gaveUp) {
      blog("open %s again", g_ident);
      g_app++;
      g_ready = 0;
      g_contentState = 0;
      openNext();
      return;
    }
    // It runs already: only the start screen is to go away.
    if (g_scene) writeTurns(g_turns);
    if (g_ready) {
      g_ready = 0;
      bootDone();
    }
    return;
  }
  id old = 0;
  if (!g_waiting) {
    id manager = M0(id, getClass("FBProcessManager"), "sharedInstance");
    if (can(manager, "applicationProcessesForBundleIdentifier:")) {
      id all = M1(id, manager, "applicationProcessesForBundleIdentifier:", id, str(g_ident));
      if (all && M1(BOOL, all, "respondsToSelector:", SEL, selector("allObjects"))) all = M0(id, all, "allObjects");
      if (all) old = M0(id, all, "firstObject");
    }
  }
  blog("open %s; was %s", next, g_ident);
  format(g_ident, sizeof g_ident, "%s", next);
  g_app++;
  g_relaunching = g_ready = 0;
  g_contentState = 0;
  if (g_waiting) return;  // the last app is ending: the newest name is opened
  if (!old || !can(old, "killForReason:andReport:withDescription:")) {
    openNext();
    return;
  }
  if (g_closing) M0(void, g_closing, "release");
  g_closing = M0(id, old, "retain");
  g_waiting = 1;
  ((void (*)(id, SEL, long, BOOL, id))msgSend)(old, selector("killForReason:andReport:withDescription:"),
                                               kKillReasonUser, 0, str("closed in IpaEngine"));
  if (!onMain(kCloseMs, closeTimeout, g_closing)) openNext();
}

// Android's back. All on the main queue. The app has kBackMs to answer; one that does not
// has nothing to go back to.
enum { kBackMs = 1200 };
static long g_back, g_backs;  // the back that waits for the app, or 0; the backs so far

// 'D': the app took it; 'S': it wants iOS's back swipe; 'N': it shows its first screen.
static void answerBack(char answer) {
  if (!g_back) return;
  g_back = 0;
  int fd = open(kBack, O_WRONLY | O_NONBLOCK);  // the Android app reads it while it waits
  if (fd < 0) return;
  write(fd, &answer, 1);
  close(fd);
}

static void backTimeout(void *arg) {
  if (g_back != (long)arg) return;
  blog("the app did not answer a back");
  answerBack('N');
}

static void goBack(void *arg) {
  (void)arg;
  g_back = ++g_backs;
  if (!g_scene || g_waiting || g_relaunching || !g_ready) {
    answerBack('N');
    return;
  }
  notify_post("ma7moud3ly.ipaengine.back");
  if (!onMain(kBackMs, backTimeout, (void *)g_back)) answerBack('N');
}

// iOS's questions. A message to kAskService is a mach_msg_base_t and the alert as a property list;
// its msgh_id is the flags. The answer goes to its reply port, a message whose msgh_id is the
// button: 0 default, 1 alternate, 2 other, 3 none. All but askThread on the main queue.
enum { kAsks = 8, kAskBytes = 256 << 10, kAskCancel = 1 << 3, kAskUpdate = 1 << 4, kNoButton = 3 };
static const char kAskService[] = "com.apple.SBUserNotification";
static const char kAskFile[] = "/private/var/idroid/ask-%d", kAnswerFile[] = "/private/var/idroid/answer-%d";
typedef struct { unsigned bits, size, remote, local, voucher; int id; unsigned descriptors; } AskMessage;
static struct { long number, token; unsigned reply; } g_asks[kAsks];  // number 0: free
static long g_asked;
static int (*machMsg)(void *, int, unsigned, unsigned, unsigned, unsigned, unsigned);

static void sendAnswer(unsigned reply, int button) {
  if (!reply) return;
  AskMessage m = {18 /* MOVE_SEND_ONCE */, sizeof m, reply, 0, 0, button, 0};
  int r = machMsg(&m, 0x11 /* MACH_SEND_MSG | MACH_SEND_TIMEOUT */, sizeof m, 0, 0, 1000, 0);
  if (r) blog("an answer was not sent: %#x", r);
}

static void removeAsk(int i) {
  char path[64];
  format(path, sizeof path, kAskFile, i);
  unlink(path);
  format(path, sizeof path, kAnswerFile, i);
  unlink(path);
}

static void endAsk(int i, int button) {
  blog("question %ld: button %d", g_asks[i].number, button);
  removeAsk(i);
  sendAnswer(g_asks[i].reply, button);
  g_asks[i].number = 0;
}

static void askTimeout(void *arg) {
  for (int i = 0; i < kAsks; i++)
    if (g_asks[i].number == (long)arg) endAsk(i, kNoButton);
}

// Writes the texts of the alert, in iOS's language, for the Android app.
static BOOL writeAsk(int i, id alert) {
  static const char *const kTexts[] = {"AlertHeader", "AlertMessage", "DefaultButtonTitle", "AlternateButtonTitle",
                                       "OtherButtonTitle"};
  id string = getClass("NSString"), bundle = 0;
  id url = M1(id, alert, "objectForKey:", id, str("LocalizationURL"));
  if (url && M1(BOOL, url, "isKindOfClass:", id, string)) {
    id at = M1(BOOL, url, "hasPrefix:", id, str("/")) ? M1(id, getClass("NSURL"), "fileURLWithPath:", id, url)
                                                      : M1(id, getClass("NSURL"), "URLWithString:", id, url);
    if (at) bundle = M1(id, getClass("NSBundle"), "bundleWithURL:", id, at);
  }
  id texts = M0(id, getClass("NSMutableDictionary"), "dictionary");
  for (unsigned k = 0; k < sizeof kTexts / sizeof *kTexts; k++) {
    id text = M1(id, alert, "objectForKey:", id, str(kTexts[k]));
    if (!text || !M1(BOOL, text, "isKindOfClass:", id, string)) continue;
    if (bundle)
      text = ((id(*)(id, SEL, id, id, id))msgSend)(bundle, selector("localizedStringForKey:value:table:"), text, text, 0);
    M2(void, texts, "setObject:forKey:", id, text, id, str(kTexts[k]));
  }
  char path[64];
  format(path, sizeof path, kAskFile, i);
  return M2(BOOL, texts, "writeToFile:atomically:", id, str(path), BOOL, 1);
}

static long number(id alert, const char *key) {
  id n = M1(id, alert, "objectForKey:", id, str(key));
  return n && M1(BOOL, n, "isKindOfClass:", id, getClass("NSNumber")) ? M0(long, n, "longValue") : 0;
}

// arg: the alert, retained by askThread, with its flags and reply port.
static void asked(void *arg) {
  id alert = arg;
  long flags = number(alert, "ipa.flags"), token = number(alert, "Token"), timeout = number(alert, "Timeout");
  unsigned reply = (unsigned)number(alert, "ipa.reply");
  int slot = -1, free = -1;
  for (int i = kAsks; i-- > 0;) {
    if (!g_asks[i].number) free = i;
    else if (g_asks[i].token == token) slot = i;
  }
  if (flags & kAskCancel) {
    if (slot >= 0) endAsk(slot, kNoButton);
  } else if (flags & kAskUpdate) {
    if (slot >= 0) writeAsk(slot, alert);
  } else if (free < 0 || !writeAsk(free, alert)) {
    blog("a question cannot be asked");
    sendAnswer(reply, kNoButton);
  } else {
    g_asks[free].number = ++g_asked;
    g_asks[free].token = token;
    g_asks[free].reply = reply;
    blog("question %ld in ask-%d", g_asked, free);
    if (timeout > 0) onMain(timeout * 1000, askTimeout, (void *)g_asked);
  }
  M0(void, alert, "release");
}

static void readAnswers(void *arg) {
  (void)arg;
  for (int i = 0; i < kAsks; i++) {
    char path[64], button = 0;
    if (!g_asks[i].number) continue;
    format(path, sizeof path, kAnswerFile, i);
    int fd = open(path, O_RDONLY);
    if (fd < 0) continue;
    ssize_t n = read(fd, &button, 1);
    close(fd);
    endAsk(i, n == 1 && button >= '0' && button <= '2' ? button - '0' : kNoButton);
  }
}

static void *askThread(void *arg) {
  static _Alignas(8) char buf[kAskBytes];
  unsigned port = (unsigned)(long)arg;
  for (int failed = 0; failed < 10;) {
    int r = machMsg(buf, 2 /* MACH_RCV_MSG */, 0, sizeof buf, port, 0, 0);
    if (r) {
      blog("no question received: %#x", r);
      failed++;
      continue;
    }
    failed = 0;
    AskMessage *m = (AskMessage *)buf;
    size_t end = m->size;
    while (end > sizeof *m && !buf[end - 1]) end--;  // the padding
    if (m->bits >> 31 || end <= sizeof *m) continue;
    void *pool = poolPush ? poolPush() : 0;
    id data = M2(id, getClass("NSData"), "dataWithBytes:length:", const void *, buf + sizeof *m, size_t, end - sizeof *m);
    id alert = ((id(*)(id, SEL, id, size_t, void *, void *))msgSend)(
        getClass("NSPropertyListSerialization"), selector("propertyListWithData:options:format:error:"), data, 1, 0, 0);
    id numbers = getClass("NSNumber");
    if (alert && M1(BOOL, alert, "isKindOfClass:", id, getClass("NSMutableDictionary"))) {
      M2(void, alert, "setObject:forKey:", id, M1(id, numbers, "numberWithLong:", long, m->id), id, str("ipa.flags"));
      M2(void, alert, "setObject:forKey:", id, M1(id, numbers, "numberWithLong:", long, m->remote), id, str("ipa.reply"));
      if (!onMain(0, asked, M0(id, alert, "retain"))) sendAnswer(m->remote, kNoButton);
    } else {
      blog("a question that cannot be read, %u bytes", m->size);
      sendAnswer(m->remote, kNoButton);
    }
    if (pool) poolPop(pool);
  }
  return 0;
}

static void startAsks(void) {
  for (int i = 0; i < kAsks; i++) removeAsk(i);  // the last run's
  machMsg = (int (*)(void *, int, unsigned, unsigned, unsigned, unsigned, unsigned))dlsym(RTLD_DEFAULT, "mach_msg");
  int (*checkIn)(unsigned, const char *, unsigned *) =
      (int (*)(unsigned, const char *, unsigned *))dlsym(RTLD_DEFAULT, "bootstrap_check_in");
  unsigned *bootstrap = dlsym(RTLD_DEFAULT, "bootstrap_port"), port = 0;
  int r = machMsg && checkIn && bootstrap ? checkIn(*bootstrap, kAskService, &port) : -1;
  void *thread;
  if (r || pthread_create(&thread, 0, askThread, (void *)(long)port) != 0) blog("no questions: %#x", r);
}

// Listens as com.apple.geod (Apple's map and place data, whose daemon app mode leaves out) and answers each request
// with an empty dictionary: locationd waits for the answers before it serves an app. Messages that want no reply
// are dropped.
static void startGeo(void) {
  static void (*setHandler)(void *, void *), (*resume)(void *), (*sendMessage)(void *, void *), (*release)(void *);
  static void *(*typeOf)(void *), *(*createReply)(void *), *(*remote)(void *), *connection, *dictionary;
  void *(*listen)(const char *, void *, unsigned long long) =
      (void *(*)(const char *, void *, unsigned long long))dlsym(RTLD_DEFAULT, "xpc_connection_create_mach_service");
  setHandler = (void (*)(void *, void *))dlsym(RTLD_DEFAULT, "xpc_connection_set_event_handler");
  resume = (void (*)(void *))dlsym(RTLD_DEFAULT, "xpc_connection_resume");
  sendMessage = (void (*)(void *, void *))dlsym(RTLD_DEFAULT, "xpc_connection_send_message");
  release = (void (*)(void *))dlsym(RTLD_DEFAULT, "xpc_release");
  typeOf = (void *(*)(void *))dlsym(RTLD_DEFAULT, "xpc_get_type");
  createReply = (void *(*)(void *))dlsym(RTLD_DEFAULT, "xpc_dictionary_create_reply");
  remote = (void *(*)(void *))dlsym(RTLD_DEFAULT, "xpc_dictionary_get_remote_connection");
  connection = dlsym(RTLD_DEFAULT, "_xpc_type_connection");
  dictionary = dlsym(RTLD_DEFAULT, "_xpc_type_dictionary");
  if (!listen || !setHandler || !resume || !sendMessage || !release || !typeOf || !createReply || !remote ||
      !connection || !dictionary) {
    blog("no geod: xpc is missing");
    return;
  }
  void *service = listen("com.apple.geod", 0, 1);  // 1: a listener
  if (!service) return;
  setHandler(service, ^(void *peer) {
    if (typeOf(peer) != connection) return;
    setHandler(peer, ^(void *message) {
      if (typeOf(message) != dictionary) return;
      void *reply = createReply(message);
      if (!reply) return;
      sendMessage(remote(message), reply);
      release(reply);
    });
    resume(peer);
  });
  resume(service);
}

static void watchBacks(void) {
  int token;
  mkfifo(kBack, 0666);
  notify_register_dispatch("ma7moud3ly.ipaengine.back.done", &token, _dispatch_main_q, ^(int t) { (void)t, answerBack('D'); });
  notify_register_dispatch("ma7moud3ly.ipaengine.back.swipe", &token, _dispatch_main_q, ^(int t) { (void)t, answerBack('S'); });
  notify_register_dispatch("ma7moud3ly.ipaengine.back.none", &token, _dispatch_main_q, ^(int t) { (void)t, answerBack('N'); });
}

// Reads kOpen: 'B' is a back, 'A' an answer (readAnswers), '1' to '4' how the phone is held (setHeld), any other
// byte an open. On its own thread. The Android app sees by the FIFO having a reader that ipa-board takes opens.
static void *watchOpens(void *arg) {
  (void)arg;
  mkfifo(kOpen, 0666);
  int fd = open(kOpen, O_RDWR);  // for writing too: a read then waits instead of ending
  if (fd < 0) {
    blog("cannot open %s", kOpen);
    return 0;
  }
  char buf[16];
  ssize_t n;
  while ((n = read(fd, buf, sizeof buf)) > 0)
    for (ssize_t i = 0; i < n; i++) {
      if (buf[i] >= '1' && buf[i] <= '4') onMain(0, setHeld, (void *)(long)(buf[i] - '0'));
      else onMain(0, buf[i] == 'B' ? goBack : buf[i] == 'A' ? readAnswers : openOther, 0);
    }
  blog("no more opens");
  close(fd);
  return 0;
}

// FBProcessManagerObserver. FrontBoard may call it on any queue.
static void didAddProcess(id self, SEL cmd, id manager, id process) {
  (void)self, (void)cmd, (void)manager, (void)process;
}

// arg: the process, retained by didRemoveProcess.
static void processRemoved(void *arg) {
  id process = arg;
  id bundle = M0(id, process, "bundleIdentifier");
  if (process == g_closing) {
    blog("the last app has ended");
    if (g_waiting) openNext();
  } else if (bundle && !g_waiting && M1(BOOL, bundle, "isEqualToString:", id, str(g_ident))) {
    id why = M0(id, M0(id, process, "exitContext"), "description");
    blog("app process removed: %s", why ? M0(const char *, why, "UTF8String") : "?");
    appEnded();
  }
  M0(void, process, "release");
}

static void didRemoveProcess(id self, SEL cmd, id manager, id process) {
  (void)self, (void)cmd, (void)manager;
  M0(id, process, "retain");
  if (!onMain(0, processRemoved, process)) M0(void, process, "release");
}

static void watchProcesses(void) {
  Class cls = allocateClassPair(getClass("NSObject"), "IPABoardProcessObserver", 0);
  if (!cls) return;
  addMethod(cls, selector("processManager:didAddProcess:"), (void *)didAddProcess, "v@:@@");
  addMethod(cls, selector("processManager:didRemoveProcess:"), (void *)didRemoveProcess, "v@:@@");
  registerClassPair(cls);
  static id observer;  // kept: the manager need not retain it
  observer = make("IPABoardProcessObserver");
  id manager = M0(id, getClass("FBProcessManager"), "sharedInstance");
  if (can(manager, "addObserver:")) M1(void, manager, "addObserver:", id, observer);
}

// FrontBoard asks its watchdog policy how much time a process has for a step (a launch, a scene
// update) and ends the process after it: 10 to 20 s for a launch. IPABoardWatchdog is that
// policy: iOS's own, with kLaunchS for the app until it has content.
static id g_policy;  // iOS's own, retained
static id watchdogPolicy(id self, SEL cmd, id process, id event) {
  (void)self, (void)cmd;
  id policy = M2(id, g_policy, "watchdogPolicyForProcess:eventContext:", id, process, id, event);
  id bundle = process && can(process, "bundleIdentifier") ? M0(id, process, "bundleIdentifier") : 0;
  if (!policy || g_drew || !bundle || !M1(BOOL, bundle, "isEqualToString:", id, str(g_ident))) return policy;
  id longer = M0(id, getClass("NSMutableArray"), "array"), all = M0(id, policy, "provisions");
  Class provision = getClass("FBSProcessResourceProvision");
  for (long i = 0, n = all ? M0(long, all, "count") : 0; i < n; i++) {
    id one = M1(id, all, "objectAtIndex:", long, i);
    if (M0(BOOL, one, "isResourceProvision"))
      one = M2(id, provision, "provisionWithResourceType:timeInterval:", long, M0(long, one, "type"), double, kLaunchS);
    if (one) M1(void, longer, "addObject:", id, one);
  }
  return M1(id, getClass("FBSProcessWatchdogPolicy"), "policyWithProvisions:", id, longer);
}

static void watchLaunch(void) {
  id manager = M0(id, getClass("FBProcessManager"), "sharedInstance");
  Class provision = getClass("FBSProcessResourceProvision"), policy = getClass("FBSProcessWatchdogPolicy");
  if (!can(manager, "defaultWatchdogPolicy") || !can(manager, "setDefaultWatchdogPolicy:") ||
      !can(provision, "provisionWithResourceType:timeInterval:") || !can(policy, "policyWithProvisions:"))
    return;
  id own = M0(id, manager, "defaultWatchdogPolicy");
  Class cls = can(own, "watchdogPolicyForProcess:eventContext:")
                  ? allocateClassPair(getClass("NSObject"), "IPABoardWatchdog", 0) : 0;
  if (!cls) {
    blog("no longer launch limit: policy %p", own);
    return;
  }
  addMethod(cls, selector("watchdogPolicyForProcess:eventContext:"), (void *)watchdogPolicy, "@@:@@");
  registerClassPair(cls);
  g_policy = M0(id, own, "retain");
  static id watchdog;  // kept: the manager need not retain it
  M1(void, manager, "setDefaultWatchdogPolicy:", id, watchdog = make("IPABoardWatchdog"));
}

// Gives the app the keyboard's focus once its scene has content: backboardd's rule sends keys to
// the app's process and the scene of that name, and the keyboard arbiter looks for the scene in
// the same chain. Then selects that target, as ClarityBoard does. Made again when the scene's
// process or content changes. arg: unused.
static id g_focus;
static void updateFocus(void *arg) {
  (void)arg;
  id manager = M0(id, getClass("BKSHIDEventDeliveryManager"), "sharedInstance");
  if (!can(manager, "deferEventsMatchingPredicate:toTarget:withReason:")) return;
  id transaction = M1(id, manager, "transactionAssertionWithReason:", id, str("ipa-board"));
  if (g_focus) {
    M0(void, g_focus, "invalidate");
    M0(void, g_focus, "release");
    g_focus = 0;
  }
  id target = 0;
  if (g_scene && M0(BOOL, g_scene, "isValid") && M0(long, g_scene, "contentState") == kContentReady) {
    id process = M0(id, M0(id, g_scene, "clientHandle"), "processHandle");
    int pid = process ? M0(int, process, "pid") : 0;
    id name = M0(id, M0(id, g_scene, "identityToken"), "stringRepresentation");
    id token = name ? M1(id, getClass("BKSHIDEventDeferringToken"), "tokenForString:", id, name) : 0;
    if (pid > 0 && token) {
      target = M2(id, M0(id, getClass("BKSHIDEventDeferringTarget"), "alloc"), "initWithPID:token:", int, pid, id, token);
      id predicate = make("BKSMutableHIDEventDeferringPredicate");
      g_focus = ((id(*)(id, SEL, id, id, id))msgSend)(manager, selector("deferEventsMatchingPredicate:toTarget:withReason:"),
                                                      predicate, target, str("the app"));
      if (g_focus) M0(id, g_focus, "retain");
      M0(void, predicate, "release");
      blog("keys go to pid %d, scene %s: %s", pid, M0(const char *, name, "UTF8String"), g_focus ? "yes" : "no");
    }
  }
  M0(void, transaction, "invalidate");

  static const char kSelect[] = "changeSelectionPath:target:basis:ignoreModalities:";
  if (g_focus && can(manager, kSelect)) {
    id selection = M1(id, getClass("BKSHIDEventDeferringSelectionTarget"), "build:", id,
                      (id)^(id b) { M1(void, b, "setTarget:", id, target); });
    ((void(*)(id, SEL, id, id, id, BOOL))msgSend)(
        manager, selector(kSelect), M0(id, getClass("BKSHIDEventDeferringSelectionPathIdentifier"), "everySelectionPath"),
        selection, M0(id, getClass("BKSHIDEventDeferringChangeBasis"), "ruleOriginatorBasis"), 1);
  }
  if (target) M0(void, target, "release");
}

// Which way up the app is. Orientations have UIInterfaceOrientation's numbers: 1 portrait, 2 upside
// down, 3 and 4 landscape, the phone's top to the left and to the right (UIDeviceOrientation numbers
// the way the phone is held the same). A mask has the bit 1 << n for each. The app turns its own
// picture, as on an iPhone, in a scene that stays portrait. All on the main queue.
enum { kPortrait = 1, kLandscapeRight = 3, kLandscapeLeft = 4 };
enum { kTurnedByApp = 100 };  // UIApplicationSceneInterfaceOrientationMode "legacy", SpringBoard's for iPhone apps
static long g_held = kPortrait;  // how the phone is held, as the Android app said last
static long g_declared;  // the mask in the app's Info.plist
static long g_said;  // the mask of the app's front screen, from ipa-back.dylib; 0 until it has said
static long g_turns;  // the mask kTurns has

// The mask the app's Info.plist declares, portrait where it has none.
static long declaredTurns(void) {
  static const struct { const char *name; long turn; } kNames[] = {
      {"UIInterfaceOrientationPortrait", kPortrait}, {"UIInterfaceOrientationPortraitUpsideDown", 2},
      {"UIInterfaceOrientationLandscapeRight", kLandscapeRight}, {"UIInterfaceOrientationLandscapeLeft", kLandscapeLeft}};
  static const char kProxy[] = "applicationProxyForIdentifier:";
  id proxies = getClass("LSApplicationProxy"), proxy = can(proxies, kProxy) ? M1(id, proxies, kProxy, id, str(g_ident)) : 0;
  id url = proxy && can(proxy, "bundleURL") ? M0(id, proxy, "bundleURL") : 0;
  id bundle = url ? M1(id, getClass("NSBundle"), "bundleWithURL:", id, url) : 0;
  id names = bundle ? M1(id, bundle, "objectForInfoDictionaryKey:", id, str("UISupportedInterfaceOrientations")) : 0;
  long mask = 0;
  if (names && M1(BOOL, names, "isKindOfClass:", id, getClass("NSArray")))
    for (unsigned i = 0; i < sizeof kNames / sizeof *kNames; i++)
      if (M1(BOOL, names, "containsObject:", id, str(kNames[i].name))) mask |= 1L << kNames[i].turn;
  return mask ? mask : 1L << kPortrait;
}

// Writes the mask for the Android app, which turns its window and answers with how the phone is held.
static void writeTurns(long mask) {
  char text[8];
  g_turns = mask;
  format(text, sizeof text, "%02ld\n", mask & 0x1e);  // always as long: a reader never sees half of it
  int fd = open(kTurns, O_WRONLY | O_CREAT, 0644);
  if (fd < 0) return;
  write(fd, text, 3);
  close(fd);
}

// How the app is told the phone is held: as it is, or as the app can be shown, `was` before the others.
static long turnFor(long mask, long was) {
  if (mask >> g_held & 1) return g_held;
  if (was >= kPortrait && was <= kLandscapeLeft && mask >> was & 1) return was;
  return mask >> kPortrait & 1 ? kPortrait : mask >> kLandscapeRight & 1 ? kLandscapeRight
                                         : mask >> kLandscapeLeft & 1 ? kLandscapeLeft : kPortrait;
}

// Tells the scene how the phone is held, and which way up the app has turned.
static void updateTurn(void *arg) {
  (void)arg;
  if (!g_scene || !M0(BOOL, g_scene, "isValid")) return;
  long mask = g_said ? g_said : g_declared;
  id client = M0(id, g_scene, "clientSettings"), settings = M0(id, g_scene, "settings");
  if (mask != g_turns) {
    blog("the app can be shown in %#lx", mask);
    writeTurns(mask);
  }
  static const char kHeld[] = "deviceOrientation", kShown[] = "interfaceOrientation";
  if (!settings || !M1(BOOL, settings, "respondsToSelector:", SEL, selector(kHeld))) return;
  long told = M0(long, settings, kHeld), held = turnFor(mask, told), was = M0(long, settings, kShown);
  long shown = client && M1(BOOL, client, "respondsToSelector:", SEL, selector(kShown)) ? M0(long, client, kShown) : 0;
  if (!shown) shown = was;
  if (held == told && shown == was) return;
  M1(void, g_scene, "performUpdate:", id, (id)^(id s, id transition) {
    (void)transition;
    M1(void, s, "setDeviceOrientation:", long, held);
    M1(void, s, "setInterfaceOrientation:", long, shown);
  });
  blog("held %ld, the app shows %ld", held, shown);
}

// The Android app said how the phone is held.
static void setHeld(void *arg) {
  g_held = (long)arg;
  updateTurn(0);
}

static void watchTurns(void) {
  int token;
  notify_register_dispatch("ma7moud3ly.ipaengine.turns", &token, _dispatch_main_q, ^(int t) {
    unsigned long mask = 0;
    if (notify_get_state(t, &mask) || !(mask & 0x1e)) return;
    g_said = (long)(mask & 0x1e);
    updateTurn(0);
  });
}

// FBSceneObserver, of the app's scene.
static void didUpdateClientSettings(id self, SEL cmd, id scene, id update) {
  (void)self, (void)cmd, (void)update;
  if (scene == g_scene) onMain(0, updateTurn, 0);
}

static void sceneContentStateDidChange(id self, SEL cmd, id scene) {
  (void)self, (void)cmd;
  if (scene == g_scene && M0(long, scene, "contentState") == kContentReady) g_drew = 1;
  onMain(0, updateFocus, 0);
}

static void clientDidConnect(id self, SEL cmd, id scene, id client) {
  (void)self, (void)cmd, (void)scene, (void)client;
  onMain(0, updateFocus, 0);
}

static id sceneObserver(void) {
  static id observer;  // kept: a scene need not retain it
  if (observer) return observer;
  Class cls = allocateClassPair(getClass("NSObject"), "IPABoardSceneObserver", 0);
  if (!cls) return 0;
  addMethod(cls, selector("sceneContentStateDidChange:"), (void *)sceneContentStateDidChange, "v@:@");
  addMethod(cls, selector("scene:clientDidConnect:"), (void *)clientDidConnect, "v@:@@");
  addMethod(cls, selector("scene:didUpdateClientSettings:"), (void *)didUpdateClientSettings, "v@:@@");
  registerClassPair(cls);
  return observer = make("IPABoardSceneObserver");
}

// A copy of the default predicate `which` for keys and the like from `senders`, with one kind of
// event (IOHIDEventType) added to it or taken out.
static id predicateFor(const char *which, id senders, unsigned type, int add) {
  id predicate = M0(id, getClass("BKSMutableHIDEventDiscreteDispatchingPredicate"), which);
  id kinds = M0(id, M0(id, predicate, "descriptors"), "mutableCopy");
  id kind = M1(id, getClass("BKSHIDEventDescriptor"), "descriptorWithEventType:", unsigned, type);
  if (add) M1(void, kinds, "addObject:", id, kind);
  else M1(void, kinds, "removeObject:", id, kind);
  M1(void, predicate, "setDescriptors:", id, kinds);
  M0(void, kinds, "release");
  M1(void, predicate, "setSenderDescriptors:", id, senders);
  return predicate;
}

// As ClarityBoard: orientation and the system's own events go to this process, all other keys to
// where the keyboard's focus is (updateFocus). Then the keyboard arbiter, which runs in
// InputUI: this launches InputUI. Apps wait for its answers before they show the keyboard.
enum { kOrientationEvent = 10, kDigitizerEvent = 11 };
extern char *getenv(const char *);
static void startKeyboard(void) {
  const char *flag = getenv("IPA_KEYBOARD_TRACE");
  if (flag && flag[0] == '1' && !flag[1]) {
    static const char *const events[] = {"ipa.keyboard.hide", "ipa.keyboard.show", "ipa.keyboard.shown",
                                         "ipa.keyboard.hidden", "ipa.keyboard.edit", "ipa.keyboard.end"};
    static unsigned total;
    for (int i = 0; i < 6; ++i) {
      int token;
      notify_register_dispatch(events[i], &token, _dispatch_main_q, ^(int t) {
        (void)t;
        if (total < 128) {
          ++total;
          blog("%s", events[i]);
        }
      });
    }
    blog("keyboard trace enabled");
  }
  static const char kRules[] = "dispatchDiscreteEventsForReason:withRules:";
  id manager = M0(id, getClass("BKSHIDEventDeliveryManager"), "sharedInstance");
  Class rule = getClass("BKSHIDEventDiscreteDispatchingRule"), target = getClass("BKSHIDEventDispatchingTarget");
  Class sender = getClass("BKSHIDEventSenderDescriptor"), display = getClass("BKSHIDEventDisplay");
  if (can(manager, kRules) && rule && target && sender && display) {
    id senders = M0(id, getClass("NSMutableSet"), "set");
    static const char *const kDisplays[] = {"builtinDisplay", "nullDisplay"};
    for (int i = 0; i < 2; i++) {
      id of = M0(id, display, kDisplays[i]);
      id one = M1(id, sender, "build:", id, (id)^(id b) { M1(void, b, "setAssociatedDisplay:", id, of); });
      if (one) M1(void, senders, "addObject:", id, one);
    }
    static const char kRule[] = "ruleForDispatchingDiscreteEventsMatchingPredicate:toTarget:";
    id rules = M0(id, getClass("NSMutableArray"), "array");
    id system = M2(id, rule, kRule, id, predicateFor("defaultSystemPredicate", senders, kOrientationEvent, 1),
                   id, M0(id, target, "systemTarget"));
    id keys = M2(id, rule, kRule, id, predicateFor("defaultFocusPredicate", senders, kDigitizerEvent, 0),
                 id, M0(id, target, "keyboardFocusTarget"));
    if (system) M1(void, rules, "addObject:", id, system);
    if (keys) M1(void, rules, "addObject:", id, keys);
    static id assertion;  // kept: the rules last as long as it does
    assertion = M2(id, manager, kRules, id, str("ipa-board"), id, rules);
    if (assertion) M0(id, assertion, "retain");
  }

  dlopen("/System/Library/PrivateFrameworks/KeyboardArbiter.framework/KeyboardArbiter", RTLD_NOW);
  static const char kLaunch[] = "launchAdvisorWithOmniscientDelegate:sceneDelegate:";
  id host = getClass("_UIKeyboardArbiterHost");
  if (!can(host, kLaunch)) return;
  id arbiter = M2(id, host, kLaunch, id, 0, id, 0);
  blog("keyboard arbiter %p", arbiter);
}

// Takes the ended app's scene off the display. Its next run gets a new one.
static void dropScene(void) {
  if (!g_scene) return;
  M1(void, g_scene, "removeObserver:", id, sceneObserver());
  M1(void, g_binder, "removeScene:", id, g_scene);
  if (M0(BOOL, g_scene, "isValid")) M0(void, g_scene, "invalidate");
  M0(void, g_scene, "release");
  g_scene = 0;
  updateFocus(0);
}

// Says in the main display's layout which app is on the screen. cameracaptured gives the camera
// only to an app that is in it.
static void publishLayout(CGRect frame) {
  id publisher = M0(id, getClass("FBMainDisplayLayoutPublisher"), "sharedInstance");
  id element = M1(id, M0(id, getClass("FBSDisplayLayoutElement"), "alloc"), "initWithIdentifier:", id, str(g_ident));
  if (g_layoutElement) {
    M0(void, g_layoutElement, "invalidate");
    M0(void, g_layoutElement, "release");
    g_layoutElement = 0;
  }
  if (!publisher || !element) {
    blog("no display layout: publisher %p element %p", publisher, element);
    return;
  }
  M1(void, element, "setBundleIdentifier:", id, str(g_ident));
  M1(void, element, "setUIApplicationElement:", BOOL, 1);
  M1(void, element, "setFillsDisplayBounds:", BOOL, 1);
  M1(void, element, "setHasKeyboardFocus:", BOOL, 1);
  M1(void, element, "setLevel:", long, 1);
  M1(void, element, "setFrame:", CGRect, frame);
  M1(void, element, "setReferenceFrame:", CGRect, frame);
  g_layoutElement = M0(id, M1(id, publisher, "addElement:", id, element), "retain");
  M0(void, element, "release");
  M0(void, publisher, "flush");
}

// Creates the app's scene in workspace dev.ipa.board, adds it to a root binder (a root window
// of the display's that shows the scenes added to it, as SpringBoard shows apps) and brings it
// to the foreground with an execution context: FrontBoard launches the app.
static void showApp(void) {
  id process = M1(id, getClass("RBSProcessIdentity"), "identityForEmbeddedApplicationIdentifier:", id, str(g_ident));
  id client = M1(id, getClass("FBSSceneClientIdentity"), "identityForProcessIdentity:", id, process);
  id display = M0(id, getClass("FBDisplayManager"), "mainConfiguration");
  id spec = M0(id, getClass("UIApplicationSceneSpecification"), "specification");
  CGRect frame = M0(CGRect, M0(id, getClass("UIScreen"), "mainScreen"), "bounds");
  if (!process || !client || !display || !spec) {
    blog("app %s: process %p client %p display %p spec %p", g_ident, process, client, display, spec);
    bootDone();
    return;
  }

  dropScene();
  g_drew = 0;
  g_said = 0;
  g_declared = declaredTurns();
  writeTurns(g_declared);
  long turn = turnFor(g_declared, 0);
  if (!g_workspace) {
    g_workspace = M1(id, M0(id, getClass("FBSceneWorkspace"), "alloc"), "initWithIdentifier:", id, str("dev.ipa.board"));
    watchProcesses();
    watchLaunch();
  }
  char name[64];
  format(name, sizeof name, "dev.ipa.board.app.%d", ++g_launches);
  id sceneName = str(name);
  g_scene = M1(id, g_workspace, "createScene:", id, (id)^(id b) {
    M1(void, b, "setIdentifier:", id, sceneName);
    M1(void, b, "setClientIdentity:", id, client);
    M1(void, b, "setSpecification:", id, spec);
    M1(void, b, "configureParameters:", id, (id)^(id p) {
      M1(void, p, "updateSettingsWithBlock:", id, (id)^(id s) {
        if (can(s, "setDisplayConfiguration:")) M1(void, s, "setDisplayConfiguration:", id, display);
        M1(void, s, "setFrame:", CGRect, frame);
        M1(void, s, "setLevel:", double, 1.0);
        M1(void, s, "setInterfaceOrientation:", long, turn);
        if (can(s, "setInterfaceOrientationMode:")) M1(void, s, "setInterfaceOrientationMode:", long, kTurnedByApp);
        if (can(s, "setDeviceOrientation:")) M1(void, s, "setDeviceOrientation:", long, turn);
        M1(void, s, "setForeground:", BOOL, 0);
        if (M1(BOOL, s, "respondsToSelector:", SEL, selector("setStatusBarDisabled:")))
          M1(void, s, "setStatusBarDisabled:", BOOL, 1);
      });
    });
  });
  if (!g_scene) {
    blog("no scene for %s", g_ident);
    bootDone();
    return;
  }
  M0(id, g_scene, "retain");
  if (sceneObserver()) M1(void, g_scene, "addObserver:", id, sceneObserver());

  if (!g_binder)
    g_binder = M2(id, M0(id, getClass("UIRootWindowScenePresentationBinder"), "alloc"),
                  "initWithPriority:displayConfiguration:", long, 0, id, display);
  M1(void, g_binder, "addScene:", id, g_scene);
  publishLayout(frame);

  M1(void, g_scene, "performUpdate:", id, (id)^(id s, id transition) {
    M1(void, s, "setForeground:", BOOL, 1);
    id context = make("FBMutableProcessExecutionContext");
    M1(void, context, "setIdentity:", id, process);
    if (can(transition, "setExecutionContext:")) M1(void, transition, "setExecutionContext:", id, context);
  });
  blog("app %s asked to the foreground", g_ident);
  g_launchedAt = nowMs();
  if (g_watched != g_app) {  // once an app, not once a run
    g_watched = g_app;
    watchContent((void *)g_app);
  }
}

// Rebuilds Launch Services' database from the bundles on disk, as the installer does after it
// removes an app (guest/installer), then deletes kRebuild. On its own thread.
static void *rebuildApps(void *arg) {
  (void)arg;
  void *pool = poolPush ? poolPush() : 0;
  static const char kSel[] = "_LSPrivateRebuildApplicationDatabasesForSystemApps:internal:user:";
  id ws = M0(id, getClass("LSApplicationWorkspace"), "defaultWorkspace");
  if (can(ws, kSel)) {
    BOOL ok = ((BOOL(*)(id, SEL, BOOL, BOOL, BOOL))msgSend)(ws, selector(kSel), 1, 0, 0);
    blog("Launch Services rebuilt after an uninstall: %d", ok);
    if (ok) unlink(kRebuild);
  }
  if (pool) poolPop(pool);
  return 0;
}

// +[IPABoard _newApplicationInitializationContext]: UIKit asks the factory class (Info.plist's
// UIApplicationInitializationContextFactoryClass) for the system app's own context.
static id newInitializationContext(id self, SEL cmd) {
  (void)self, (void)cmd;
  return M0(id, M0(id, getClass("UISApplicationInitializationContext"), "defaultContext"), "mutableCopy");
}

static void uncaught(id exception) {
  id name = M0(id, exception, "name"), reason = M0(id, exception, "reason");
  blog("uncaught exception %s: %s", name ? M0(const char *, name, "UTF8String") : "?",
       reason ? M0(const char *, reason, "UTF8String") : "?");
}

static BOOL didFinishLaunching(id self, SEL cmd, id app, id options) {
  (void)self, (void)cmd, (void)app, (void)options;
  // The display starts in secure mode (the device locked), showing secure windows only.
  void (*setSecureMode)(BOOL) = (void (*)(BOOL))dlsym(RTLD_DEFAULT, "BKSDisplaySetSecureMode");
  if (setSecureMode) setSecureMode(0);
  // The system shell has finished launching: backboardd takes its boot screen away.
  id shell = M0(id, getClass("FBSystemShell"), "sharedInstance");
  if (can(shell, "readyForInteraction")) M0(void, shell, "readyForInteraction");
  blog("ready");
  startKeyboard();
  int marker = open(kRebuild, O_RDONLY);
  if (marker >= 0) {
    close(marker);
    void *thread;
    if (pthread_create(&thread, 0, rebuildApps, 0) != 0) blog("no thread for the rebuild");
  }
  watchBacks();
  watchTurns();
  startAsks();
  startGeo();
  void *opens;
  if (pthread_create(&opens, 0, watchOpens, 0) != 0) blog("no thread for opens");
  // No app chosen yet: iOS runs to install one.
  if (isNone(g_ident)) {
    bootDone();
    return 1;
  }
  showApp();
  return 1;
}

int main(int argc, char **argv) {
  quietLog = getenv("IPA_NO_LOGGING") != 0;
  blog("start");
  if (!bundleID(g_ident, sizeof g_ident)) {
    blog("no app in %s", kConfig);
    return 1;
  }
  dlopen("/System/Library/Frameworks/Foundation.framework/Foundation", RTLD_NOW);
  void *uikit = dlopen("/System/Library/Frameworks/UIKit.framework/UIKit", RTLD_NOW);
  void *fb = dlopen("/System/Library/PrivateFrameworks/FrontBoard.framework/FrontBoard", RTLD_NOW);
  dlopen("/System/Library/PrivateFrameworks/FrontBoardServices.framework/FrontBoardServices", RTLD_NOW);
  dlopen("/System/Library/PrivateFrameworks/RunningBoardServices.framework/RunningBoardServices", RTLD_NOW);
  dlopen("/System/Library/PrivateFrameworks/UIKitServices.framework/UIKitServices", RTLD_NOW);
  dlopen("/System/Library/PrivateFrameworks/BackBoardServices.framework/BackBoardServices", RTLD_NOW);
  void *objc = dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW);
  if (!objc || !uikit || !fb) {
    blog("dlopen failed: objc %p uikit %p frontboard %p", objc, uikit, fb);
    return 1;
  }
  getClass = (id (*)(const char *))dlsym(objc, "objc_getClass");
  selector = (SEL (*)(const char *))dlsym(objc, "sel_registerName");
  msgSend = dlsym(objc, "objc_msgSend");
  allocateClassPair = (Class (*)(Class, const char *, size_t))dlsym(objc, "objc_allocateClassPair");
  registerClassPair = (void (*)(Class))dlsym(objc, "objc_registerClassPair");
  addMethod = (BOOL (*)(Class, SEL, void *, const char *))dlsym(objc, "class_addMethod");
  classOf = (Class (*)(id))dlsym(objc, "object_getClass");
  poolPush = (void *(*)(void))dlsym(objc, "objc_autoreleasePoolPush");
  poolPop = (void (*)(void *))dlsym(objc, "objc_autoreleasePoolPop");
  void (*setUncaught)(void (*)(id)) = (void (*)(void (*)(id)))dlsym(RTLD_DEFAULT, "NSSetUncaughtExceptionHandler");
  if (setUncaught) setUncaught(uncaught);
  id (*shellInitialize)(id) = (id (*)(id))dlsym(fb, "FBSystemShellInitialize");
  int (*appMain)(int, char **, id, id) = (int (*)(int, char **, id, id))dlsym(uikit, "UIApplicationMain");
  if (!getClass || !selector || !msgSend || !allocateClassPair || !registerClassPair || !addMethod ||
      !classOf || !shellInitialize || !appMain) {
    blog("dlsym failed");
    return 1;
  }

  Class base = getClass("UISystemShellApplication");
  Class board = allocateClassPair(base, "IPABoard", 0);
  if (!board) {
    blog("no UISystemShellApplication");
    return 1;
  }
  addMethod(board, selector("application:didFinishLaunchingWithOptions:"), (void *)didFinishLaunching, "B@:@@");
  addMethod(classOf(board), selector("_newApplicationInitializationContext"), (void *)newInitializationContext, "@@:");
  registerClassPair(board);

  // As ClarityBoard: the system shell, and the service apps ask for their initialization
  // context, which may request scenes.
  shellInitialize((id)^(id options) {
    M1(void, options, "setRegisterAdditionalServicesBlock:", id, (id)^{
      id context = M0(id, M0(id, getClass("UISApplicationInitializationContext"), "defaultContext"), "mutableCopy");
      M1(void, context, "setSupportAppSceneRequests:", BOOL, 1);
      id service = M0(id, getClass("UISApplicationSupportService"), "sharedInstance");
      M1(void, service, "setDefaultContext:", id, context);
      M0(void, service, "start");
    });
  });
  blog("shell initialized; app %s", g_ident);
  return appMain(argc, argv, str("IPABoard"), str("IPABoard"));
}
