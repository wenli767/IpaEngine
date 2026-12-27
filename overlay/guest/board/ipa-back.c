// SPDX-License-Identifier: GPL-3.0-or-later
// ipa-back.dylib: Android's back inside an iOS app (docs/ipa-board.md in IpaEngine). ikernel
// inserts it into the app's own process in app mode (guest_env in kernel/proc.cpp).
//
// ipa-board posts the notification kAsk at a back. The library goes back one step and answers:
//   kDone   the app took the back
//   kSwipe  the app takes iOS's own back swipe, from the left edge: Android is to draw one
//   kNone   nothing to go back to: the app shows its first screen
// A step is, in this order: closes the keyboard; cancels an alert; a web view's last page, where
// it takes back swipes; Flutter's popRoute; Compose's back gesture; ends a search; pops a
// navigation controller; dismisses what is presented; any web view's last page.
//
// It also keeps Flutter's drawing in 8-bit colour (infoValue), and says in which orientations the
// app's screen can be shown now (turnsChanged).
//
// No iOS SDK: libSystem alone, UIKit through the Objective-C runtime. All on the main queue but the
// notification itself.

typedef void *id;
typedef void *SEL;
typedef void *Class;
typedef signed char BOOL;

extern int gettimeofday(void *tv, void *tz);
extern void *dlsym(void *handle, const char *symbol);
extern unsigned notify_post(const char *name);
extern unsigned notify_register_dispatch(const char *name, int *token, void *queue, void *handler);
extern unsigned notify_register_check(const char *name, int *token);
extern unsigned notify_set_state(int token, unsigned long state);
extern unsigned long dispatch_time(unsigned long when, long delta);
extern void dispatch_after_f(unsigned long when, void *queue, void *arg, void (*fn)(void *));
extern void *dispatch_get_global_queue(long priority, unsigned long flags);
extern char _dispatch_main_q[];

#define RTLD_DEFAULT ((void *)-2)

static const char kAsk[] = "ma7moud3ly.ipaengine.back";
static const char kDone[] = "ma7moud3ly.ipaengine.back.done";
static const char kSwipe[] = "ma7moud3ly.ipaengine.back.swipe";
static const char kNone[] = "ma7moud3ly.ipaengine.back.none";

static id (*getClass)(const char *);
static SEL (*selector)(const char *);
static void *msgSend;
static id (*instanceMethod)(Class, SEL);
static void *(*setImplementation)(id, void *);
static void *(*implementation)(id);

#define M0(R, o, s) ((R(*)(id, SEL))msgSend)((id)(o), selector(s))
#define M1(R, o, s, T1, a) ((R(*)(id, SEL, T1))msgSend)((id)(o), selector(s), a)
#define M2(R, o, s, T1, a, T2, b) ((R(*)(id, SEL, T1, T2))msgSend)((id)(o), selector(s), a, b)

static int can(id o, const char *s) { return o && M1(BOOL, o, "respondsToSelector:", SEL, selector(s)); }

// Whether o is of the class named cls. A class the app does not have is no one's.
static int is(id o, const char *cls) {
  id c = getClass(cls);
  return o && c && M1(BOOL, o, "isKindOfClass:", id, c);
}

static id get(id o, const char *s) { return can(o, s) ? M0(id, o, s) : 0; }

static long count(id array) { return array ? M0(long, array, "count") : 0; }
static id at(id array, long i) { return M1(id, array, "objectAtIndex:", long, i); }

static BOOL g_keyboard;  // on the screen

// The window that takes the app's input.
static id keyWindow(id app) {
  id scenes = M0(id, M0(id, app, "connectedScenes"), "allObjects"), found = 0;
  for (long i = 0; i < count(scenes); i++) {
    id scene = at(scenes, i);
    if (!is(scene, "UIWindowScene")) continue;
    id w = get(scene, "keyWindow");
    if (w && M0(id, w, "rootViewController")) return w;
    id all = M0(id, scene, "windows");
    for (long j = 0; j < count(all) && !found; j++) {
      w = at(all, j);
      if (!M0(BOOL, w, "isHidden") && M0(double, w, "windowLevel") == 0 && M0(id, w, "rootViewController")) found = w;
    }
  }
  return found;
}

// The view controller presented last over vc, or vc. A search is not one: goNative ends it.
static id topOf(id vc) {
  for (int i = 0; vc && i < 32; i++) {
    id next = M0(id, vc, "presentedViewController");
    if (!next || next == vc || M0(BOOL, next, "isBeingDismissed") || is(next, "UISearchController")) break;
    vc = next;
  }
  return vc;
}

static int shown(id vc) {
  if (!M0(BOOL, vc, "isViewLoaded")) return 0;
  id view = M0(id, vc, "view");
  return M0(id, view, "window") && !M0(BOOL, view, "isHidden");
}

// The first of vc's visible controllers that fits, the innermost first.
static id findController(id vc, int (*fits)(id), int depth) {
  id children = M0(id, vc, "childViewControllers");
  for (long i = count(children); depth < 64 && i-- > 0;) {
    id child = at(children, i);
    id found = shown(child) ? findController(child, fits, depth + 1) : 0;
    if (found) return found;
  }
  return fits(vc) ? vc : 0;
}

// The first of view's visible views that fits, the one in front first.
static id findView(id view, int (*fits)(id), int depth) {
  if (M0(BOOL, view, "isHidden")) return 0;
  id children = M0(id, view, "subviews");
  for (long i = count(children); depth < 128 && i-- > 0;) {
    id found = findView(at(children, i), fits, depth + 1);
    if (found) return found;
  }
  return fits(view) ? view : 0;
}

static int isFlutter(id vc) { return is(vc, "FlutterViewController") && can(vc, "popRoute"); }

static id activeSearch(id nav) {
  id search = get(get(M0(id, nav, "topViewController"), "navigationItem"), "searchController");
  return search && M0(BOOL, search, "isActive") ? search : 0;
}

static int hasBack(id vc) {
  return is(vc, "UINavigationController") && (count(M0(id, vc, "viewControllers")) > 1 || activeSearch(vc));
}

static int isWebWithBack(id view) { return is(view, "WKWebView") && M0(BOOL, view, "canGoBack"); }

static int isSwipedWeb(id view) {
  return isWebWithBack(view) && M0(BOOL, view, "allowsBackForwardNavigationGestures");
}

// Compose Multiplatform turns its recognizer for the left edge on while something in the app
// handles back.
static int hasComposeBack(id view) {
  id all = M0(id, view, "gestureRecognizers");
  for (long i = 0; i < count(all); i++) {
    id g = at(all, i);
    if (is(g, "CMPScreenEdgePanGestureRecognizer") && M0(BOOL, g, "isEnabled") &&
        (M0(unsigned long, g, "edges") & 2 /*UIRectEdgeLeft*/)) return 1;
  }
  return 0;
}

// The alert's cancel button. One without a cancel button stays: it wants an answer.
static void cancelAlert(id alert) {
  id actions = M0(id, alert, "actions");
  for (long i = 0; i < count(actions); i++) {
    id action = at(actions, i);
    if (M0(long, action, "style") != 1 /*UIAlertActionStyleCancel*/) continue;
    if (can(alert, "_dismissAnimated:triggeringAction:")) {
      M2(void, alert, "_dismissAnimated:triggeringAction:", BOOL, 1, id, action);
      return;
    }
    struct { void *isa; int flags, reserved; void (*invoke)(void *, id); } *handler = get(action, "handler");
    M2(void, M0(id, alert, "presentingViewController"), "dismissViewControllerAnimated:completion:", BOOL, 1, id, 0);
    if (handler) handler->invoke(handler, action);
    return;
  }
}

static void pop(id nav) {
  id search = activeSearch(nav);
  if (search) {
    M1(void, search, "setActive:", BOOL, 0);
    return;
  }
  // A screen the app lets nobody leave: no back button, and no swipe.
  id gesture = M0(id, nav, "interactivePopGestureRecognizer");
  id item = M0(id, M0(id, nav, "topViewController"), "navigationItem");
  if (gesture && !M0(BOOL, gesture, "isEnabled") && M0(BOOL, item, "hidesBackButton")) return;
  M1(id, nav, "popViewControllerAnimated:", BOOL, 1);
}

// As a swipe down on a sheet: the app may refuse it, and is told of it.
static void dismiss(id vc) {
  if (M0(BOOL, vc, "isModalInPresentation")) return;
  id presentation = M0(id, vc, "presentationController"), delegate = M0(id, presentation, "delegate");
  if (can(delegate, "presentationControllerShouldDismiss:") &&
      !M1(BOOL, delegate, "presentationControllerShouldDismiss:", id, presentation)) {
    if (can(delegate, "presentationControllerDidAttemptToDismiss:"))
      M1(void, delegate, "presentationControllerDidAttemptToDismiss:", id, presentation);
    return;
  }
  if (can(delegate, "presentationControllerWillDismiss:"))
    M1(void, delegate, "presentationControllerWillDismiss:", id, presentation);
  M2(void, M0(id, vc, "presentingViewController"), "dismissViewControllerAnimated:completion:", BOOL, 1, id, 0);
  if (can(delegate, "presentationControllerDidDismiss:"))
    M1(void, delegate, "presentationControllerDidDismiss:", id, presentation);
}

// UIKit's and SwiftUI's own steps.
static const char *goNative(id root, id top) {
  id nav = findController(top, hasBack, 0);
  if (nav) {
    pop(nav);
    return kDone;
  }
  if (top != root) {
    dismiss(top);
    return kDone;
  }
  id web = findView(M0(id, top, "view"), isWebWithBack, 0);
  if (web) {
    M0(id, web, "goBack");
    return kDone;
  }
  return kNone;
}

// Flutter. popRoute goes to the app's Dart code, which says nothing when it had a route to pop,
// and calls SystemNavigator.pop when it had none. So a back is done when that call has not come
// for kFlutterMs.
enum { kFlutterMs = 400 };
static long g_flutter;  // the back that waits for it, or 0
static void (*g_popSystemNavigator)(id, SEL, BOOL);

static id appWindow(void) {
  id app = M0(id, getClass("UIApplication"), "sharedApplication");
  return app ? keyWindow(app) : 0;
}

static void popSystemNavigator(id self, SEL cmd, BOOL animated) {
  if (!g_flutter) {  // the app's own call
    g_popSystemNavigator(self, cmd, animated);
    return;
  }
  g_flutter = 0;
  id window = appWindow(), root = window ? M0(id, window, "rootViewController") : 0;
  notify_post(root ? goNative(root, topOf(root)) : kNone);
}

static void flutterTook(void *arg) {
  if (g_flutter != (long)arg) return;
  g_flutter = 0;
  notify_post(kDone);
}

static int askFlutter(id vc) {
  if (!g_popSystemNavigator) {
    id c = getClass("FlutterPlatformPlugin");
    id method = c ? instanceMethod(c, selector("popSystemNavigator:")) : 0;
    if (!method) return 0;
    g_popSystemNavigator = (void (*)(id, SEL, BOOL))setImplementation(method, popSystemNavigator);
  }
  static long backs;
  g_flutter = ++backs;
  M0(void, vc, "popRoute");
  dispatch_after_f(dispatch_time(0, kFlutterMs * 1000000L), _dispatch_main_q, (void *)g_flutter, flutterTook);
  return 1;
}

// The answer, or 0 when it comes later.
static const char *goBack(void) {
  id window = appWindow(), root = window ? M0(id, window, "rootViewController") : 0;
  if (!root) return kNone;
  if (g_keyboard && M1(BOOL, window, "endEditing:", BOOL, 1)) {
    g_keyboard = 0;
    return kDone;
  }
  id top = topOf(root);
  if (M0(BOOL, top, "isBeingPresented") || M0(id, top, "transitionCoordinator")) return kDone;  // on its way
  if (is(top, "UIAlertController")) {
    cancelAlert(top);
    return kDone;
  }
  id in = top == root ? window : M0(id, top, "view");
  id web = findView(in, isSwipedWeb, 0);
  if (web) {
    M0(id, web, "goBack");
    return kDone;
  }
  id flutter = findController(top, isFlutter, 0);
  if (flutter && askFlutter(flutter)) return 0;
  if (findView(in, hasComposeBack, 0)) return kSwipe;
  return goNative(root, top);
}

static long nowMs(void) {
  struct { long sec; int usec; } tv;
  gettimeofday(&tv, 0);
  return tv.sec * 1000 + tv.usec / 1000;
}

// arg: when the back was asked for. One that reaches a busy app late is dropped: ipa-board has
// answered it (its kBackMs), and Android has left the app.
enum { kLateMs = 1000 };
static void asked(void *arg) {
  if (nowMs() - (long)arg > kLateMs) return;
  id app = getClass("UIApplication") ? M0(id, getClass("UIApplication"), "sharedApplication") : 0;
  if (!app || M0(long, app, "applicationState") == 2 /*background*/ || g_flutter) return;
  const char *answer = goBack();
  if (answer) notify_post(answer);
}

extern char *getenv(const char *);
static int traceKeyboard;
static unsigned keyEvents;

static void observe(const char *name, BOOL shows) {
  id center = M0(id, getClass("NSNotificationCenter"), "defaultCenter");
  id text = M1(id, getClass("NSString"), "stringWithUTF8String:", const char *, name);
  ((id(*)(id, SEL, id, id, id, id))msgSend)(center, selector("addObserverForName:object:queue:usingBlock:"), text, 0, 0,
                                            (id)^(id note) {
    (void)note;
    if (shows < 2) g_keyboard = shows;
    if (traceKeyboard && keyEvents < 64) {
      ++keyEvents;
      const char *const events[] = {"ipa.keyboard.hide", "ipa.keyboard.show", "ipa.keyboard.shown",
                                    "ipa.keyboard.hidden", "ipa.keyboard.edit", "ipa.keyboard.end"};
      notify_post(events[(int)shows]);
    }
  });
}

// On the main queue, once the app runs.
// The state of kTurns: the mask of UIInterfaceOrientation's the app's front screen supports. UIKit
// tells the system app only of an app whose picture the system turns; this one turns its own. arg: unused.
static const char kTurns[] = "ma7moud3ly.ipaengine.turns";
static void sayTurns(void *arg) {
  (void)arg;
  static int token;
  static unsigned long said;
  id app = M0(id, getClass("UIApplication"), "sharedApplication"), window = app ? keyWindow(app) : 0;
  id scene = window ? M0(id, window, "windowScene") : 0;
  if (!can(scene, "_currentlySupportedInterfaceOrientations")) return;
  unsigned long mask = M0(unsigned long, scene, "_currentlySupportedInterfaceOrientations");
  if (!mask || mask == said || (!said && notify_register_check(kTurns, &token))) return;
  said = mask;
  notify_set_state(token, mask);
  notify_post(kTurns);
}

// -[UIWindow _updateOrientationPreferencesAnimated:], which UIKit calls when a screen comes or
// goes or changes what it supports: at once, and when an animation has ended.
static void (*g_updateTurns)(id, SEL, BOOL);
static void turnsChanged(id self, SEL cmd, BOOL animated) {
  g_updateTurns(self, cmd, animated);
  dispatch_after_f(dispatch_time(0, 20 * 1000000L), _dispatch_main_q, 0, sayTurns);
  dispatch_after_f(dispatch_time(0, 700 * 1000000L), _dispatch_main_q, 0, sayTurns);
}

static void start(void *arg) {
  (void)arg;
  if (!getClass("UIApplication") || !getClass("NSNotificationCenter")) return;
  const char *flag = getenv("IPA_KEYBOARD_TRACE");
  traceKeyboard = flag && flag[0] == '1' && !flag[1];
  if (traceKeyboard) {
    observe("UIKeyboardDidShowNotification", 2);
    observe("UIKeyboardDidHideNotification", 3);
    observe("UITextFieldTextDidBeginEditingNotification", 4);
    observe("UITextFieldTextDidEndEditingNotification", 5);
  }
  observe("UIKeyboardWillShowNotification", 1);
  observe("UIKeyboardWillHideNotification", 0);
  id window = getClass("UIWindow");
  id method = window ? instanceMethod(window, selector("_updateOrientationPreferencesAnimated:")) : 0;
  if (method) {
    g_updateTurns = (void (*)(id, SEL, BOOL))implementation(method);
    setImplementation(method, turnsChanged);
  }
  dispatch_after_f(dispatch_time(0, 700 * 1000000L), _dispatch_main_q, 0, sayTurns);
  int token;
  notify_register_dispatch(kAsk, &token, dispatch_get_global_queue(0, 0), ^(int t) {
    (void)t, dispatch_after_f(dispatch_time(0, 0), _dispatch_main_q, (void *)nowMs(), asked);
  });
}

static id (*g_infoValue)(id, SEL, id);

static int same(const char *a, const char *b) {
  while (*a && *a == *b) ++a, ++b;
  return *a == *b;
}

// -[NSBundle objectForInfoDictionaryKey:]: Flutter draws in 8-bit colour, as the screen is, unless
// the app's own Info.plist chooses. Wide colour takes twice the memory for each pixel.
static id infoValue(id self, SEL cmd, id key) {
  id value = g_infoValue(self, cmd, key);
  if (value || !key) return value;
  const char *name = M0(const char *, key, "UTF8String");
  if (!name || !same(name, "FLTEnableWideGamut")) return 0;
  return M1(id, getClass("NSNumber"), "numberWithBool:", BOOL, 0);
}

__attribute__((constructor)) static void load(void) {
  getClass = (id (*)(const char *))dlsym(RTLD_DEFAULT, "objc_getClass");
  selector = (SEL (*)(const char *))dlsym(RTLD_DEFAULT, "sel_registerName");
  msgSend = dlsym(RTLD_DEFAULT, "objc_msgSend");
  instanceMethod = (id (*)(Class, SEL))dlsym(RTLD_DEFAULT, "class_getInstanceMethod");
  setImplementation = (void *(*)(id, void *))dlsym(RTLD_DEFAULT, "method_setImplementation");
  implementation = (void *(*)(id))dlsym(RTLD_DEFAULT, "method_getImplementation");
  if (!getClass || !selector || !msgSend || !instanceMethod || !setImplementation || !implementation) return;
  // Before the app's own code: Flutter reads the key as it starts.
  id bundle = getClass("NSBundle");
  id method = bundle ? instanceMethod(bundle, selector("objectForInfoDictionaryKey:")) : 0;
  if (method) {
    g_infoValue = (id (*)(id, SEL, id))implementation(method);
    setImplementation(method, infoValue);
  }
  dispatch_after_f(dispatch_time(0, 0), _dispatch_main_q, 0, start);
}
