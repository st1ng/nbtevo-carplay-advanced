/* altscreen.h — part of libcppinch.so (included at the end of pinch.c): a probe for CarPlay's alternate screen, test switch alt_screen.
 *
 * Does an iPhone ask this receiver for CarPlay's alternate screen, the instrument-cluster map (CarPlay Developer Guide: iOS 15.4 or
 * later, navigation apps that declare CPSupportsInstrumentClusterNavigationScene)? Connectivity's receiver (libconn_carplay.so, AirPlay
 * 280.33.8 in every NBT Evo ID6 image) announces one display and takes only the stream types 100..102 and 110: the switch in
 * AirPlayReceiverSessionSetup sends every other type, the alternate screen 111 among them, to "Unsupported stream type". A receiver
 * that has the feature announces a second display (type 111, with view areas) and the feature names; this probe does that and logs
 * what the iPhone asks for. It does not take the second stream: a SETUP for type 111 still goes to the stock code, which refuses it.
 *
 * Switch file alt_screen in the plugin's settings folder: "[width] [height] [extendedFeatures 0|1|2] [main type 0|1]
 * [stream 111: 0 to the stock code, 1 refused, 2 taken] [MB kept of a taken stream, 1..32, default 4] [show 0|1|2] [dpi]
 * [maxFPS 1..60, 0 default] [map appearance 0..9]" (9th: the display entry's maxFPS, 10 cut the stream to ~10 fps in the car;
 * 10th: mapAppearanceMode / -Setting, 1 and 2 changed nothing in the car, 2026-12-09)
 * Seventh number, show (default 1 when the fifth number is 2, else 0): 1 asks the iPhone to draw its cluster map on the
 * alternate display, as LIVI's receiver does (native/crates/livi-cp stack/events.rs activate_cluster_stream): once stream 111
 * is taken AND the main screen 110 is set up in the same session (either order), a thread of ours waits 0.5 s and sends on the
 * event channel
 *   {type: "showUI", params: {uuid: <the alternate display's uuid>, url: <url>}}, then {type: "forceKeyFrame", params: {uuid}}
 * through the library's own AirPlayReceiverSessionSendCommand(session, request, completion, context) (car 1703 copy: RequestUI
 * builds {type requestUI, params {url}} and calls it so; ForceKeyFrame(session, completion, context) sends {type forceKeyFrame}
 * without a uuid, so it is not used). showUI not ready yet (-6709 / -6735, below): both again 1 s later, for up to 10 s; another
 * failed send or no new keyframe on stream 111 within 3 s: a try, both again (1 s later after a failure); three tries at most.
 * Not from the SETUP hook: SendCommand returns kStateErr (-6709) until AirPlayReceiverSessionStart has run, kUnsupportedErr
 * (-6735) without the event connection, and otherwise waits (dispatch_sync_f) on the session's
 * "AirPlayReceiverSessionEventQueue", which would hold the RTSP queue with its SETUP response unsent; never from a completion
 * (that runs on the event queue itself: a deadlock). The thread holds a CFRetain on the session while it runs (as SendCommand
 * itself does while a command is pending), at most ~20 s, and stops at a TEARDOWN of the session or of stream 110 / 111.
 * 2: the same, and initialURL (the URL) in the alternate display's entry. 0: neither. URL: the first word of the switch file
 * alt_screen_url, else maps:/car/instrumentcluster/map (LIVI's CLUSTER_MAP_URL).
 * Stream 111 taken (fifth number 2): the SETUP is answered with our own TCP port ({streams: [{type 111, dataPort}]}); a thread
 * of ours accepts the iPhone's connection and keeps the first MB it sends (sixth number, default 4) in /dev/shmem/altscreen.raw (as it comes, still
 * encrypted), and the stream's key, derived like the stock code's for 110 (PairingSessionDeriveKey, "DataStream-Salt<id>",
 * "DataStream-Output-Encryption-Key", 32 bytes), in /dev/shmem/altscreen.key (key, then the id as decimal text), to decrypt
 * on the computer. PairingSessionDeriveKey is interposed only to learn the pairing session and log each derivation's salt
 * and info (never a key). Sockets come from libsocket.so.3 by dlsym; nothing runs on Connectivity's own threads but the SETUP.
 * (defaults 640 480 0 1; the guide's basic cluster configuration is 640 x 480). Read once, at the first call. Without it, every hook
 * only calls the original.
 *   AirPlayReceiverSessionPlatformCopyProperty  logs the property names asked for; for "displays", a new array: the main display
 *                     (a copy, with "type" 110 when the fourth number is 1) and an alternate one: type 111, its own uuid, the size,
 *                     30 frames a second, no input features, one view area of the whole size with a safe area of the same size
 *   AirPlayCopyServerInfo   the /info answer: logs its features, sourceVersion and extendedFeatures; with the third number 1 adds
 *                     "altScreen" and "viewAreas" to extendedFeatures
 *   AirPlayReceiverSessionSetup  logs the stream types of each SETUP and the result
 *   AirPlayReceiverSessionTearDown  (session, request, reason, out done): logs the reason and the request (why a session ends)
 *   AirPlayReceiverSessionControl   (session, flags, command, qualifier, params, out params): logs the command, its parameters,
 *                     the result and what it hands back
 * Third number 2 (LIVI's receiver, github.com/f-io/LIVI native/crates/livi-cp: info.rs, stack/setup.rs): extendedFeatures as they
 * are; the alternate display with LIVI's keys (features 10, primaryInputDevice 3, cornerMasks, adjacentViewAreas, appearance
 * modes, view-area flags, 60 frames); /info gets displayPanels (Center_Display, Cluster_Display with "showsInstruments"); the
 * session SETUP response gets enabledFeatures [viewAreas, altScreen]. Car 2026-11-30 with 1: the iPhone (it lists altScreen and
 * viewAreas itself) tore the session down ~40 ms after /info, reason 0, empty request.
 * Deeper log (2026-11-30, after the car refused every announcement): each line carries the milliseconds since the probe started;
 * every property answer, the whole /info dictionary, the displays array as sent, each SETUP request and response, every teardown
 * and control call are written out in full as text (dictionaries, arrays, numbers, strings, booleans; data as its length only),
 * split into lines of at most 200 characters. Both functions take only register arguments (checked: TearDown reads nothing from
 * the stack, Control two stack words, passed through as declared), and libconn_carplay.so calls them through its PLT.
 * The three are libconn_carplay.so's own exported functions, which it calls through its PLT, so they are interposed like the HID
 * functions above (signatures as in Apple's CarPlay communication plug-in; checked against the disassembly of 007_051_002). The CF
 * functions are libconn_carplay.so's own CFLite (kCFL... callbacks), looked up once. Anything missing: the original only.
 * Log: /dev/shmem/cppinch.log, lines "altscreen: ...". */

#define AS_UTF8      0x08000100u /* kCFStringEncodingUTF8 */
#define AS_TYPE_MAIN 110
#define AS_TYPE_ALT  111
#define AS_UUID      "4c50a7e2-91d3-4f0b-8e6a-2b7d5c19f304" /* made up for this probe */
#define AS_UUID2     "4c50a7e2-91d3-4f0b-8e6a-2b7d5c19f305" /* the second alternate display (alt_screen2), made up too */
#define AS_MAP_URL   "maps:/car/instrumentcluster/map"      /* LIVI's CLUSTER_MAP_URL */

typedef void *(*as_prop_fn)(void *, u32, void *, void *, int *);
typedef void *(*as_info_fn)(void *, void *, void *, int *);
typedef int (*as_setup_fn)(void *, void *, void **);
typedef void (*as_teardown_fn)(void *, void *, int, u8 *);
typedef int (*as_control_fn)(void *, u32, void *, void *, void *, void **);

struct as_cf {
  void *(*str)(void *, const char *, u32);
  int (*cstr)(void *, char *, long, u32);
  u32 (*type_of)(const void *);
  u32 (*array_type)(void);
  u32 (*dict_type)(void);
  long (*count)(const void *);
  void *(*at)(const void *, long);
  void *(*array_new)(void *, long, const void *);
  void (*append)(void *, const void *);
  void *(*dict_new)(void *, long, const void *, const void *);
  void *(*dict_copy)(void *, long, const void *);
  void *(*get)(const void *, const void *);
  void (*set)(void *, const void *, const void *);
  int (*set_int)(void *, const void *, long long);
  long long (*get_int)(const void *, const void *, int *);
  void (*release)(const void *);
  const void *array_cb, *key_cb, *val_cb;
  /* for the dump only; any of them missing: that kind is written as its type id */
  long (*dict_count)(const void *);
  void (*dict_kv)(const void *, const void **, const void **);
  u32 (*num_type)(void);
  int (*num_value)(const void *, int, void *);
  u32 (*str_type)(void);
  u32 (*bool_type)(void);
  int (*bool_value)(const void *);
  u32 (*data_type)(void);
  long (*data_len)(const void *);
  const void *yes, *no; /* *kCFLBooleanTrue / *kCFLBooleanFalse (4-byte pointer variables in libconn_carplay.so) */
};
static struct as_cf g_cf;
static volatile int g_as_state; /* 0 not read, 1 off, 2 on */
static int g_as_w = 640, g_as_h = 480, g_as_ext, g_as_main_type = 1, g_as_refuse, g_as_keep_mb = 4, g_as_lines;
static int g_as_pip;  /* switch file pip: a taken stream 111 also feeds the G30 PiP player (libcppip.so) */
static int g_as_hudvideo; /* switch file hud_video: the same player draws the stream on the F54 HUD (hudvideo.h) */
static int g_as_show; /* seventh number: 0 nothing, 1 showUI + forceKeyFrame, 2 also initialURL in the display entry */
static char g_as_url[160] = AS_MAP_URL;
static int g_as_dpi = 200; /* eighth number: the cluster display's dots an inch (widthPhysical / heightPhysical) */
static int g_as_fps = 0;   /* ninth number: maxFPS of the display entry, 1..60; 0 = the default (60 with extendedFeatures 2, else 30) */
static int g_as_map_app = -1; /* tenth number: mapAppearanceMode and mapAppearanceSetting (extendedFeatures 2), 0..9; -1 = 0 */
static int g_as_url_live; /* switch file alt_screen_url_live: after showUI, alt_screen_url is read every second and a new URL sent */
static u32 g_as_t0;
static int g_as_t0_set;

void *AirPlayReceiverSessionPlatformCopyProperty(void *, u32, void *, void *, int *);
void *AirPlayCopyServerInfo(void *, void *, void *, int *);
int AirPlayReceiverSessionSetup(void *, void *, void **);
void AirPlayReceiverSessionTearDown(void *, void *, int, u8 *);
int AirPlayReceiverSessionControl(void *, u32, void *, void *, void *, void **);

static void *as_original(const char *name, void *self) {
  void *h = dlopen("libconn_carplay.so", 2);
  void *f = h ? dlsym(h, name) : 0;
  if (f == self) {
    log_text("altscreen: dlsym returned our own function: hook disabled");
    return 0;
  }
  return f;
}

static int as_cf_load(void) {
  void *h = dlopen("libconn_carplay.so", 2);
  if (!h)
    return 0;
  void **p[] = { (void **)&g_cf.str,       (void **)&g_cf.cstr,     (void **)&g_cf.type_of,   (void **)&g_cf.array_type,
                 (void **)&g_cf.dict_type, (void **)&g_cf.count,    (void **)&g_cf.at,        (void **)&g_cf.array_new,
                 (void **)&g_cf.append,    (void **)&g_cf.dict_new, (void **)&g_cf.dict_copy, (void **)&g_cf.get,
                 (void **)&g_cf.set,       (void **)&g_cf.set_int,  (void **)&g_cf.get_int,   (void **)&g_cf.release,
                 (void **)&g_cf.array_cb,  (void **)&g_cf.key_cb,   (void **)&g_cf.val_cb };
  static const char *const n[] = { "CFStringCreateWithCString",
                                   "CFStringGetCString",
                                   "CFGetTypeID",
                                   "CFArrayGetTypeID",
                                   "CFDictionaryGetTypeID",
                                   "CFArrayGetCount",
                                   "CFArrayGetValueAtIndex",
                                   "CFArrayCreateMutable",
                                   "CFArrayAppendValue",
                                   "CFDictionaryCreateMutable",
                                   "CFDictionaryCreateMutableCopy",
                                   "CFDictionaryGetValue",
                                   "CFDictionarySetValue",
                                   "CFDictionarySetInt64",
                                   "CFDictionaryGetInt64",
                                   "CFRelease",
                                   "kCFLArrayCallBacksCFLTypes",
                                   "kCFLDictionaryKeyCallBacksCFLTypes",
                                   "kCFLDictionaryValueCallBacksCFLTypes" };
  for (u32 i = 0; i < sizeof n / sizeof n[0]; i++) {
    *p[i] = dlsym(h, n[i]);
    if (!*p[i]) {
      char b[96];
      snprintf(b, sizeof b, "altscreen: %s not found: probe off", n[i]);
      log_text(b);
      return 0;
    }
  }
  void **q[] = { (void **)&g_cf.dict_count, (void **)&g_cf.dict_kv,   (void **)&g_cf.num_type,
                 (void **)&g_cf.num_value,  (void **)&g_cf.str_type,  (void **)&g_cf.bool_type,
                 (void **)&g_cf.bool_value, (void **)&g_cf.data_type, (void **)&g_cf.data_len };
  static const char *const m[] = { "CFDictionaryGetCount", "CFDictionaryGetKeysAndValues", "CFNumberGetTypeID", "CFNumberGetValue",
                                   "CFStringGetTypeID",    "CFBooleanGetTypeID",           "CFBooleanGetValue", "CFDataGetTypeID",
                                   "CFDataGetLength" };
  void *const *bt = (void *const *)dlsym(h, "kCFLBooleanTrue"), *const *bf = (void *const *)dlsym(h, "kCFLBooleanFalse");
  g_cf.yes = bt ? *bt : 0;
  g_cf.no = bf ? *bf : 0;
  for (u32 i = 0; i < sizeof m / sizeof m[0]; i++)
    if (!(*q[i] = dlsym(h, m[i]))) {
      char b[96];
      snprintf(b, sizeof b, "altscreen: %s not found: that kind is dumped as its type id", m[i]);
      log_text(b);
    }
  return 1;
}

/* a switch file's first word (printable, no spaces) into out (cap bytes); 1 if there was one */
static int as_word_file(const char *name, char *out, unsigned long cap) {
  static const char *const dirs[2] = { "/var/opt/hmi/data/rw/carplaymenu/", "/fs/sda1/opt/hmi/data/ID5/carplaymenu/" };
  for (int i = 0; i < 2; i++) {
    char p[128], b[sizeof g_as_url];
    if (cap > sizeof b)
      cap = sizeof b;
    snprintf(p, sizeof p, "%s%s", dirs[i], name);
    int fd = open(p, 0);
    if (fd < 0)
      continue;
    long n = read(fd, b, (long)cap - 1);
    close(fd);
    long a = 0, e;
    while (a < n && (b[a] == ' ' || b[a] == '\t' || b[a] == '\r' || b[a] == '\n'))
      a++;
    for (e = a; e < n && b[e] > ' ' && b[e] < 127;)
      e++;
    if (e > a) {
      memcpy(out, b + a, (unsigned long)(e - a));
      out[e - a] = 0;
      return 1;
    }
    return 0;
  }
  return 0;
}
/* the switch file alt_screen_url: its first word into out (sizeof g_as_url); 1 if there was one */
static int as_url_file(char *out) {
  return as_word_file("alt_screen_url", out, sizeof g_as_url);
}
/* the switch file alt_screen_url into g_as_url; absent or empty: the default stays */
static void as_read_url(void) {
  char b[sizeof g_as_url];
  if (as_url_file(b))
    memcpy(g_as_url, b, sizeof b);
}

/* the switch, once: 1 off, 2 on */
static int as_on(void) {
  if (g_as_state)
    return g_as_state == 2;
  int st = 1;
  if (flag_set("alt_screen")) {
    int v[10];
    int k = switch_numsn("alt_screen", v, 10);
    if (k >= 2 && v[0] >= 64 && v[0] <= 3840 && v[1] >= 16 && v[1] <= 2160) { /* 16: strips like the 6WB cluster's 305 x 44 */
      g_as_w = v[0];
      g_as_h = v[1];
    }
    if (k >= 3)
      g_as_ext = v[2] >= 0 && v[2] <= 2 ? v[2] : 0;
    if (k >= 4)
      g_as_main_type = v[3] == 1;
    if (k >= 5)
      g_as_refuse = v[4] >= 0 && v[4] <= 2 ? v[4] : 0;
    g_as_pip = flag_set("pip");
    g_as_hudvideo = flag_set("hud_video");
    if (k >= 6 && v[5] >= 1 && v[5] <= 32)
      g_as_keep_mb = v[5];
    g_as_show = k >= 7 ? (v[6] <= 2 ? v[6] : 0) : g_as_refuse == 2;
    if (k >= 8 && v[7] >= 20 && v[7] <= 1000)
      g_as_dpi = v[7];
    if (k >= 9 && v[8] >= 0 && v[8] <= 60)
      g_as_fps = v[8];
    if (k >= 10 && v[9] >= 0 && v[9] <= 9)
      g_as_map_app = v[9];
    if (g_as_show)
      as_read_url();
    g_as_url_live = g_as_show && flag_set("alt_screen_url_live");
    if (as_cf_load())
      st = 2;
    char b[360];
    snprintf(b, sizeof b,
             "altscreen: probe %s: alternate display %dx%d, extendedFeatures %d, main type %d, stream 111 %d, keep %d MB, show %d%s%s, "
             "%d dpi%s, maxFPS %d, map appearance %d",
             st == 2 ? "on" : "off", g_as_w, g_as_h, g_as_ext, g_as_main_type, g_as_refuse, g_as_keep_mb, g_as_show,
             g_as_show ? " " : "", g_as_show ? g_as_url : "", g_as_dpi, g_as_url_live ? ", URL live" : "",
             g_as_fps ? g_as_fps : g_as_ext == 2 ? 60 : 30, g_as_map_app < 0 ? 0 : g_as_map_app);
    log_text(b);
  }
  g_as_state = st;
  return st == 2;
}

static int as_due(void) { /* at most 4000 lines a Connectivity run (a summary line counts twice) */
  return g_as_lines++ < 4000;
}

/* "altscreen: +<ms> <text>", long text split into lines of 200 characters ("... +" at the end of a cut line) */
static void as_log(const char *s) {
  if (!g_as_t0_set) {
    g_as_t0 = now_ms();
    g_as_t0_set = 1;
  }
  u32 n = 0;
  while (s[n])
    n++;
  u32 at = 0;
  do {
    if (!as_due())
      return;
    char b[260];
    u32 k = n - at > 200 ? 200 : n - at;
    int h = snprintf(b, sizeof b, "altscreen: +%u %s", now_ms() - g_as_t0, at ? "  " : "");
    memcpy(b + h, s + at, k);
    b[h + k] = 0;
    if (at + k < n && h + k + 2 < sizeof b) {
      b[h + k] = ' ';
      b[h + k + 1] = '+';
      b[h + k + 2] = 0;
    }
    log_text(b);
    at += k;
  } while (at < n);
}

static int as_is(const void *o, u32 type);
static const char *as_text(const void *s, char *b, long n);
static int as_eq(const char *a, const char *b);
static int as_zoom_wanted(void);
static void as_zoom_uuid(const void *displays);

/* a CF object as text into o (cap bytes), depth-limited; strings quoted, data as its length */
struct as_out {
  char *b;
  u32 n, cap;
};
static void as_put(struct as_out *o, const char *s) {
  while (*s && o->n + 1 < o->cap)
    o->b[o->n++] = *s++;
  o->b[o->n] = 0;
}
static void as_dump(struct as_out *o, const void *v, int depth) {
  char t[160];
  if (!v) {
    as_put(o, "null");
    return;
  }
  u32 ty = g_cf.type_of(v);
  if (g_cf.str_type && ty == g_cf.str_type()) {
    as_put(o, "\"");
    as_put(o, as_text(v, t, sizeof t));
    as_put(o, "\"");
  } else if (g_cf.num_type && g_cf.num_value && ty == g_cf.num_type()) {
    long long x = 0;
    g_cf.num_value(v, 4 /* kCFNumberSInt64Type */, &x);
    if (x >= -2147483647LL && x <= 2147483647LL)
      snprintf(t, sizeof t, "%d", (int)x);
    else
      snprintf(t, sizeof t, "0x%08x%08x", (u32)(x >> 32), (u32)x);
    as_put(o, t);
  } else if (g_cf.bool_type && g_cf.bool_value && ty == g_cf.bool_type()) {
    as_put(o, g_cf.bool_value(v) ? "true" : "false");
  } else if (g_cf.data_type && g_cf.data_len && ty == g_cf.data_type()) {
    snprintf(t, sizeof t, "<data %d>", (int)g_cf.data_len(v));
    as_put(o, t);
  } else if (ty == g_cf.array_type()) {
    long c = g_cf.count(v);
    if (depth >= 5) {
      snprintf(t, sizeof t, "[%d items]", (int)c);
      as_put(o, t);
      return;
    }
    as_put(o, "[");
    for (long i = 0; i < c && i < 32; i++) {
      if (i)
        as_put(o, ", ");
      as_dump(o, g_cf.at(v, i), depth + 1);
    }
    as_put(o, c > 32 ? ", ...]" : "]");
  } else if (ty == g_cf.dict_type() && g_cf.dict_count && g_cf.dict_kv) {
    long c = g_cf.dict_count(v);
    if (depth >= 5 || c > 48) {
      snprintf(t, sizeof t, "{%d keys}", (int)c);
      as_put(o, t);
      return;
    }
    const void *ks[48], *vs[48];
    g_cf.dict_kv(v, ks, vs);
    as_put(o, "{");
    for (long i = 0; i < c; i++) {
      if (i)
        as_put(o, ", ");
      as_put(o, g_cf.str_type && as_is(ks[i], g_cf.str_type()) ? as_text(ks[i], t, sizeof t) : "?");
      as_put(o, ": ");
      as_dump(o, vs[i], depth + 1);
    }
    as_put(o, "}");
  } else {
    snprintf(t, sizeof t, "<type %u>", ty);
    as_put(o, t);
  }
}
/* "<head> <object as text>" into the log, built in buf */
static void as_log_obj_in(char *buf, u32 cap, const char *head, const void *v) {
  struct as_out o = { buf, 0, cap };
  as_put(&o, head);
  as_put(&o, " ");
  as_dump(&o, v, 0);
  as_log(buf);
}
static void as_log_obj(const char *head, const void *v) {
  static char buf[6000]; /* Connectivity calls these from one RTSP thread at a time; a race only garbles a log line */
  as_log_obj_in(buf, sizeof buf, head, v);
}

static void as_set_int(void *d, const char *key, long long v) {
  void *k = g_cf.str(0, key, AS_UTF8);
  if (!k)
    return;
  g_cf.set_int(d, k, v);
  g_cf.release(k);
}
static void as_set(void *d, const char *key, const void *v) {
  void *k = g_cf.str(0, key, AS_UTF8);
  if (!k || !v) {
    if (k)
      g_cf.release(k);
    return;
  }
  g_cf.set(d, k, v);
  g_cf.release(k);
}
static const void *as_get(const void *d, const char *key) {
  void *k = g_cf.str(0, key, AS_UTF8);
  if (!k)
    return 0;
  const void *v = g_cf.get(d, k);
  g_cf.release(k);
  return v;
}
static long long as_get_int(const void *d, const char *key, int *err) {
  void *k = g_cf.str(0, key, AS_UTF8);
  if (!k) {
    *err = -1;
    return 0;
  }
  long long v = g_cf.get_int(d, k, err);
  g_cf.release(k);
  return v;
}
static int as_is(const void *o, u32 type) {
  return o && g_cf.type_of(o) == type;
}
/* a string object as C text ("?" if it is none) */
static const char *as_text(const void *s, char *b, long n) {
  if (!s || !g_cf.cstr((void *)s, b, n, AS_UTF8))
    snprintf(b, n, "?");
  return b;
}

/* {widthPixels, heightPixels, originXPixels, originYPixels} */
static void *as_rect(int w, int h, int x, int y) {
  void *r = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  if (!r)
    return 0;
  as_set_int(r, "widthPixels", w);
  as_set_int(r, "heightPixels", h);
  as_set_int(r, "originXPixels", x);
  as_set_int(r, "originYPixels", y);
  return r;
}

/* the main alternate display; as_alt_display_of: any size and uuid (alt_screen2's second one) */
static void *as_alt_display_of(const char *uuid, int w, int h);
static void *as_alt_display(void) {
  return as_alt_display_of(AS_UUID, g_as_w, g_as_h);
}
/* "Force HUD black" on: the user's switch hud_black, or hud_black_forced, which the menu writes while Guidance in HUD runs in
   Apple Maps or Waze mode (their grey card and black bar need the dark appearance to be cut out of the picture) */
static int as_black_on(void) {
  return flag_set("hud_black") || flag_set("hud_black_forced");
}

static void *as_alt_display_of(const char *uuid, int w, int h) {
  void *d = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  if (!d)
    return 0;
  void *u = g_cf.str(0, uuid, AS_UTF8);
  as_set(d, "uuid", u);
  if (u)
    g_cf.release(u);
  as_set_int(d, "type", AS_TYPE_ALT);
  as_set_int(d, "widthPixels", w);
  as_set_int(d, "heightPixels", h);
  as_set_int(d, "widthPhysical", udiv((u32)w * 254u, (u32)g_as_dpi * 10u)); /* g_as_dpi dots an inch, in mm */
  as_set_int(d, "heightPhysical", udiv((u32)h * 254u, (u32)g_as_dpi * 10u));
  as_set_int(d, "maxFPS", g_as_fps ? g_as_fps : g_as_ext == 2 ? 60 : 30);
  as_set_int(d, "features", g_as_ext == 2 ? 10 : 0); /* LIVI: high-fidelity touch 0x08 | knobs 0x02 */
  if (g_as_ext == 2) {
    as_set_int(d, "primaryInputDevice", 3); /* knobs */
    as_set(d, "cornerMasks", g_cf.no);
    void *adj = g_cf.array_new(0, 0, g_cf.array_cb);
    as_set(d, "adjacentViewAreas", adj);
    if (adj)
      g_cf.release(adj);
    /* "Force HUD black" (hud_black): dark (mode 1), always (setting 2) from the start, as LIVI's info.rs describes a dark cluster;
       as_black sends the same as commands after showUI */
    int black = as_black_on();
    as_set_int(d, "uiAppearanceMode", black);
    as_set_int(d, "uiAppearanceSetting", black ? 2 : 0);
    as_set_int(d, "mapAppearanceMode", black ? 1 : g_as_map_app < 0 ? 0 : g_as_map_app);
    as_set_int(d, "mapAppearanceSetting", black ? 2 : g_as_map_app < 0 ? 0 : g_as_map_app);
  }
  if (g_as_show == 2) { /* LIVI's info.rs display(): initialURL in the display's entry */
    void *url = g_cf.str(0, g_as_url, AS_UTF8);
    as_set(d, "initialURL", url);
    if (url)
      g_cf.release(url);
  }
  void *view = as_rect(w, h, 0, 0), *safe = as_rect(w, h, 0, 0);
  void *views = g_cf.array_new(0, 0, g_cf.array_cb);
  if (view && safe && views) {
    as_set(view, "safeArea", safe);
    if (g_as_ext == 2) {
      as_set(view, "viewAreaTransitionControl", g_cf.no);
      as_set(view, "viewAreaSupportsFocusTransfer", g_cf.no);
    }
    g_cf.append(views, view);
    /* switch alt_view2 "<w> <h> <x> <y>": a second view area (its safe area the same), for updateViewArea {uuid, viewAreaIndex 1} */
    int v2[4];
    if (switch_numsn("alt_view2", v2, 4) == 4 && v2[0] > 0 && v2[1] > 0) {
      void *view2 = as_rect(v2[0], v2[1], v2[2], v2[3]), *safe2 = as_rect(v2[0], v2[1], v2[2], v2[3]);
      if (view2 && safe2) {
        as_set(view2, "safeArea", safe2);
        if (g_as_ext == 2) {
          as_set(view2, "viewAreaTransitionControl", g_cf.no);
          as_set(view2, "viewAreaSupportsFocusTransfer", g_cf.no);
        }
        g_cf.append(views, view2);
      }
      if (view2)
        g_cf.release(view2);
      if (safe2)
        g_cf.release(safe2);
    }
    as_set(d, "viewAreas", views);
    as_set_int(d, "initialViewArea", 0);
  }
  if (view)
    g_cf.release(view);
  if (safe)
    g_cf.release(safe);
  if (views)
    g_cf.release(views);
  return d;
}

/* "displays": [main (+ type 110), alternate] in a new array; r is released. Anything fails: r as it was. */
static void *as_displays(void *r) {
  if (!as_is(r, g_cf.array_type()) || g_cf.count(r) < 1)
    return r;
  void *main0 = g_cf.at(r, 0);
  if (!as_is(main0, g_cf.dict_type()))
    return r;
  void *arr = g_cf.array_new(0, 0, g_cf.array_cb);
  void *main1 = g_cf.dict_copy(0, 0, main0);
  void *alt = as_alt_display();
  /* Test switch alt_screen2 "w h": a second alternate display (does the iPhone set up two streams 111, e.g. the HUD and the 6WB
     cluster's top strip at once? iDrive 8 lists two: KOMBI_DISPLAY and STAGE_DISPLAY). Probe only: a SETUP with two streams 111 is
     refused whole by the take path (it takes one), so the alternate screen may stop; the SETUP request in the log is the answer. */
  int v2[2], alt2w = 0, alt2h = 0;
  if (switch_numsn("alt_screen2", v2, 2) == 2 && v2[0] >= 64 && v2[0] <= 3840 && v2[1] >= 16 && v2[1] <= 2160)
    alt2w = v2[0], alt2h = v2[1];
  void *alt2 = alt2w ? as_alt_display_of(AS_UUID2, alt2w, alt2h) : 0;
  if (!arr || !main1 || !alt) {
    if (arr)
      g_cf.release(arr);
    if (main1)
      g_cf.release(main1);
    if (alt)
      g_cf.release(alt);
    if (alt2)
      g_cf.release(alt2);
    return r;
  }
  int err = 0;
  long long w = as_get_int(main0, "widthPixels", &err), h = as_get_int(main0, "heightPixels", &err);
  if (g_as_main_type)
    as_set_int(main1, "type", AS_TYPE_MAIN);
  g_cf.append(arr, main1);
  for (long i = 1; i < g_cf.count(r); i++) /* (the stock list has one) */
    g_cf.append(arr, g_cf.at(r, i));
  g_cf.append(arr, alt);
  if (alt2)
    g_cf.append(arr, alt2);
  g_cf.release(main1);
  g_cf.release(alt);
  if (alt2)
    g_cf.release(alt2);
  g_cf.release(r); /* main0 belonged to r: not used after this */
  if (as_due()) {
    char b[160], b2[48];
    b2[0] = 0;  // not = "": that zeroes all 48 bytes through __aeabi_memclr8, which the unit's libc lacks
    if (alt2)
      snprintf(b2, sizeof b2, ", second alternate %dx%d (alt_screen2)", alt2w, alt2h);
    snprintf(b, sizeof b, "displays: main %dx%d, alternate %dx%d added%s (%d entries)", (int)w, (int)h, g_as_w, g_as_h, b2,
             (int)g_cf.count(arr));
    as_log(b);
  }
  as_log_obj("displays as sent:", arr);
  return arr;
}

/* ---- corner masks (test switch corner_mask) -----------------------------------------------------------------------------------------
 * Apple's receiver R16 (iDrive 8 450.14, IDC23 / IDCEVO 480.7.1) has a display feature cornerMasks. The receiver announces it with
 * cornerMasks true in the display entry. The iPhone then puts topLeftCornerMask, a PNG of one corner (40 x 40 8-bit grayscale in BMW's
 * samples: 0 = cut away, 255 = shown), in its SETUP request for the screen stream. The receiver applies that mask to the video's
 * corners itself. Evidence: IDC23 libcarplay_plugin.so AirPlayReceiverSessionSetup 0x190740 (CFLDictionaryContainsKey /
 * CFDictionaryCopyData of topLeftCornerMask on the stream's request entry, kept at stream + 0x50) -> AirPlayReceiverSessionScreen_
 * SetCornerMask 0x1986cc -> BMW's ScreenStreamSetCornerMask -> onCornerMask -> the Java video surface (CornerMaskCallback, which
 * caches it). It does not tell the iPhone about the screen's own corners: that is safeArea / viewAreas.
 * iDrive 8 only reads /etc/cinemo/CornerMask.png (40 x 40, as IDC23's dummy_corner_mask.png) in its carplay daemon: whether it is ever
 * sent the other way, to the iPhone, is not shown, so the switch can test both directions.
 * Switch file corner_mask "[radius 0 | 8..200] [where 0|1|2]": the feature announced on the main display, and what the iPhone sends
 * kept in /dev/shmem/corner_mask.png (nothing applies it: Connectivity draws the video unmasked). With a radius, also the other
 * direction: our own topLeftCornerMask (a radius x radius anti-aliased quarter circle, PNG; or the settings folder's corner_mask.png,
 * at most 64 KB) in the SETUP answer for stream 110: where 0 its stream-110 entry of "streams", 1 the answer's top level, 2 both.
 * Works with or without the alt_screen probe; read once (Restart to apply). Log lines "corner: ...". */
static int g_cm_state = -1, g_cm_r, g_cm_where;
static u8 *g_cm_png;
static u32 g_cm_len;
static const u8 *(*g_cm_bytes)(const void *);
static void *(*g_cm_data_new)(void *, long);
static void (*g_cm_data_append)(void *, const u8 *, long);
static u32 cm_crc(u32 c, const u8 *p, u32 n) {
  static u32 t[256];
  if (!t[1])
    for (u32 i = 0; i < 256; i++) {
      u32 v = i;
      for (int k = 0; k < 8; k++)
        v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
      t[i] = v;
    }
  c = ~c;
  for (u32 i = 0; i < n; i++)
    c = t[(c ^ p[i]) & 255] ^ (c >> 8);
  return ~c;
}
static void cm_be(u8 *o, u32 v) {
  o[0] = (u8)(v >> 24), o[1] = (u8)(v >> 16), o[2] = (u8)(v >> 8), o[3] = (u8)v;
}
static u32 cm_chunk(u8 *o, const char *type, const u8 *d, u32 n) {
  cm_be(o, n);
  memcpy(o + 4, type, 4);
  if (n)
    memcpy(o + 8, d, n);
  cm_be(o + 8 + n, cm_crc(0, o + 4, n + 4));
  return n + 12;
}
/* the top-left quarter of a circle of radius r as a grayscale PNG (deflate "stored" blocks: no compressor needed); malloc'd */
static u8 *cm_make_png(int r, u32 *len) {
  u32 row = (u32)r + 1, raw_n = row * (u32)r;
  u8 *raw = (u8 *)malloc(raw_n);
  u32 blocks = (raw_n + 65534) / 65535, z_n = 2 + raw_n + blocks * 5 + 4;
  u8 *z = (u8 *)malloc(z_n), *png = (u8 *)malloc(8 + 25 + 12 + z_n + 12);
  if (!raw || !z || !png) {
    free(raw), free(z), free(png);
    return 0;
  }
  long long rr = (long long)r * r * 64; /* r^2 in 1/8-pixel units squared */
  for (int y = 0; y < r; y++) {
    raw[y * row] = 0; /* filter: none */
    for (int x = 0; x < r; x++) {
      int in = 0; /* 4 x 4 samples; the circle's centre is the corner's inner end (r, r) */
      for (int sy = 0; sy < 4; sy++)
        for (int sx = 0; sx < 4; sx++) {
          long long dx = (long long)r * 8 - (x * 8 + 1 + sx * 2), dy = (long long)r * 8 - (y * 8 + 1 + sy * 2);
          in += dx * dx + dy * dy <= rr;
        }
      raw[y * row + 1 + x] = (u8)(in * 255 / 16);
    }
  }
  u32 a = 1, b = 0, w = 0;
  for (u32 i = 0; i < raw_n; i++)
    a = (a + raw[i]) % 65521, b = (b + a) % 65521;
  z[w++] = 0x78, z[w++] = 0x01;
  for (u32 i = 0; i < raw_n;) {
    u32 n = raw_n - i > 65535 ? 65535 : raw_n - i;
    z[w++] = i + n == raw_n;
    z[w++] = (u8)n, z[w++] = (u8)(n >> 8), z[w++] = (u8)~n, z[w++] = (u8)(~n >> 8);
    memcpy(z + w, raw + i, n);
    w += n, i += n;
  }
  cm_be(z + w, (b << 16) | a);
  w += 4;
  static const u8 sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
  u8 ihdr[13];
  cm_be(ihdr, (u32)r), cm_be(ihdr + 4, (u32)r);
  ihdr[8] = 8, ihdr[9] = 0, ihdr[10] = 0, ihdr[11] = 0, ihdr[12] = 0; /* 8-bit grayscale */
  u32 n = 0;
  memcpy(png, sig, 8);
  n = 8;
  n += cm_chunk(png + n, "IHDR", ihdr, 13);
  n += cm_chunk(png + n, "IDAT", z, w);
  n += cm_chunk(png + n, "IEND", 0, 0);
  free(raw), free(z);
  *len = n;
  return png;
}
/* corner_mask.png from the settings folder, if there is one (<= 64 KB, starts with the PNG signature) */
static u8 *cm_file_png(u32 *len) {
  static const char *const dirs[2] = { "/var/opt/hmi/data/rw/carplaymenu/", "/fs/sda1/opt/hmi/data/ID5/carplaymenu/" };
  for (int i = 0; i < 2; i++) {
    char p[128];
    snprintf(p, sizeof p, "%scorner_mask.png", dirs[i]);
    int fd = open(p, 0);
    if (fd < 0)
      continue;
    u8 *b = (u8 *)malloc(65536 + 1);
    long n = b ? read(fd, b, 65536 + 1) : -1;
    close(fd);
    if (n > 8 && n <= 65536 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') {
      *len = (u32)n;
      return b;
    }
    free(b);
    log_text("corner: corner_mask.png ignored (not a PNG, or over 64 KB): the generated mask is used");
  }
  return 0;
}
static int as_corner_wanted(void) {
  if (g_cm_state < 0) {
    g_cm_state = 0;
    int v[2] = { 0, 0 }, k = switch_numsn("corner_mask", v, 2);
    if (flag_set("corner_mask") && (g_cf.str || as_cf_load()) && g_cf.yes && g_cf.data_type && g_cf.data_len) {
      void *h = dlopen("libconn_carplay.so", 2);
      g_cm_bytes = h ? (const u8 *(*)(const void *))dlsym(h, "CFDataGetBytePtr") : 0;
      g_cm_data_new = h ? (void *(*)(void *, long))dlsym(h, "CFDataCreateMutable") : 0;
      g_cm_data_append = h ? (void (*)(void *, const u8 *, long))dlsym(h, "CFDataAppendBytes") : 0;
      g_cm_state = g_cm_bytes ? 1 : 0;
      char b[200];
      if (g_cm_state && k >= 1 && v[0] >= 8 && v[0] <= 200) {
        g_cm_r = v[0];
        g_cm_where = k >= 2 && v[1] <= 2 ? v[1] : 0;
        int file = 0;
        if ((g_cm_png = cm_file_png(&g_cm_len)))
          file = 1;
        else
          g_cm_png = cm_make_png(g_cm_r, &g_cm_len);
        if (!g_cm_png || !g_cm_data_new || !g_cm_data_append)
          g_cm_r = 0;
        else {
          snprintf(b, sizeof b, "corner: also sending ours: %s %u bytes in the SETUP answer's %s", file ? "corner_mask.png" : "generated",
                   g_cm_len, g_cm_where == 0 ? "stream 110 entry" : g_cm_where == 1 ? "top level" : "stream 110 entry and top level");
          log_text(b);
        }
      } else
        g_cm_r = 0;
      log_text(g_cm_state ? "corner: on: cornerMasks true on the main display; the iPhone's topLeftCornerMask goes to /dev/shmem/corner_mask.png"
                          : "corner: off (CFDataGetBytePtr / CFDataGetLength or kCFLBooleanTrue not found)");
    }
  }
  return g_cm_state == 1;
}
/* ---- main view area (test switch main_view) ------------------------------------------------------------------------------------
 * A display entry may carry viewAreas: rectangles of the display the iPhone may draw into, each with a safeArea, the part where it
 * keeps its controls (dock, buttons, status bar, text); the receiver picks one with initialViewArea and may switch at run time
 * (updateViewArea {uuid, viewAreaIndex}). For a screen with rounded corners (the MINI's): one view area of the whole display and a
 * safe area inset from the corners, so the map is drawn under them and the controls stay clear.
 * Switch file main_view "<left> <right> [top] [bottom] [extendedFeatures 0|1]": the safe area's insets in pixels of the main display
 * (its widthPixels / heightPixels as Connectivity says them: 1184 x 480 with the MINI's Full-screen, or what screen_size says); each
 * inset less than a third of the side. Fifth number 1: "viewAreas" also added to /info's extendedFeatures (the alt_screen probe's
 * third number 1 added it with altScreen, and the iPhone tore the session down after /info, car 2026-11-30; the alternate display's
 * view areas have worked without it since). Works with or without the probe; read once (Restart to apply). Log lines "view: ...". */
static int g_mv_state = -1, g_mv[6];
static int as_view_wanted(void) {
  if (g_mv_state < 0) {
    g_mv_state = 0;
    int k = switch_numsn("main_view", g_mv, 6);
    if (k >= 2 && (g_cf.str || as_cf_load())) {
      g_mv_state = 1;
      char b[160];
      snprintf(b, sizeof b, "view: on: main display safe area inset left %d right %d top %d bottom %d%s", g_mv[0], g_mv[1], g_mv[2], g_mv[3],
               g_mv[4] == 1 ? ", viewAreas in extendedFeatures" : "");
      log_text(b);
    }
  }
  return g_mv_state == 1;
}
/* the main entry m (a mutable copy): one view area of its whole size, the safe area inset; 0 if the insets do not fit */
static int as_view_set(void *m) {
  int e = 0;
  long long w = as_get_int(m, "widthPixels", &e), h = as_get_int(m, "heightPixels", &e);
  char b[160];
  if (e || w < 64 || h < 64 || g_mv[0] * 3 >= w || g_mv[1] * 3 >= w || g_mv[2] * 3 >= h || g_mv[3] * 3 >= h) {
    snprintf(b, sizeof b, "view: main display %lldx%lld: insets %d %d %d %d do not fit (each under a third of the side): left as it was", w,
             h, g_mv[0], g_mv[1], g_mv[2], g_mv[3]);
    log_text(b);
    return 0;
  }
  void *view = as_rect((int)w, (int)h, 0, 0), *safe = as_rect((int)w - g_mv[0] - g_mv[1], (int)h - g_mv[2] - g_mv[3], g_mv[0], g_mv[2]);
  void *views = g_cf.array_new(0, 0, g_cf.array_cb);
  int ok = view && safe && views;
  if (ok) {
    /* drawUIOutsideSafeArea (type 110 only, inside safeArea): the iPhone draws its content up to the view area's edges and keeps only
       its controls in the safe area; without it the margins stay black (car 2026-12-11). Apple R16 480.7.1 in IDC23
       libcarplay_plugin.so AirPlayScreenDictSetViewAreas 0x196b04; LIVI info.rs sets it true too. */
    /* sixth number: 1 = drawUIOutsideSafeArea true (the iPhone leaves the margins transparent for the car's own UI: wallpaper to the
       edges, the app in a rounded card), 2 = false, 0 / none = not sent (black margins) */
    if (g_mv[5] == 1 || g_mv[5] == 2)
      as_set(safe, "drawUIOutsideSafeArea", g_mv[5] == 1 ? g_cf.yes : g_cf.no);
    as_set(view, "safeArea", safe);
    /* the type-110 keys BMW's R16 receiver always puts on a main view area (IDC23 AirPlayScreenDictSetViewAreas 0x1969dc); without
       them the iPhone ended sessions that had both a view area and corner masks (car 2026-12-11) */
    if (g_cf.no) {
      as_set(view, "viewAreaTransitionControl", g_cf.no);
      as_set(view, "viewAreaSupportsFocusTransfer", g_cf.no);
    }
    g_cf.append(views, view);
    as_set(m, "viewAreas", views);
    as_set_int(m, "initialViewArea", 0);
    static int logged;
    if (!logged++) {
      snprintf(b, sizeof b, "view: main display %lldx%lld: view area %lldx%lld at 0,0, safe area %lldx%lld at %d,%d", w, h, w, h,
               w - g_mv[0] - g_mv[1], h - g_mv[2] - g_mv[3], g_mv[0], g_mv[2]);
      log_text(b);
    }
  }
  void *rel[] = { view, safe, views };
  for (u32 i = 0; i < 3; i++)
    if (rel[i])
      g_cf.release(rel[i]);
  return ok;
}
/* /info: "viewAreas" added to extendedFeatures (main_view's fifth number 1); info is released when replaced */
static void *as_view_info(void *info) {
  if (!as_view_wanted() || g_mv[4] != 1 || !as_is(info, g_cf.dict_type()))
    return info;
  const void *ext = as_get(info, "extendedFeatures");
  char t[48];
  if (as_is(ext, g_cf.array_type()))
    for (long i = 0; i < g_cf.count(ext); i++)
      if (as_eq(as_text(g_cf.at(ext, i), t, sizeof t), "viewAreas"))
        return info;
  void *copy = g_cf.dict_copy(0, 0, info), *arr = g_cf.array_new(0, 0, g_cf.array_cb), *s1 = g_cf.str(0, "viewAreas", AS_UTF8);
  if (copy && arr && s1) {
    if (as_is(ext, g_cf.array_type()))
      for (long i = 0; i < g_cf.count(ext); i++)
        g_cf.append(arr, g_cf.at(ext, i));
    g_cf.append(arr, s1);
    as_set(copy, "extendedFeatures", arr);
    g_cf.release(info);
    info = copy;
    copy = 0;
    log_text("view: info: viewAreas added to extendedFeatures");
  }
  void *rel[] = { copy, arr, s1 };
  for (u32 i = 0; i < 3; i++)
    if (rel[i])
      g_cf.release(rel[i]);
  return info;
}

/* "displays": a new array whose main entry (the first) has cornerMasks true (corner_mask) and / or the main view area (main_view);
   r is released. Nothing to change, or anything fails: r as it was. */
static void *as_main_displays(void *r, int corner, int view) {
  if (!as_is(r, g_cf.array_type()) || g_cf.count(r) < 1 || !as_is(g_cf.at(r, 0), g_cf.dict_type()))
    return r;
  void *arr = g_cf.array_new(0, 0, g_cf.array_cb), *m = g_cf.dict_copy(0, 0, g_cf.at(r, 0));
  if (!arr || !m) {
    if (arr)
      g_cf.release(arr);
    if (m)
      g_cf.release(m);
    return r;
  }
  int changed = 0;
  if (corner) {
    as_set(m, "cornerMasks", g_cf.yes);
    changed = 1;
    static int logged;
    if (!logged++)
      log_text("corner: displays: cornerMasks true on the main display");
  } else if (view && g_cf.no && flag_set("corner_mask_off")) {
    /* test switch corner_mask_off (with main_view): cornerMasks false said outright, as BMW's receiver does for its alternate
       display; does iOS then drop the rounded corners of its app card (drawUIOutsideSafeArea)? */
    as_set(m, "cornerMasks", g_cf.no);
    changed = 1;
    static int logged_off;
    if (!logged_off++)
      log_text("corner: displays: cornerMasks false on the main display (corner_mask_off)");
  }
  if (view)
    changed |= as_view_set(m);
  if (!changed) {
    g_cf.release(arr);
    g_cf.release(m);
    return r;
  }
  g_cf.append(arr, m);
  for (long i = 1; i < g_cf.count(r); i++)
    g_cf.append(arr, g_cf.at(r, i));
  g_cf.release(m);
  g_cf.release(r);
  return arr;
}
/* a SETUP request: every stream entry's topLeftCornerMask (and one at the top level) is logged; the last is written to the file */
static void as_corner_request(const void *request) {
  if (!as_is(request, g_cf.dict_type()))
    return;
  const void *rs = as_get(request, "streams"), *found[9];
  long types[9];
  int n = 0, e = 0;
  if (as_is(rs, g_cf.array_type()))
    for (long i = 0; i < g_cf.count(rs) && n < 8; i++) {
      const void *s = g_cf.at(rs, i), *m = as_is(s, g_cf.dict_type()) ? as_get(s, "topLeftCornerMask") : 0;
      if (m)
        types[n] = as_get_int(s, "type", &e), found[n++] = m;
    }
  const void *top = as_get(request, "topLeftCornerMask");
  if (top)
    types[n] = -1, found[n++] = top;
  for (int i = 0; i < n; i++) {
    char b[160];
    if (!as_is(found[i], g_cf.data_type())) {
      snprintf(b, sizeof b, "corner: SETUP request: topLeftCornerMask in %s%ld, not data (type id %u)", types[i] < 0 ? "the top level" : "stream ",
               types[i] < 0 ? 0L : types[i], g_cf.type_of(found[i]));
      log_text(b);
      continue;
    }
    long len = g_cf.data_len(found[i]);
    const u8 *p = g_cm_bytes(found[i]);
    int fd = p && len > 0 ? open("/dev/shmem/corner_mask.png", 0x301, 0644) : -1; /* QNX O_WRONLY | O_CREAT | O_TRUNC */
    long w = fd >= 0 ? write(fd, p, (unsigned long)len) : -1;
    if (fd >= 0)
      close(fd);
    snprintf(b, sizeof b, "corner: SETUP request: topLeftCornerMask in %s%ld, %ld bytes%s%s", types[i] < 0 ? "the top level" : "stream ",
             types[i] < 0 ? 0L : types[i], len, len >= 4 && p && p[1] == 'P' && p[2] == 'N' && p[3] == 'G' ? " (PNG)" : "",
             w == len ? ", written to /dev/shmem/corner_mask.png" : ", not written");
    log_text(b);
  }
}

static void *cm_data(void) {
  void *d = g_cm_data_new(0, 0);
  if (d)
    g_cm_data_append(d, g_cm_png, (long)g_cm_len);
  return d;
}
/* a successful SETUP whose request has stream 110: topLeftCornerMask into its answer (where: g_cm_where); *response replaced */
static void as_corner_setup(const void *request, void **response) {
  const void *rs = as_is(request, g_cf.dict_type()) ? as_get(request, "streams") : 0;
  int main = 0, e = 0;
  if (as_is(rs, g_cf.array_type()))
    for (long i = 0; i < g_cf.count(rs); i++)
      main |= as_is(g_cf.at(rs, i), g_cf.dict_type()) && as_get_int(g_cf.at(rs, i), "type", &e) == AS_TYPE_MAIN;
  if (!main || !response || !as_is(*response, g_cf.dict_type()))
    return;
  void *copy = g_cf.dict_copy(0, 0, *response);
  if (!copy)
    return;
  int put = 0;
  if (g_cm_where != 1) {
    const void *ss = as_get(*response, "streams");
    void *arr = as_is(ss, g_cf.array_type()) ? g_cf.array_new(0, 0, g_cf.array_cb) : 0;
    if (arr) {
      for (long i = 0; i < g_cf.count(ss); i++) {
        const void *s = g_cf.at(ss, i);
        void *d = 0;
        if (as_is(s, g_cf.dict_type()) && as_get_int(s, "type", &e) == AS_TYPE_MAIN && (d = g_cf.dict_copy(0, 0, s))) {
          void *m = cm_data();
          if (m) {
            as_set(d, "topLeftCornerMask", m);
            g_cf.release(m);
            put |= 1;
          }
          g_cf.append(arr, d);
          g_cf.release(d);
        } else
          g_cf.append(arr, s);
      }
      as_set(copy, "streams", arr);
      g_cf.release(arr);
    }
  }
  if (g_cm_where != 0) {
    void *m = cm_data();
    if (m) {
      as_set(copy, "topLeftCornerMask", m);
      g_cf.release(m);
      put |= 2;
    }
  }
  if (!put) {
    g_cf.release(copy);
    log_text("corner: SETUP 110 answered, but no place for topLeftCornerMask (no stream 110 entry in the answer)");
    return;
  }
  g_cf.release(*response);
  *response = copy;
  char b[120];
  snprintf(b, sizeof b, "corner: SETUP 110: topLeftCornerMask (%u bytes) in the %s", g_cm_len,
           put == 1 ? "stream 110 entry" : put == 2 ? "top level" : "stream 110 entry and top level");
  log_text(b);
}

void *AirPlayReceiverSessionPlatformCopyProperty(void *session, u32 flags, void *key, void *qualifier, int *err) {
  static as_prop_fn orig;
  if (!orig)
    orig =
        (as_prop_fn)as_original("AirPlayReceiverSessionPlatformCopyProperty", (void *)AirPlayReceiverSessionPlatformCopyProperty);
  if (!orig) {
    if (err)
      *err = -6735; /* kUnsupportedErr */
    return 0;
  }
  void *r = orig(session, flags, key, qualifier, err);
  if (as_zoom_wanted()) {
    char z[48];
    as_text(key, z, sizeof z);
    if (as_eq(z, "displays"))
      as_zoom_uuid(r);
  }
  if (r && (!err || !*err)) {
    int corner = as_corner_wanted(), view = as_view_wanted();
    if (corner || view) {
      char c[48];
      as_text(key, c, sizeof c);
      if (as_eq(c, "displays"))
        r = as_main_displays(r, corner, view);
    }
  }
  if (!as_on())
    return r;
  char k[48];
  as_text(key, k, sizeof k);
  int displays = 0;
  for (const char *a = k, *b = "displays";; a++, b++) {
    if (*a != *b)
      break;
    if (!*a) {
      displays = 1;
      break;
    }
  }
  if (as_due()) {
    char b[96];
    snprintf(b, sizeof b, "property %s -> %s", k, r ? "value" : "none");
    as_log(b);
  }
  if (displays && r && (!err || !*err))
    return as_displays(r);
  char h[96];
  snprintf(h, sizeof h, "property %s err %d:", k, err ? *err : 0);
  as_log_obj(h, r);
  return r;
}

/* one displayPanels entry (LIVI): {uid, size, properties, initialVideoStreams: [{uuid, origin 0 0, zIndex 0}]} */
static void *as_panel(const char *uid, const void *uuid, long long w, long long h, long long pw, long long ph, int instruments) {
  void *p = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  void *props = g_cf.array_new(0, 0, g_cf.array_cb), *vs = g_cf.array_new(0, 0, g_cf.array_cb);
  void *v = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb), *u = g_cf.str(0, uid, AS_UTF8);
  void *si = instruments ? g_cf.str(0, "showsInstruments", AS_UTF8) : 0;
  if (p && props && vs && v && u && (si || !instruments)) {
    as_set(p, "uid", u);
    as_set_int(p, "widthPixels", w);
    as_set_int(p, "heightPixels", h);
    as_set_int(p, "widthPhysical", pw);
    as_set_int(p, "heightPhysical", ph);
    if (si)
      g_cf.append(props, si);
    as_set(p, "properties", props);
    as_set(v, "uuid", uuid);
    as_set_int(v, "originXPixels", 0);
    as_set_int(v, "originYPixels", 0);
    as_set_int(v, "zIndex", 0);
    g_cf.append(vs, v);
    as_set(p, "initialVideoStreams", vs);
  } else if (p) {
    g_cf.release(p);
    p = 0;
  }
  void *rel[] = { props, vs, v, u, si };
  for (u32 i = 0; i < 5; i++)
    if (rel[i])
      g_cf.release(rel[i]);
  return p;
}
/* a copy of info with displayPanels for each display in its displays (type 111 = the cluster, "showsInstruments"); 0 if none */
static void *as_panels(const void *info) {
  const void *ds = as_get(info, "displays");
  if (!as_is(ds, g_cf.array_type()))
    return 0;
  void *copy = g_cf.dict_copy(0, 0, info), *arr = g_cf.array_new(0, 0, g_cf.array_cb);
  if (!copy || !arr) {
    if (copy)
      g_cf.release(copy);
    if (arr)
      g_cf.release(arr);
    return 0;
  }
  for (long i = 0; i < g_cf.count(ds); i++) {
    const void *d = g_cf.at(ds, i);
    if (!as_is(d, g_cf.dict_type()))
      continue;
    int e = 0;
    int alt = as_get_int(d, "type", &e) == AS_TYPE_ALT;
    void *p =
        as_panel(alt ? "Cluster_Display" : "Center_Display", as_get(d, "uuid"), as_get_int(d, "widthPixels", &e),
                 as_get_int(d, "heightPixels", &e), as_get_int(d, "widthPhysical", &e), as_get_int(d, "heightPhysical", &e), alt);
    if (p) {
      g_cf.append(arr, p);
      g_cf.release(p);
    }
  }
  as_set(copy, "displayPanels", arr);
  g_cf.release(arr);
  return copy;
}

void *AirPlayCopyServerInfo(void *a, void *b, void *c, int *err) {
  static as_info_fn orig;
  if (!orig)
    orig = (as_info_fn)as_original("AirPlayCopyServerInfo", (void *)AirPlayCopyServerInfo);
  if (!orig) {
    if (err)
      *err = -6735;
    return 0;
  }
  void *info = as_view_info(orig(a, b, c, err));
  if (!as_on() || !as_is(info, g_cf.dict_type()))
    return info;
  char line[256], t[48];
  int e = 0;
  /* CarPlay Ultra check (test switch cp_source_version, e.g. "950.7.1", LIVI's): the receiver's version in /info replaced, so the
   * iPhone may offer what it offers newer receivers (Ultra: vehicleState, uiSync, themes as type-130 data streams in SETUP
   * "features"). Only digits and dots, up to 15 characters; anything else is ignored. The SETUP requests show the answer. */
  {
    char v[16];
    int ok = as_word_file("cp_source_version", v, sizeof v);
    for (int i = 0; ok && v[i]; i++)
      if (!((v[i] >= '0' && v[i] <= '9') || v[i] == '.'))
        ok = 0;
    void *copy = ok ? g_cf.dict_copy(0, 0, info) : 0, *sv = copy ? g_cf.str(0, v, AS_UTF8) : 0;
    if (copy && sv) {
      snprintf(line, sizeof line, "info: sourceVersion %s -> %s (cp_source_version: CarPlay Ultra check)",
               as_text(as_get(info, "sourceVersion"), t, sizeof t), v);
      as_set(copy, "sourceVersion", sv);
      g_cf.release(info);
      info = copy;
      copy = 0;
      as_log(line);
    }
    if (sv)
      g_cf.release(sv);
    if (copy)
      g_cf.release(copy);
  }
  long long features = as_get_int(info, "features", &e);
  int n = snprintf(line, sizeof line, "info: features 0x%08x%08x sourceVersion %s extendedFeatures", (u32)(features >> 32),
                   (u32)features, as_text(as_get(info, "sourceVersion"), t, sizeof t));
  const void *ext = as_get(info, "extendedFeatures");
  if (as_is(ext, g_cf.array_type()))
    for (long i = 0; i < g_cf.count(ext) && n < (int)sizeof line - 40; i++)
      n += snprintf(line + n, sizeof line - n, " %s", as_text(g_cf.at(ext, i), t, sizeof t));
  else
    snprintf(line + n, sizeof line - n, " (none)");
  if (as_due())
    as_log(line);
  if (g_as_ext == 2) {
    void *c2 = as_panels(info);
    if (c2) {
      g_cf.release(info);
      info = c2;
    }
  }
  if (g_as_ext != 1) {
    as_log_obj("info as sent:", info);
    return info;
  }
  void *copy = g_cf.dict_copy(0, 0, info);
  void *arr = g_cf.array_new(0, 0, g_cf.array_cb);
  void *s1 = g_cf.str(0, "altScreen", AS_UTF8), *s2 = g_cf.str(0, "viewAreas", AS_UTF8);
  if (copy && arr && s1 && s2) {
    if (as_is(ext, g_cf.array_type()))
      for (long i = 0; i < g_cf.count(ext); i++)
        g_cf.append(arr, g_cf.at(ext, i));
    g_cf.append(arr, s1);
    g_cf.append(arr, s2);
    as_set(copy, "extendedFeatures", arr);
    g_cf.release(info);
    info = copy;
    copy = 0;
    if (as_due())
      as_log("info: altScreen and viewAreas added to extendedFeatures");
  }
  if (copy)
    g_cf.release(copy);
  if (arr)
    g_cf.release(arr);
  if (s1)
    g_cf.release(s1);
  if (s2)
    g_cf.release(s2);
  as_log_obj("info as sent:", info);
  return info;
}

/* ---- stream 111 taken (fifth number 2) ---- */
typedef int (*as_derive_fn)(void *, const void *, unsigned long, const void *, unsigned long, unsigned long, u8 *);
int PairingSessionDeriveKey(void *, const void *, unsigned long, const void *, unsigned long, unsigned long, u8 *);
static void *volatile g_as_pair; /* the pairing session the stock code derives its keys with */
static as_derive_fn as_derive_orig(void) {
  static as_derive_fn f;
  if (!f)
    f = (as_derive_fn)as_original("PairingSessionDeriveKey", (void *)PairingSessionDeriveKey);
  return f;
}
int PairingSessionDeriveKey(void *ps, const void *salt, unsigned long sl, const void *info, unsigned long il, unsigned long kl,
                            u8 *out) {
  as_derive_fn f = as_derive_orig();
  if (!f)
    return -6735;
  int r = f(ps, salt, sl, info, il, kl, out);
  if (as_on() && g_as_refuse == 2) {
    g_as_pair = ps;
    char b[200], a[72], c[72];
    unsigned long i;
    for (i = 0; i < sl && i < sizeof a - 1; i++)
      a[i] = ((const char *)salt)[i] >= 32 && ((const char *)salt)[i] < 127 ? ((const char *)salt)[i] : '.';
    a[i] = 0;
    for (i = 0; i < il && i < sizeof c - 1; i++)
      c[i] = ((const char *)info)[i] >= 32 && ((const char *)info)[i] < 127 ? ((const char *)info)[i] : '.';
    c[i] = 0;
    snprintf(b, sizeof b, "derive: salt \"%s\" (%d) info \"%s\" key %d bytes -> %d", a, (int)sl, c, (int)kl, r);
    as_log(b);
  }
  return r;
}

struct as_sin { /* BSD sockaddr_in (QNX io-pkt) */
  u8 len, family;
  u16 port; /* network order */
  u32 addr;
  u8 zero[8];
};
struct as_net {
  int (*socket)(int, int, int);
  int (*bind)(int, const void *, int);
  int (*listen)(int, int);
  int (*accept)(int, void *, int *);
  int (*getsockname)(int, void *, int *);
  int (*setsockopt)(int, int, int, const void *, int);
  long (*recv)(int, void *, unsigned long, int);
  long (*send)(int, const void *, unsigned long, int);
};
static struct as_net g_net;
static int as_net_load(void) {
  if (g_net.recv)
    return 1;
  static const char *const libs[] = { "libsocket.so.3", "libsocket.so.2", "libsocket.so" };
  void *h = 0;
  for (u32 i = 0; i < 3 && !h; i++)
    h = dlopen(libs[i], 2);
  if (!h)
    h = dlopen(0, 2); /* the process's own symbols (no libsocket: the Mac tests, where libc has the sockets) */
  if (!h)
    return 0;
  g_net.socket = (int (*)(int, int, int))dlsym(h, "socket");
  g_net.bind = (int (*)(int, const void *, int))dlsym(h, "bind");
  g_net.listen = (int (*)(int, int))dlsym(h, "listen");
  g_net.accept = (int (*)(int, void *, int *))dlsym(h, "accept");
  g_net.getsockname = (int (*)(int, void *, int *))dlsym(h, "getsockname");
  g_net.setsockopt = (int (*)(int, int, int, const void *, int))dlsym(h, "setsockopt");
  g_net.send = (long (*)(int, const void *, unsigned long, int))dlsym(h, "send");
  long (*rc)(int, void *, unsigned long, int) = (long (*)(int, void *, unsigned long, int))dlsym(h, "recv");
  if (!g_net.socket || !g_net.bind || !g_net.listen || !g_net.accept || !g_net.getsockname || !g_net.setsockopt || !g_net.send ||
      !rc)
    return 0;
  g_net.recv = rc;
  return 1;
}
static volatile int g_as_lfd = -1;
static u8 g_as_key[32];
static volatile int g_as_key_ok;

/* ---- the main-screen lock (reason-248 drops) ----
 * Car 2026-12-09 / -11, four drops alike: after the screen came back from a car screen, the stock AirPlayReceiverSessionSetup of
 * the main screen 110 stayed in libconn_carplay.so for 10.0 s and returned 248; the iPhone gave up 6.5 s in (TEARDOWN reason 248)
 * and the session fell. Seen only with the HUD map (stream 111 taken, the player running); the player at priority 9 (2.0.0-beta.4)
 * made the drops rarer, not gone. Our SETUP hook wraps that call, so it knows the critical part exactly: from the stock call's
 * start to its return. For that time nothing of ours runs: the player process is stopped (SIGSTOP; SIGCONT after the call, also
 * when it failed), the take thread only counts stream 111's messages (the nonce counter goes on, nothing decrypted, written or
 * fed; after it the feed waits for a keyframe, which showUI asks for once 110 is up), and commands of ours (showUI, the URL
 * watch's forceKeyFrame, the knob's zoom, commands by hand) wait. Test switch `no_main_lock`: the old way (A/B). */
static volatile int g_as_player_pid; /* the running player's pid (spawnle's answer), 0 none */
static volatile int g_as_take_running; /* the take thread reads stream 111 */
static volatile int g_as_quiet;      /* inside the stock SETUP of stream 110 while stream 111 is taken */
static volatile u32 g_as_quiet_skip; /* stream-111 messages counted, not decrypted, in the windows so far */
#define AS_SIGSTOP 23 /* QNX <signal.h> */
#define AS_SIGCONT 25
static int as_signal(int pid, int sig) {
  int (*test)(int, int) = (int (*)(int, int))dlsym(dlopen(0, 2), "cppip_signal_test"); /* the Mac tests only */
  if (test)
    return test(pid, sig);
  static int (*k)(int, int);
  if (!k)
    k = (int (*)(int, int))dlsym(dlopen("libc.so.3", 2), "kill");
  return k ? k(pid, sig) : -1;
}
/* called around the stock SETUP of a request with stream 110; begin's answer goes to end */
static int as_quiet_begin(void) {
  if (g_as_lfd < 0 && !g_as_player_pid && !g_as_take_running)
    return 0; /* no stream 111 taken: nothing of ours to hold */
  if (flag_set("no_main_lock")) {
    as_log("main-screen lock: off (no_main_lock)");
    return 0;
  }
  g_as_quiet = 1;
  int pid = g_as_player_pid, r = pid > 0 ? as_signal(pid, AS_SIGSTOP) : -1;
  char b[120];
  snprintf(b, sizeof b, pid > 0 ? "main-screen lock: SETUP 110, player %d stopped (%d), stream 111 held"
                                : "main-screen lock: SETUP 110, no player, stream 111 held",
           pid, r);
  as_log(b);
  return 1;
}
static void as_quiet_end(int held, int result, u32 began) {
  if (!held)
    return;
  int pid = g_as_player_pid, r = pid > 0 ? as_signal(pid, AS_SIGCONT) : -1;
  g_as_quiet = 0;
  char b[160];
  snprintf(b, sizeof b, "main-screen lock: SETUP 110 -> %d after %u ms; player %d continued (%d), %u stream-111 messages passed by",
           result, now_ms() - began, pid, r, g_as_quiet_skip);
  as_log(b);
}
/* the calling thread's priority down to at most max (QNX getprio / setprio of pid 0, looked up at run time); the old one or -1 */
static int as_lower_priority(int max) {
  void *h = dlopen("libc.so.3", 2);
  int (*gp)(int) = h ? (int (*)(int))dlsym(h, "getprio") : 0;
  int (*sp)(int, int) = h ? (int (*)(int, int))dlsym(h, "setprio") : 0;
  int was = gp ? gp(0) : -1;
  if (sp && was > max)
    sp(0, max);
  return was;
}
/* a command of ours on the session's event queue, not while the stock SETUP of 110 runs (at most 12 s) */
static int as_send_now(void *ses, const void *req, void (*done)(int, const void *, void *), void *ctx);

/* ---- the plain stream: /dev/shmem/cluster.h264 = the parameter sets + every picture since the last keyframe (Annex-B) ---- */
#include "chachapoly.h"
#define AS_MSG_MAX (1u << 20) /* a larger message is skipped */
struct as_plain {
  u8 *acc;                    /* received bytes not yet a whole message */
  u32 n;                      /* bytes in acc */
  u32 skip;                   /* bytes of an oversized message still to drop */
  unsigned long long counter; /* nonce counter: +1 after each frame that authenticates */
  u8 cfg[1024];               /* parameter sets, Annex-B */
  u32 cfgn;
  int hevc, fd;
  u32 ok, bad, keys, configs;
  int feed; /* the PiP player's connection, -1 none */
  u8 *au;   /* the access unit being collected for it */
  u32 aun;
  u32 fed;
  u32 filen; /* bytes in cluster.h264 since its keyframe (AS_PLAIN_CAP) */
  int resync; /* frames passed by in a main-screen lock: the file and the feed wait for the next keyframe */
};
/* cluster.h264 lives in RAM and the iPhone sends few keyframes: past this the file waits for the next one (the feed goes on) */
#define AS_PLAIN_CAP (16u << 20)
/* the access unit to the player: u32 big-endian length, then the bytes; a failed send ends the feed (never the stream) */
static void as_feed_send(struct as_plain *st) {
  if (st->feed < 0 || !st->aun)
    return;
  u8 h[4] = { (u8)(st->aun >> 24), (u8)(st->aun >> 16), (u8)(st->aun >> 8), (u8)st->aun };
  const u8 *parts[2] = { h, st->au };
  u32 lens[2] = { 4, st->aun };
  for (int i = 0; i < 2; i++)
    for (u32 at = 0; at < lens[i];) {
      long w = g_net.send(st->feed, parts[i] + at, lens[i] - at, 0);
      if (w <= 0) {
        as_log("pip: the player's feed closed");
        close(st->feed);
        st->feed = -1;
        return;
      }
      at += (u32)w;
    }
  st->fed++;
}
static void as_au_add(struct as_plain *st, const u8 *d, u32 n) {
  if (st->au && st->aun + n <= AS_MSG_MAX) {
    memcpy(st->au + st->aun, d, n);
    st->aun += n;
  }
}
static void as_plain_write(struct as_plain *st, const u8 *d, u32 n) {
  if (st->fd >= 0 && n && st->filen + n <= AS_PLAIN_CAP) {
    write(st->fd, d, n);
    st->filen += n;
    if (st->filen + AS_MSG_MAX > AS_PLAIN_CAP && st->filen - n + AS_MSG_MAX <= AS_PLAIN_CAP)
      as_log("stream 111: cluster.h264 near its 16 MB cap: the file waits for the next keyframe (the player's feed goes on)");
  }
  if (st->feed >= 0 && n)
    as_au_add(st, d, n);
}
static const u8 as_start[4] = { 0, 0, 0, 1 };
static volatile u32 g_as_keys_seen, g_as_frames_seen, g_as_bytes_seen; /* keyframes / frames decrypted on stream 111 so far (showUI's retry) */
/* avcC / hvcC record -> Annex-B parameter sets in st->cfg. The body: a marker ("avcC" / "hvcC") and the record after it, or
   (car, iPhone iOS 27.2.1) a bare AVCDecoderConfigurationRecord from byte 0 (configurationVersion 1), as altscreen_decode.py's
   config() reads it */
static void as_plain_config(struct as_plain *st, const u8 *b, u32 n) {
  u32 at = 4;
  int hevc = -1;
  for (; at + 4 <= n; at++)
    if (b[at] == 'a' && b[at + 1] == 'v' && b[at + 2] == 'c' && b[at + 3] == 'C') {
      hevc = 0;
      break;
    } else if (b[at] == 'h' && b[at + 1] == 'v' && b[at + 2] == 'c' && b[at + 3] == 'C') {
      hevc = 1;
      break;
    }
  const u8 *r;
  u32 rn, p, out = 0;
  if (hevc >= 0) {
    r = b + at + 4;
    rn = n - at - 4;
  } else if (n > 6 && b[0] == 1) { /* a bare avcC record */
    hevc = 0;
    r = b;
    rn = n;
  } else
    return;
  if (!hevc) { /* configurationVersion, profile, compat, level, lengthSize; numSPS & 0x1f; SPS...; numPPS; PPS... */
    if (rn < 7)
      return;
    p = 5;
    for (int pass = 0; pass < 2 && p < rn; pass++) {
      u32 cnt = pass ? r[p] : r[p] & 0x1f;
      p++;
      for (u32 i = 0; i < cnt && p + 2 <= rn; i++) {
        u32 l = (u32)r[p] << 8 | r[p + 1];
        if (p + 2 + l > rn || out + 4 + l > sizeof st->cfg)
          return;
        memcpy(st->cfg + out, as_start, 4);
        memcpy(st->cfg + out + 4, r + p + 2, l);
        out += 4 + l;
        p += 2 + l;
      }
    }
  } else { /* 22 bytes, numArrays, then per array: type, count u16, (length u16, NAL)... */
    if (rn < 23)
      return;
    u32 arrays = r[22];
    p = 23;
    for (u32 a = 0; a < arrays && p + 3 <= rn; a++) {
      u32 cnt = (u32)r[p + 1] << 8 | r[p + 2];
      p += 3;
      for (u32 i = 0; i < cnt && p + 2 <= rn; i++) {
        u32 l = (u32)r[p] << 8 | r[p + 1];
        if (p + 2 + l > rn || out + 4 + l > sizeof st->cfg)
          return;
        memcpy(st->cfg + out, as_start, 4);
        memcpy(st->cfg + out + 4, r + p + 2, l);
        out += 4 + l;
        p += 2 + l;
      }
    }
  }
  st->cfgn = out;
  st->hevc = hevc;
  st->configs++;
}
static int as_nal_key(const struct as_plain *st, u8 h) {
  return st->hevc ? (h >> 1 & 0x3f) >= 16 && (h >> 1 & 0x3f) <= 23 : (h & 0x1f) == 5;
}
/* a decrypted picture: Annex-B or 4-byte big-endian NAL lengths; a keyframe starts the file again */
static int as_pip_start(void); /* below: the player process and its feed */
static void as_plain_frame(struct as_plain *st, const u8 *f, u32 n) {
  int annexb = n >= 4 && !f[0] && !f[1] && !f[2] && f[3] == 1, key = 0;
  if (annexb) {
    for (u32 i = 0; i + 4 < n; i++)
      if (!f[i] && !f[i + 1] && f[i + 2] == 1 && as_nal_key(st, f[i + 3])) {
        key = 1;
        break;
      }
  } else
    for (u32 p = 0; p + 4 < n;) {
      u32 l = (u32)f[p] << 24 | (u32)f[p + 1] << 16 | (u32)f[p + 2] << 8 | f[p + 3];
      if (!l || p + 4 + l > n)
        break;
      if (as_nal_key(st, f[p + 4]))
        key = 1;
      p += 4 + l;
    }
  st->aun = 0;
  g_as_frames_seen++;
  g_as_bytes_seen += n;
  if (st->resync) {
    if (!key)
      return;
    st->resync = 0;
  }
  if (key) {
    st->keys++;
    g_as_keys_seen++;
    /* the player gone (it failed, or it was replaced on the unit): a new one from this keyframe, at most every 10 s (a start waits
       up to 5 s for it to connect). showUI's forceKeyFrame after every main-screen set-up brings such a keyframe */
    static u32 lastStart;
    if (st->feed < 0 && st->au && (g_as_pip || g_as_hudvideo) && (!lastStart || now_ms() - lastStart >= 10000)) {
      lastStart = now_ms() | 1;
      as_log("pip: no player: starting one at this keyframe");
      st->feed = as_pip_start();
    }
    if (st->fd >= 0)
      close(st->fd);
    st->fd = open("/dev/shmem/cluster.h264", 0x301 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
    st->filen = 0;
    as_plain_write(st, st->cfg, st->cfgn);
  } else if (st->fd < 0)
    return; /* nothing to decode from before the first keyframe */
  if (annexb) {
    as_plain_write(st, f, n);
    as_feed_send(st);
    return;
  }
  for (u32 p = 0; p + 4 < n;) {
    u32 l = (u32)f[p] << 24 | (u32)f[p + 1] << 16 | (u32)f[p + 2] << 8 | f[p + 3];
    if (!l || p + 4 + l > n)
      break;
    as_plain_write(st, as_start, 4);
    as_plain_write(st, f + p + 4, l);
    p += 4 + l;
  }
  as_feed_send(st);
}
/* bytes as they come from the iPhone */
static void as_plain_feed(struct as_plain *st, const u8 *d, u32 n) {
  while (n) {
    if (st->skip) {
      u32 k = n < st->skip ? n : st->skip;
      st->skip -= k;
      d += k;
      n -= k;
      continue;
    }
    u32 k = AS_MSG_MAX - st->n < n ? AS_MSG_MAX - st->n : n;
    memcpy(st->acc + st->n, d, k);
    st->n += k;
    d += k;
    n -= k;
    for (;;) {
      if (st->n < 128)
        break;
      u32 body = cp_le32(st->acc), op = st->acc[4];
      if (body > AS_MSG_MAX - 128) { /* too large to keep: drop it (it cannot be decrypted, so the counter is off from here) */
        st->skip = body - (st->n - 128);
        st->n = 0;
        st->bad++;
        break;
      }
      if (st->n < 128 + body)
        break;
      u8 *h = st->acc, *b = st->acc + 128;
      if (op == 1)
        as_plain_config(st, b, body);
      else if (op == 0 && g_as_key_ok && body >= 16 && g_as_quiet) { /* main-screen lock: counted, not decrypted */
        st->counter++;
        st->resync = 1;
        g_as_quiet_skip++;
      } else if (op == 0 && g_as_key_ok && body >= 16) {
        u8 nonce[12] = { 0 };
        cp_put32(nonce + 4, (u32)st->counter);
        cp_put32(nonce + 8, (u32)(st->counter >> 32));
        if (!cp_open(g_as_key, nonce, h, 128, b, body)) {
          st->counter++;
          st->ok++;
          as_plain_frame(st, b, body - 16);
        } else
          st->bad++;
      }
      u32 used = 128 + body; /* move the rest down (no memmove in this file: a forward byte copy is safe here) */
      for (u32 i = used; i < st->n; i++)
        st->acc[i - used] = st->acc[i];
      st->n -= used;
    }
  }
}

/* The PiP player (libcppip.so, a process of its own: decoder, Screen and the cluster sessions never run in Connectivity): a loopback
 * listener, the player started with spawnle (P_NOWAITO, so it is not our child to wait for) and connected within 5 s; its fd or -1.
 * cppip_spawn_test, if the process has it (the Mac tests only), stands in for spawnle. */
#define AS_PIP_LIB "/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu/libcppip.so"
static int as_pip_start(void) {
  int lfd = g_net.socket(2, 1, 0);
  if (lfd < 0)
    return -1;
  struct as_sin a;
  memset(&a, 0, sizeof a);
  a.len = sizeof a;
  a.family = 2;
  a.addr = 0x0100007f; /* 127.0.0.1 in memory order */
  int al = sizeof a;
  struct {
    long sec, usec;
  } tv = { 5, 0 };
  if (g_net.bind(lfd, &a, sizeof a) < 0 || g_net.listen(lfd, 1) < 0 || g_net.getsockname(lfd, &a, &al) < 0 ||
      g_net.setsockopt(lfd, 0xffff, 0x1006 /* SO_RCVTIMEO: accept waits 5 s */, &tv, sizeof tv) < 0) {
    close(lfd);
    return -1;
  }
  int port = (a.port & 255) << 8 | a.port >> 8;
  char envPort[32], b[96];
  snprintf(envPort, sizeof envPort, "CPM_PIP_PORT=%d", port);
  int (*test)(int) = (int (*)(int))dlsym(dlopen(0, 2), "cppip_spawn_test");
  int r = -1;
  if (test)
    r = test(port);
  else {
    int (*sp)(int, const char *, const char *, ...) =
        (int (*)(int, const char *, const char *, ...))dlsym(dlopen("libc.so.3", 2), "spawnle");
    const char *envp[] = { "LD_PRELOAD=" AS_PIP_LIB, envPort, 0 };
    if (sp)
      r = sp(3 /* P_NOWAITO */, "/bin/cat", "cat", (char *)0, envp);
  }
  g_as_player_pid = r > 0 ? r : 0; /* P_NOWAITO answers the child's pid: the main-screen lock stops it */
  if (r == -1) {
    as_log("pip: the player could not be started");
    close(lfd);
    return -1;
  }
  struct as_sin peer;
  int pl = sizeof peer;
  int fd = g_net.accept(lfd, &peer, &pl);
  close(lfd);
  snprintf(b, sizeof b, fd >= 0 ? "pip: player connected (feed port %d)" : "pip: the player did not connect (feed port %d)", port);
  as_log(b);
  return fd;
}

static void *as_take_thread(void *arg) {
  int lfd = (int)(long)arg;
  struct as_sin peer;
  int pl = sizeof peer;
  /* made on the SETUP handler's thread and inheriting its priority: down to the HMI's 10, so decrypting and feeding never run
     ahead of Connectivity's own threads (the player, a process of its own, goes to 9) */
  int was = as_lower_priority(10);
  int fd = g_net.accept(lfd, &peer, &pl);
  char b[160];
  if (was >= 0) {
    snprintf(b, sizeof b, "stream 111: take thread priority %d, inherited %d", was > 10 ? 10 : was, was);
    as_log(b);
  }
  snprintf(b, sizeof b, "stream 111: accept -> fd %d from %u.%u.%u.%u", fd, peer.addr & 255, peer.addr >> 8 & 255,
           peer.addr >> 16 & 255, peer.addr >> 24);
  as_log(b);
  close(lfd);
  if (g_as_lfd == lfd)
    g_as_lfd = -1;
  if (fd < 0)
    return 0;
  g_as_take_running = 1;
  int out = open("/dev/shmem/altscreen.raw", 0x309 /* O_WRONLY|O_CREAT|O_APPEND|O_TRUNC */, 0666);
  static u8 buf[16384];
  static struct as_plain st;
  memset(&st, 0, sizeof st);
  st.fd = -1;
  st.feed = -1;
  st.acc = (u8 *)malloc(AS_MSG_MAX);
  if (!st.acc)
    as_log("stream 111: no memory for decryption: raw bytes only");
  else if (g_as_pip || g_as_hudvideo) {
    st.au = (u8 *)malloc(AS_MSG_MAX);
    st.feed = st.au ? as_pip_start() : -1;
  }
  u32 total = 0, kept = 0, reads = 0, last = now_ms();
  for (;;) {
    long k = g_net.recv(fd, buf, sizeof buf, 0);
    if (k <= 0) {
      snprintf(b, sizeof b, "stream 111: recv -> %d after %u bytes in %u reads (%u kept)", (int)k, total, reads, kept);
      as_log(b);
      snprintf(b, sizeof b, "stream 111: %u frames decrypted, %u not, %u keyframes, %u configs (%s)", st.ok, st.bad, st.keys,
               st.configs, st.hevc ? "h265" : "h264");
      as_log(b);
      break;
    }
    if (!reads) {
      int h = snprintf(b, sizeof b, "stream 111: first %d bytes:", (int)k);
      for (int i = 0; i < k && i < 40 && h < (int)sizeof b - 4; i++)
        h += snprintf(b + h, sizeof b - h, " %02x", buf[i]);
      as_log(b);
    }
    reads++;
    total += (u32)k;
    if (st.acc)
      as_plain_feed(&st, buf, (u32)k);
    if (out >= 0 && kept < (u32)g_as_keep_mb << 20 && !g_as_quiet) {
      u32 w = (u32)k > ((u32)g_as_keep_mb << 20) - kept ? ((u32)g_as_keep_mb << 20) - kept : (u32)k;
      write(out, buf, w);
      kept += w;
    }
    if ((int)(now_ms() - last) >= 1000) {
      last = now_ms();
      snprintf(b, sizeof b, "stream 111: %u bytes in %u reads; %u frames decrypted, %u not, %u keyframes, %u configs (%s)", total,
               reads, st.ok, st.bad, st.keys, st.configs, st.hevc ? "h265" : "h264");
      as_log(b);
    }
  }
  if (out >= 0)
    close(out);
  if (st.fd >= 0)
    close(st.fd);
  if (st.acc)
    free(st.acc);
  if (st.feed >= 0) {
    snprintf(b, sizeof b, "pip: %u access units fed to the player", st.fed);
    as_log(b);
    close(st.feed); /* the player ends its session when the feed closes */
  }
  if (g_as_player_pid > 0 && g_as_quiet) /* never leave it stopped */
    as_signal(g_as_player_pid, AS_SIGCONT);
  g_as_player_pid = 0;
  g_as_take_running = 0;
  if (st.au)
    free(st.au);
  close(fd);
  return 0;
}
/* a listening socket on an ephemeral port, its thread waiting for the iPhone; the port, or 0 */
static int as_take_listen(void) {
  if (!as_net_load()) {
    as_log("stream 111: libsocket functions not found");
    return 0;
  }
  int fd = g_net.socket(2 /* AF_INET */, 1 /* SOCK_STREAM */, 0);
  if (fd < 0)
    return 0;
  int one = 1;
  g_net.setsockopt(fd, 0xffff /* SOL_SOCKET */, 4 /* SO_REUSEADDR */, &one, sizeof one);
  struct as_sin a;
  memset(&a, 0, sizeof a);
  a.len = sizeof a;
  a.family = 2;
  int al = sizeof a;
  if (g_net.bind(fd, &a, sizeof a) < 0 || g_net.listen(fd, 1) < 0 || g_net.getsockname(fd, &a, &al) < 0) {
    close(fd);
    return 0;
  }
  int port = (a.port & 255) << 8 | a.port >> 8;
  long long tid; /* pthread_t is 4 bytes on QNX, 8 on the Mac where the tests run */
  if (pthread_create((int *)&tid, 0, as_take_thread, (void *)(long)fd)) {
    close(fd);
    return 0;
  }
  g_as_lfd = fd;
  return port;
}
/* the stream's key into /dev/shmem/altscreen.key: 32 bytes, then the id as text */
static void as_take_key(unsigned long long id) {
  as_derive_fn f = as_derive_orig();
  char salt[48], b[96];
  /* decimal id without a 64-bit division: QNX's libc has no __aeabi_uldivmod; subtract powers of ten */
  static const unsigned long long p10[] = { 10000000000000000000ULL,
                                            1000000000000000000ULL,
                                            100000000000000000ULL,
                                            10000000000000000ULL,
                                            1000000000000000ULL,
                                            100000000000000ULL,
                                            10000000000000ULL,
                                            1000000000000ULL,
                                            100000000000ULL,
                                            10000000000ULL,
                                            1000000000ULL,
                                            100000000ULL,
                                            10000000ULL,
                                            1000000ULL,
                                            100000ULL,
                                            10000ULL,
                                            1000ULL,
                                            100ULL,
                                            10ULL,
                                            1ULL };
  char dec[24];
  int dn = 0;
  for (u32 i = 0; i < 20; i++) {
    int d = 0;
    while (id >= p10[i]) {
      id -= p10[i];
      d++;
    }
    if (d || dn || i == 19)
      dec[dn++] = (char)('0' + d);
  }
  dec[dn] = 0;
  int sl = snprintf(salt, sizeof salt, "DataStream-Salt%s", dec);
  static const char info[] = "DataStream-Output-Encryption-Key";
  u8 key[32];
  void *ps = g_as_pair;
  int r = ps && f ? f(ps, salt, (unsigned long)sl, info, sizeof info - 1, 32, key) : -1;
  snprintf(b, sizeof b, "stream 111: key for id %s -> %d%s", dec, r, ps ? "" : " (no pairing session seen)");
  as_log(b);
  if (r)
    return;
  memcpy(g_as_key, key, 32);
  g_as_key_ok = 1;
  int fd = open("/dev/shmem/altscreen.key", 0x301 /* O_WRONLY|O_CREAT|O_TRUNC */, 0600);
  if (fd < 0)
    return;
  write(fd, key, 32);
  write(fd, dec, (unsigned long)dn);
  close(fd);
}
/* {streams: [{type: 111, dataPort: port}]} */
static void *as_take_response(int port) {
  void *d = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb), *s = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  void *arr = g_cf.array_new(0, 0, g_cf.array_cb);
  if (d && s && arr) {
    as_set_int(s, "type", AS_TYPE_ALT);
    as_set_int(s, "dataPort", port);
    g_cf.append(arr, s);
    as_set(d, "streams", arr);
  } else if (d) {
    g_cf.release(d);
    d = 0;
  }
  if (s)
    g_cf.release(s);
  if (arr)
    g_cf.release(arr);
  return d;
}

/* ---- showUI: ask the iPhone to draw its cluster map on the alternate display (seventh number; see the top of this file) ---- */
typedef void (*as_done_fn)(int, const void *, void *); /* (status, response or 0, context): the car copy's completion trampoline */
typedef int (*as_send_fn)(void *, const void *, as_done_fn, void *);
static as_send_fn g_as_send;
static int as_send_now(void *ses, const void *req, void (*done)(int, const void *, void *), void *ctx) {
  for (int i = 0; g_as_quiet && i < 240; i++)
    usleep(50000);
  return g_as_send(ses, req, done, ctx);
}
static const void *(*g_as_retain)(const void *);
/* sessions only compared, never used through these: 111 taken in, 110 set up in, the showUI thread started for */
static void *volatile g_as_take_sess, *volatile g_as_main_sess, *volatile g_as_ui_sess;
static volatile u32 g_as_ui_gen; /* +1 at a TEARDOWN of the session or of stream 110 / 111: a running showUI thread stops */
struct as_ui_arg {
  void *session; /* retained by as_ui_start, released by the thread */
  u32 gen;
};
/* SendCommand's completion: runs on the session's event queue, so it only logs (a send from here would wait on its own queue) */
static void as_ui_done(int err, const void *resp, void *ctx) {
  static char buf[1200];
  char h[64];
  snprintf(h, sizeof h, "%s completion -> %d, response:", (const char *)ctx, err);
  as_log_obj_in(buf, sizeof buf, h, resp);
}
/* {type: <type>, params: {uuid: <the alternate display>[, url: <url>]}} on the event channel; SendCommand's result */
static int as_ui_send(void *ses, const char *type, const char *url, int attempt) {
  void *d = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb), *p = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  void *t = g_cf.str(0, type, AS_UTF8), *u = g_cf.str(0, AS_UUID, AS_UTF8), *l = url ? g_cf.str(0, url, AS_UTF8) : 0;
  int r = -6728; /* kNoMemoryErr */
  if (d && p && t && u && (l || !url)) {
    as_set(p, "uuid", u);
    if (l)
      as_set(p, "url", l);
    as_set(d, "type", t);
    as_set(d, "params", p);
    r = as_send_now(ses, d, as_ui_done, (void *)type); /* the request is turned into a binary plist before this returns */
  }
  void *rel[] = { d, p, t, u, l };
  for (u32 i = 0; i < 5; i++)
    if (rel[i])
      g_cf.release(rel[i]);
  char b[240];
  snprintf(b, sizeof b, "%s%s%s -> %d (attempt %d)", type, url ? " " : "", url ? url : "", r, attempt);
  as_log(b);
  return r;
}
/* changeMapZoomLevel ("Enable rotation as zoom", switch knob_zoom; zoom_pinch = the old pinch instead): CarPlay's semantic zoom of the
   map on a display; the iPhone
   forwards it to the navigation app (LIVI's livi-cp events.rs change_map_zoom, upstream 2026-11-24; luka-dev/mib2q-carplay-rgi
   ALTSCREEN_INPUT_COMMANDS.md: the steering-wheel roller, 50 ms apart, at most 8 pending). {type: changeMapZoomLevel, params:
   {zoomDirection: 0 in / 1 out, uuid: the MAIN display}}: the CarPlay screen's map (both references send it for their cluster
   display; the main screen is our choice, car-untested). Works without the alternate-screen probe: the CF functions are loaded for it
   alone, the main display's uuid is read from the stock `displays` property (as_zoom_uuid), and a thread of its own holds the
   session (retained at its first SETUP, released at a TEARDOWN of the whole session) and sends the steps pinch.c's knob hook counts
   (g_as_zin / g_as_zout): a send from the knob's thread or a completion would wait on the session's queue. */
static volatile int g_as_zin, g_as_zout, g_as_watching; /* g_as_watching: the zoom thread runs (pinch.c takes the rotation then) */
static char g_as_main_uuid[80];
static void *volatile g_as_zoom_sess;
static volatile u32 g_as_zoom_gen;
/* the session thread: for the knob's zoom, or for commands by hand (switch cp_cmds, below) */
static int as_zoom_wanted(void) {
  static int cf = -1;
  if (!(flag_set("knob_zoom") && !flag_set("zoom_pinch")) && !flag_set("cp_cmds"))
    return 0;
  if (cf < 0)
    cf = g_cf.str ? 1 : as_cf_load();
  return cf;
}
static int as_zoom_send(void *ses, int dir) {
  void *d = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb), *p = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  void *t = g_cf.str(0, "changeMapZoomLevel", AS_UTF8), *u = g_cf.str(0, g_as_main_uuid, AS_UTF8);
  int r = -6728; /* kNoMemoryErr */
  if (d && p && t && u) {
    as_set(p, "uuid", u);
    as_set_int(p, "zoomDirection", dir);
    as_set(d, "type", t);
    as_set(d, "params", p);
    r = as_send_now(ses, d, as_ui_done, (void *)"changeMapZoomLevel");
  }
  void *rel[] = { d, p, t, u };
  for (u32 i = 0; i < 4; i++)
    if (rel[i])
      g_cf.release(rel[i]);
  return r;
}
/* Commands by hand (switch cp_cmds; tools/car_session.py cpcmd): each line of /dev/shmem/cppinch.cmd, read once a second by the
   session thread and removed, is sent as {type: <first word>, params: {...}}:
     <type> [@main | @alt | @<uuid>] [key=value ...]
   @main = the main display's uuid, @alt = the alternate one's (AS_UUID); a value of digits (optionally -) is a number, true / false a
   boolean, anything else a string. For car tests of mapAppearanceUpdate / uiAppearanceUpdate / setNightMode / updateViewArea /
   setLimitedUI and the like; each send and its completion are logged. */
static int as_cmd_send(void *ses, char *line) {
  char *w[16];
  int n = 0;
  for (char *p = line; *p && n < 16;) {
    while (*p == ' ' || *p == '\t')
      *p++ = 0;
    if (!*p)
      break;
    w[n++] = p;
    while (*p && *p != ' ' && *p != '\t')
      p++;
  }
  if (!n)
    return 0;
  void *d = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb), *p = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  void *t = g_cf.str(0, w[0], AS_UTF8);
  int r = -6728;
  if (d && p && t) {
    for (int i = 1; i < n; i++) {
      char *k = w[i], *v = 0;
      if (k[0] == '@') {
        const char *u = as_eq(k + 1, "main") ? g_as_main_uuid : as_eq(k + 1, "alt") ? AS_UUID : k + 1;
        void *us = g_cf.str(0, u, AS_UTF8);
        as_set(p, "uuid", us);
        if (us)
          g_cf.release(us);
        continue;
      }
      for (char *q = k; *q; q++)
        if (*q == '=') {
          *q = 0;
          v = q + 1;
          break;
        }
      if (!v)
        continue;
      int num = *v != 0;
      for (const char *q = (*v == '-') ? v + 1 : v; *q; q++)
        num &= *q >= '0' && *q <= '9';
      if (num && !(*v == '-' && !v[1])) {
        long long x = 0;
        for (const char *q = (*v == '-') ? v + 1 : v; *q; q++)
          x = x * 10 + (*q - '0');
        as_set_int(p, k, *v == '-' ? -x : x);
      } else if (as_eq(v, "true") || as_eq(v, "false")) {
        if (g_cf.yes && g_cf.no)
          as_set(p, k, as_eq(v, "true") ? g_cf.yes : g_cf.no);
        else
          as_set_int(p, k, as_eq(v, "true")); /* no CF booleans exported: 1 / 0 */
      } else {
        void *vs = g_cf.str(0, v, AS_UTF8);
        as_set(p, k, vs);
        if (vs)
          g_cf.release(vs);
      }
    }
    as_set(d, "type", t);
    as_set(d, "params", p);
    r = as_send_now(ses, d, as_ui_done, (void *)"cp_cmds");
  }
  void *rel[] = { d, p, t };
  for (u32 i = 0; i < 3; i++)
    if (rel[i])
      g_cf.release(rel[i]);
  return r;
}
static void as_cmd_file(void *ses) {
  int fd = open("/dev/shmem/cppinch.cmd", 0);
  if (fd < 0)
    return;
  static char b[1024];
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  unlink("/dev/shmem/cppinch.cmd");
  if (n <= 0)
    return;
  b[n] = 0;
  for (char *l = b; *l;) {
    char *e = l;
    while (*e && *e != '\n' && *e != '\r')
      e++;
    int last = !*e;
    *e = 0;
    char copy[256], m[320];
    u32 i = 0;
    for (; l[i] && i + 1 < sizeof copy; i++)
      copy[i] = l[i];
    copy[i] = 0;
    if (l[0]) {
      int r = as_cmd_send(ses, l);
      snprintf(m, sizeof m, "cmd: %s -> %d", copy, r);
      as_log(m);
    }
    if (last)
      break;
    l = e + 1;
  }
}
struct as_zoom_arg {
  void *session; /* retained by as_zoom_start, released by the thread */
  u32 gen;
};
static void *as_zoom_thread(void *arg) {
  struct as_zoom_arg *a = (struct as_zoom_arg *)arg;
  void *ses = a->session;
  u32 gen = a->gen, sent = 0;
  free(a);
  int zin = g_as_zin, zout = g_as_zout;
  char b[200];
  snprintf(b, sizeof b, "zoom: session thread ready (main display %s)%s", g_as_main_uuid[0] ? g_as_main_uuid : "uuid not known yet",
           flag_set("cp_cmds") ? ", commands from /dev/shmem/cppinch.cmd" : "");
  as_log(b);
  g_as_watching = 1;
  u32 tick = 0;
  int cmds = flag_set("cp_cmds");
  while (g_as_zoom_gen == gen) {
    usleep(50000);
    if (cmds && ++tick % 20 == 0)
      as_cmd_file(ses);
    /* one step a tick (50 ms), at most 8 waiting (more are dropped); a reversal drops the old direction's rest */
    int ni = g_as_zin - zin, no = g_as_zout - zout;
    if (ni > 8)
      zin = g_as_zin - 8, ni = 8;
    if (no > 8)
      zout = g_as_zout - 8, no = 8;
    if ((ni <= 0 && no <= 0) || !g_as_main_uuid[0])
      continue;
    int dir = ni > 0 ? 0 : 1;
    if (dir == 0)
      zin++;
    else
      zout++;
    int r = as_zoom_send(ses, dir);
    if (sent++ < 20 || sent % 100 == 0) {
      snprintf(b, sizeof b, "zoom: changeMapZoomLevel %s for %s -> %d (%u)", dir ? "out" : "in", g_as_main_uuid, r, sent);
      as_log(b);
    }
  }
  g_as_watching = 0;
  as_log("zoom: session torn down: stopped");
  g_cf.release(ses);
  return 0;
}
/* the session's first SETUP: its zoom thread (called from the SETUP hook, where the session is alive) */
static void as_zoom_start(void *ses) {
  if (!ses || g_as_zoom_sess == ses || !as_zoom_wanted())
    return;
  if (!g_as_send || !g_as_retain) {
    void *h = dlopen("libconn_carplay.so", 2);
    g_as_send = h ? (as_send_fn)dlsym(h, "AirPlayReceiverSessionSendCommand") : 0;
    g_as_retain = h ? (const void *(*)(const void *))dlsym(h, "CFRetain") : 0;
  }
  if (!g_as_send || !g_as_retain) {
    as_log("zoom: AirPlayReceiverSessionSendCommand or CFRetain not found: rotation stays the list's");
    return;
  }
  struct as_zoom_arg *a = (struct as_zoom_arg *)malloc(sizeof *a);
  if (!a)
    return;
  g_as_zoom_gen++; /* an older session's thread stops */
  g_as_zoom_sess = ses;
  a->session = ses;
  a->gen = g_as_zoom_gen;
  g_as_retain(ses);
  long long tid;
  if (pthread_create((int *)&tid, 0, as_zoom_thread, a)) {
    g_cf.release(ses);
    free(a);
    g_as_zoom_sess = 0;
    as_log("zoom: no thread");
  }
}
/* the stock displays property (an array, the main display first): its uuid */
static void as_zoom_uuid(const void *displays) {
  if (!as_zoom_wanted() || !as_is(displays, g_cf.array_type()) || g_cf.count(displays) < 1)
    return;
  const void *m = g_cf.at(displays, 0);
  const void *u = as_is(m, g_cf.dict_type()) ? as_get(m, "uuid") : 0;
  char t[80];
  if (!u || !as_text(u, t, sizeof t) || !t[0] || as_eq(t, g_as_main_uuid))
    return;
  memcpy(g_as_main_uuid, t, sizeof t);
  char b[140];
  snprintf(b, sizeof b, "zoom: main display uuid %s", t);
  as_log(b);
}
/* ms in 50 ms steps; 0 as soon as the session (or stream 110 / 111) is torn down */
static int as_ui_sleep(u32 gen, u32 ms) {
  for (u32 t = 0; t < ms; t += 50) {
    if (g_as_ui_gen != gen)
      return 0;
    usleep(50000);
  }
  return g_as_ui_gen == gen;
}
/* after a showUI: what stream 111 brings, in 2-second steps for 10 s */
static void as_ui_stats(u32 gen, const char *url) {
  char b[260];
  for (int i = 1; i <= 5; i++) {
    u32 f0 = g_as_frames_seen, k0 = g_as_keys_seen, b0 = g_as_bytes_seen;
    if (!as_ui_sleep(gen, 2000))
      return;
    snprintf(b, sizeof b, "showUI %s: +%d s: %u frames (%u keyframes), %u bytes a second", url, i * 2, g_as_frames_seen - f0,
             g_as_keys_seen - k0, (g_as_bytes_seen - b0) / 2);
    as_log(b);
  }
}
/* "Force HUD black" (switch hud_black, 1.6.0; car-untested): the alternate display's map and UI asked for the dark appearance,
   always (LIVI's stack/events.rs: appearanceMode 1 = night, appearanceSetting 0 automatic / 1 user / 2 always), so the HUD picture
   has a black ground (black = no light in the HUD). Sent after each showUI and, with alt_screen_url_live, when the switch changes
   (off: appearanceMode 0, appearanceSetting 0 = back to automatic). The same as `cs cpcmd '<type> @alt appearanceMode=1
   appearanceSetting=2'` by hand. */
static void as_black(void *ses, int on) {
  static const char *const types[2] = { "mapAppearanceUpdate", "uiAppearanceUpdate" };
  for (int i = 0; i < 2; i++) {
    char l[120], copy[120], m[200];
    snprintf(l, sizeof l, "%s @alt appearanceMode=%d appearanceSetting=%d", types[i], on ? 1 : 0, on ? 2 : 0);
    memcpy(copy, l, sizeof l);
    int r = as_cmd_send(ses, l);
    snprintf(m, sizeof m, "black: %s -> %d", copy, r);
    as_log(m);
  }
}
/* alt_screen_url_live: alt_screen_url every second while the session is up; a new URL: showUI with it + forceKeyFrame */
static void as_ui_watch(void *ses, u32 gen) {
  as_log("showUI: watching alt_screen_url (every second)");
  char u[sizeof g_as_url], b[260];
  u32 keys = 0;
  int black = as_black_on();
  while (as_ui_sleep(gen, 1000)) {
    if (as_black_on() != black) {
      black = !black;
      as_black(ses, black);
    }
    /* the HUD video player's keyframe request (hudvideo.h HvIo.needKey): its decoder gives nothing after a damaged picture until
       the next keyframe */
    int kf = open("/dev/shmem/cppip.needkey", 0);
    if (kf >= 0) {
      close(kf);
      unlink("/dev/shmem/cppip.needkey");
      int r = as_ui_send(ses, "forceKeyFrame", 0, 1);
      if (keys++ < 20 || keys % 100 == 0) {
        snprintf(b, sizeof b, "showUI: the player asked for a keyframe (%u): forceKeyFrame -> %d", keys, r);
        as_log(b);
      }
    }
    if (!as_url_file(u))
      continue;
    int same = 1;
    for (u32 i = 0; i < sizeof u && same; i++) {
      same = u[i] == g_as_url[i];
      if (!u[i])
        break;
    }
    if (same)
      continue;
    memcpy(g_as_url, u, sizeof u);
    snprintf(b, sizeof b, "showUI: alt_screen_url changed: %s", g_as_url);
    as_log(b);
    int r1 = as_ui_send(ses, "showUI", g_as_url, 1);
    int r2 = as_ui_send(ses, "forceKeyFrame", 0, 1);
    if (!r1 && black)
      as_black(ses, 1);  /* a new scene: its appearance again */
    if (!r1 && !r2)
      as_ui_stats(gen, g_as_url);
  }
}
static void *as_ui_thread(void *arg) {
  struct as_ui_arg *a = (struct as_ui_arg *)arg;
  void *ses = a->session;
  u32 gen = a->gen;
  free(a);
  char b[200];
  int alive = as_ui_sleep(gen, 500), done = 0, tries = 0, waits = 0;
  for (int attempt = 1; alive && !done && tries < 3; attempt++) {
    u32 k0 = g_as_keys_seen, f0 = g_as_frames_seen, t0 = now_ms();
    int r1 = as_ui_send(ses, "showUI", g_as_url, attempt);
    int r2 = as_ui_send(ses, "forceKeyFrame", 0, attempt);
    if (r1 || r2) { /* not ready yet (kStateErr: the session not started; kUnsupportedErr: no event connection): up to 10 s more */
      if ((r1 == -6709 || r1 == -6735) && waits < 10)
        waits++;
      else
        tries++;
      if (tries < 3)
        alive = as_ui_sleep(gen, 1000);
      continue;
    }
    tries++;
    while (g_as_keys_seen == k0 && now_ms() - t0 < 3000 && (alive = as_ui_sleep(gen, 50)))
      ;
    if (!alive)
      break;
    if (g_as_keys_seen != k0) {
      snprintf(b, sizeof b, "showUI: new keyframe after %u ms (keyframes %u -> %u, frames %u -> %u)", now_ms() - t0, k0,
               g_as_keys_seen, f0, g_as_frames_seen);
      done = 1;
    } else
      snprintf(b, sizeof b, "showUI: no new keyframe within 3 s (keyframes %u, frames %u -> %u)", k0, f0, g_as_frames_seen);
    as_log(b);
  }
  if (alive && as_black_on())
    as_black(ses, 1);
  if (!alive)
    as_log("showUI: torn down: stopped");
  else if (!done)
    as_log("showUI: given up after 3 tries");
  if (alive && g_as_url_live) {
    as_ui_watch(ses, gen);
    as_log("showUI: torn down: URL watch stopped");
  }
  g_cf.release(ses);
  return 0;
}
/* stream 111 taken and stream 110 set up in this session (either order): the showUI thread, once until a TEARDOWN; called from
   the SETUP hook (the session is alive there), which only starts the thread */
static void as_ui_start(void *ses) {
  if (!ses || !g_as_show || g_as_refuse != 2 || g_as_ui_sess == ses)
    return;
  g_as_ui_sess = ses;
  if (!g_as_send || !g_as_retain) {
    void *h = dlopen("libconn_carplay.so", 2);
    g_as_send = h ? (as_send_fn)dlsym(h, "AirPlayReceiverSessionSendCommand") : 0;
    g_as_retain = h ? (const void *(*)(const void *))dlsym(h, "CFRetain") : 0;
  }
  if (!g_as_send || !g_as_retain) {
    as_log("showUI: AirPlayReceiverSessionSendCommand or CFRetain not found: not sent");
    return;
  }
  struct as_ui_arg *a = (struct as_ui_arg *)malloc(sizeof *a);
  if (!a)
    return;
  a->session = ses;
  a->gen = g_as_ui_gen;
  char b[260];
  snprintf(b, sizeof b, "showUI: streams 111 and 110 set up: showUI %s and forceKeyFrame for %s in 0.5 s", g_as_url, AS_UUID);
  as_log(b);
  g_as_retain(ses);
  long long tid; /* pthread_t is 4 bytes on QNX, 8 on the Mac where the tests run */
  if (pthread_create((int *)&tid, 0, as_ui_thread, a)) {
    g_cf.release(ses);
    free(a);
    as_log("showUI: no thread: not sent");
  }
}

/* A session SETUP (no streams) response: name added to its enabledFeatures when the iPhone's request lists it in "features". Corner masks
   are negotiated this way, as altScreen: IDC23's session SETUP handler (0x18b7b0) records cornerMasks from the request's features and
   answers with enabledFeatures; announcing cornerMasks on the display alone made the iPhone end 1280-wide sessions (car 2026-12-11). */
static void as_enable_feature(const void *request, void **response, const char *name) {
  char t[48];
  const void *f = as_is(request, g_cf.dict_type()) ? as_get(request, "features") : 0;
  if (!response || !as_is(*response, g_cf.dict_type()) || !as_is(f, g_cf.array_type()) || as_get(request, "streams"))
    return;
  int asked = 0;
  for (long i = 0; i < g_cf.count(f); i++)
    asked |= as_eq(as_text(g_cf.at(f, i), t, sizeof t), name);
  const void *had = as_get(*response, "enabledFeatures");
  if (as_is(had, g_cf.array_type()))
    for (long i = 0; i < g_cf.count(had); i++)
      if (as_eq(as_text(g_cf.at(had, i), t, sizeof t), name))
        return;
  char b[96];
  snprintf(b, sizeof b, "corner: SETUP session: %s %s", name, asked ? "asked for: added to enabledFeatures" : "not asked for by the iPhone");
  log_text(b);
  if (!asked)
    return;
  void *copy = g_cf.dict_copy(0, 0, *response), *arr = g_cf.array_new(0, 0, g_cf.array_cb), *s1 = g_cf.str(0, name, AS_UTF8);
  if (copy && arr && s1) {
    if (as_is(had, g_cf.array_type()))
      for (long i = 0; i < g_cf.count(had); i++)
        g_cf.append(arr, g_cf.at(had, i));
    g_cf.append(arr, s1);
    as_set(copy, "enabledFeatures", arr);
    g_cf.release(*response);
    *response = copy;
    copy = 0;
  }
  void *rel[] = { copy, arr, s1 };
  for (u32 i = 0; i < 3; i++)
    if (rel[i])
      g_cf.release(rel[i]);
}

int AirPlayReceiverSessionSetup(void *session, void *request, void **response) {
  static as_setup_fn orig;
  if (!orig)
    orig = (as_setup_fn)as_original("AirPlayReceiverSessionSetup", (void *)AirPlayReceiverSessionSetup);
  if (!orig)
    return -6735;
  if (!as_on()) {
    if (as_corner_wanted())
      as_corner_request(request);
    void *before0 = response ? *response : 0;
    int r0 = orig(session, request, response);
    if (!r0 && response && *response != before0 && as_corner_wanted())
      as_enable_feature(request, response, "cornerMasks");
    if (!r0 && response && *response != before0 && g_cm_r)
      as_corner_setup(request, response);
    if (!r0)
      as_zoom_start(session);
    return r0;
  }
  char line[160];
  int n = snprintf(line, sizeof line, "SETUP"), has_main = 0;
  const void *streams = as_is(request, g_cf.dict_type()) ? as_get(request, "streams") : 0;
  if (as_is(streams, g_cf.array_type())) {
    n += snprintf(line + n, sizeof line - n, " streams");
    for (long i = 0; i < g_cf.count(streams); i++) {
      const void *s = g_cf.at(streams, i);
      int e = 0;
      long long type = as_is(s, g_cf.dict_type()) ? as_get_int(s, "type", &e) : -1;
      has_main |= type == AS_TYPE_MAIN;
      if (n < (int)sizeof line - 40)
        n += snprintf(line + n, sizeof line - n, " %d%s", (int)type, type == AS_TYPE_ALT ? " (alternate screen)" : "");
    }
  } else
    n += snprintf(line + n, sizeof line - n, " session");
  as_log_obj("SETUP request:", request);
  if (as_corner_wanted())
    as_corner_request(request);
  if (g_as_refuse && as_is(streams, g_cf.array_type())) /* a SETUP that asks for the alternate screen: refused, nothing set up */
    for (long i = 0; i < g_cf.count(streams); i++) {
      const void *s = g_cf.at(streams, i);
      int e = 0;
      if (as_is(s, g_cf.dict_type()) && as_get_int(s, "type", &e) == AS_TYPE_ALT) {
        if (g_as_refuse == 2 && g_cf.count(streams) == 1 && response) {
          int port = as_take_listen();
          void *resp = port ? as_take_response(port) : 0;
          if (resp) {
            as_take_key((unsigned long long)as_get_int(s, "streamConnectionID", &e));
            *response = resp;
            snprintf(line + n, sizeof line - n, " -> taken, dataPort %d", port);
            as_log(line);
            as_log_obj("SETUP response:", resp);
            g_as_take_sess = session;
            if (g_as_main_sess == session)
              as_ui_start(session);
            return 0;
          }
          snprintf(line + n, sizeof line - n, " -> could not take it: refused (-6735)");
          as_log(line);
          return -6735;
        }
        snprintf(line + n, sizeof line - n, " -> refused (-6735)");
        as_log(line);
        return -6735; /* kUnsupportedErr, as the stock code answers an unknown stream type */
      }
    }
  void *before = response ? *response : 0; /* dumped only if the call set it: an unset out value may be anything */
  u32 began = now_ms();
  int held = has_main ? as_quiet_begin() : 0;
  int r = orig(session, request, response);
  as_quiet_end(held, r, began);
  snprintf(line + n, sizeof line - n, " -> %d", r);
  if (as_due())
    as_log(line);
  if (response && *response != before && !r) {
    if (g_as_ext == 2 && !as_is(streams, g_cf.array_type()) && as_is(*response, g_cf.dict_type())) {
      void *copy = g_cf.dict_copy(0, 0, *response), *arr = g_cf.array_new(0, 0, g_cf.array_cb);
      void *s1 = g_cf.str(0, "viewAreas", AS_UTF8), *s2 = g_cf.str(0, "altScreen", AS_UTF8);
      if (copy && arr && s1 && s2) {
        const void *had = as_get(*response, "enabledFeatures");
        if (as_is(had, g_cf.array_type()))
          for (long i = 0; i < g_cf.count(had); i++)
            g_cf.append(arr, g_cf.at(had, i));
        g_cf.append(arr, s1);
        g_cf.append(arr, s2);
        as_set(copy, "enabledFeatures", arr);
        g_cf.release(*response);
        *response = copy;
        copy = 0;
      }
      void *rel[] = { copy, arr, s1, s2 };
      for (u32 i = 0; i < 4; i++)
        if (rel[i])
          g_cf.release(rel[i]);
    }
    if (as_corner_wanted())
      as_enable_feature(request, response, "cornerMasks");
    if (g_cm_r && as_corner_wanted())
      as_corner_setup(request, response);
    as_log_obj("SETUP response:", *response);
  }
  if (!r)
    as_zoom_start(session);
  if (!r && has_main && session) { /* the main screen is set up: with 111 taken, time to ask for the cluster map */
    g_as_main_sess = session;
    if (g_as_take_sess == session)
      as_ui_start(session);
  }
  return r;
}

void AirPlayReceiverSessionTearDown(void *session, void *request, int reason, u8 *done) {
  static as_teardown_fn orig;
  if (!orig)
    orig = (as_teardown_fn)as_original("AirPlayReceiverSessionTearDown", (void *)AirPlayReceiverSessionTearDown);
  if (!orig)
    return;
  if (session && session == g_as_zoom_sess && as_zoom_wanted()) {
    const void *zs = as_is(request, g_cf.dict_type()) ? as_get(request, "streams") : 0;
    if (!as_is(zs, g_cf.array_type())) { /* the whole session */
      g_as_zoom_gen++;
      g_as_zoom_sess = 0;
    }
  }
  if (as_on()) {
    char h[64];
    snprintf(h, sizeof h, "TEARDOWN reason %d, request:", reason);
    as_log_obj(h, request);
    /* showUI's state: the whole session (no streams), or streams 110 / 111: a running showUI thread stops, a new pair starts one */
    const void *ts = as_is(request, g_cf.dict_type()) ? as_get(request, "streams") : 0;
    int whole = !as_is(ts, g_cf.array_type()), alt = 0, mainst = 0;
    for (long i = 0; !whole && i < g_cf.count(ts); i++) {
      const void *s = g_cf.at(ts, i);
      int e = 0;
      long long type = as_is(s, g_cf.dict_type()) ? as_get_int(s, "type", &e) : -1;
      alt |= type == AS_TYPE_ALT;
      mainst |= type == AS_TYPE_MAIN;
    }
    if ((whole || alt || mainst) && session &&
        (session == g_as_take_sess || session == g_as_main_sess || session == g_as_ui_sess)) {
      g_as_ui_gen++;
      g_as_ui_sess = 0;
      if (whole || alt)
        g_as_take_sess = 0;
      if (whole || mainst)
        g_as_main_sess = 0;
    }
  }
  orig(session, request, reason, done);
  if (as_on() && done) {
    char b[48];
    snprintf(b, sizeof b, "TEARDOWN done %d", *done);
    as_log(b);
  }
}

static int as_eq(const char *a, const char *b) {
  while (*a && *a == *b)
    a++, b++;
  return *a == *b;
}

int AirPlayReceiverSessionControl(void *session, u32 flags, void *command, void *qualifier, void *params, void **out) {
  static as_control_fn orig;
  if (!orig)
    orig = (as_control_fn)as_original("AirPlayReceiverSessionControl", (void *)AirPlayReceiverSessionControl);
  if (!orig)
    return -6735;
  if (!as_on())
    return orig(session, flags, command, qualifier, params, out);
  char c[48], h[128];
  as_text(command, c, sizeof c);
  /* iAPSendMessage (every ~50 ms with a route) and updateFeedback used up the 4000-line budget within 4 minutes of boot (car,
   * 2026-12-09): the first 5 of each and then every 500th are logged */
  if (as_eq(c, "iAPSendMessage") || as_eq(c, "updateFeedback")) {
    static u32 quiet_n[2];
    u32 n = ++quiet_n[c[0] == 'u'];
    if (n > 5 && n % 500)
      return orig(session, flags, command, qualifier, params, out);
  }
  snprintf(h, sizeof h, "CONTROL %s flags 0x%x params:", c, flags);
  as_log_obj(h, params);
  if (qualifier)
    as_log_obj("CONTROL qualifier:", qualifier);
  void *before = out ? *out : 0;
  int r = orig(session, flags, command, qualifier, params, out);
  if (out && *out != before && !r) {
    snprintf(h, sizeof h, "CONTROL %s -> %d, out:", c, r);
    as_log_obj(h, *out);
  } else {
    snprintf(h, sizeof h, "CONTROL %s -> %d", c, r);
    as_log(h);
  }
  return r;
}
