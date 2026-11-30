/* altscreen.h — part of libcppinch.so (included at the end of pinch.c): a probe for CarPlay's alternate screen, test switch alt_screen.
 *
 * Does an iPhone ask this receiver for CarPlay's alternate screen, the instrument-cluster map (CarPlay Developer Guide: iOS 15.4 or
 * later, navigation apps that declare CPSupportsInstrumentClusterNavigationScene)? Connectivity's receiver (libconn_carplay.so, AirPlay
 * 280.33.8 in every NBT Evo ID6 image) announces one display and takes only the stream types 100..102 and 110: the switch in
 * AirPlayReceiverSessionSetup sends every other type, the alternate screen 111 among them, to "Unsupported stream type". A receiver
 * that has the feature announces a second display (type 111, with view areas) and the feature names; this probe does that and logs
 * what the iPhone asks for. It does not take the second stream: a SETUP for type 111 still goes to the stock code, which refuses it.
 *
 * Switch file alt_screen in the plugin's settings folder: "[width] [height] [extendedFeatures 0|1] [main type 0|1]"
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
static int g_as_w = 640, g_as_h = 480, g_as_ext, g_as_main_type = 1, g_as_lines;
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

/* the switch, once: 1 off, 2 on */
static int as_on(void) {
  if (g_as_state)
    return g_as_state == 2;
  int st = 1;
  if (flag_set("alt_screen")) {
    int v[4];
    int k = switch_numsn("alt_screen", v, 4);
    if (k >= 2 && v[0] >= 64 && v[0] <= 3840 && v[1] >= 64 && v[1] <= 2160) {
      g_as_w = v[0];
      g_as_h = v[1];
    }
    if (k >= 3)
      g_as_ext = v[2] >= 0 && v[2] <= 2 ? v[2] : 0;
    if (k >= 4)
      g_as_main_type = v[3] == 1;
    if (as_cf_load())
      st = 2;
    char b[128];
    snprintf(b, sizeof b, "altscreen: probe %s: alternate display %dx%d, extendedFeatures %d, main type %d", st == 2 ? "on" : "off",
             g_as_w, g_as_h, g_as_ext, g_as_main_type);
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
/* "<head> <object as text>" into the log */
static void as_log_obj(const char *head, const void *v) {
  static char buf[6000]; /* Connectivity calls these from one RTSP thread at a time; a race only garbles a log line */
  struct as_out o = { buf, 0, sizeof buf };
  as_put(&o, head);
  as_put(&o, " ");
  as_dump(&o, v, 0);
  as_log(buf);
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

static void *as_alt_display(void) {
  void *d = g_cf.dict_new(0, 0, g_cf.key_cb, g_cf.val_cb);
  if (!d)
    return 0;
  void *u = g_cf.str(0, AS_UUID, AS_UTF8);
  as_set(d, "uuid", u);
  if (u)
    g_cf.release(u);
  as_set_int(d, "type", AS_TYPE_ALT);
  as_set_int(d, "widthPixels", g_as_w);
  as_set_int(d, "heightPixels", g_as_h);
  as_set_int(d, "widthPhysical", udiv((u32)g_as_w * 254u, 2000u)); /* 200 dots an inch, in mm */
  as_set_int(d, "heightPhysical", udiv((u32)g_as_h * 254u, 2000u));
  as_set_int(d, "maxFPS", g_as_ext == 2 ? 60 : 30);
  as_set_int(d, "features", g_as_ext == 2 ? 10 : 0); /* LIVI: high-fidelity touch 0x08 | knobs 0x02 */
  if (g_as_ext == 2) {
    as_set_int(d, "primaryInputDevice", 3); /* knobs */
    as_set(d, "cornerMasks", g_cf.no);
    void *adj = g_cf.array_new(0, 0, g_cf.array_cb);
    as_set(d, "adjacentViewAreas", adj);
    if (adj)
      g_cf.release(adj);
    as_set_int(d, "uiAppearanceMode", 0);
    as_set_int(d, "uiAppearanceSetting", 0);
    as_set_int(d, "mapAppearanceMode", 0);
    as_set_int(d, "mapAppearanceSetting", 0);
  }
  void *view = as_rect(g_as_w, g_as_h, 0, 0), *safe = as_rect(g_as_w, g_as_h, 0, 0);
  void *views = g_cf.array_new(0, 0, g_cf.array_cb);
  if (view && safe && views) {
    as_set(view, "safeArea", safe);
    if (g_as_ext == 2) {
      as_set(view, "viewAreaTransitionControl", g_cf.no);
      as_set(view, "viewAreaSupportsFocusTransfer", g_cf.no);
    }
    g_cf.append(views, view);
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
  if (!arr || !main1 || !alt) {
    if (arr)
      g_cf.release(arr);
    if (main1)
      g_cf.release(main1);
    if (alt)
      g_cf.release(alt);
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
  g_cf.release(main1);
  g_cf.release(alt);
  g_cf.release(r); /* main0 belonged to r: not used after this */
  if (as_due()) {
    char b[128];
    snprintf(b, sizeof b, "displays: main %dx%d, alternate %dx%d added (%d entries)", (int)w, (int)h, g_as_w, g_as_h,
             (int)g_cf.count(arr));
    as_log(b);
  }
  as_log_obj("displays as sent:", arr);
  return arr;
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
  void *info = orig(a, b, c, err);
  if (!as_on() || !as_is(info, g_cf.dict_type()))
    return info;
  char line[256], t[48];
  int e = 0;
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

int AirPlayReceiverSessionSetup(void *session, void *request, void **response) {
  static as_setup_fn orig;
  if (!orig)
    orig = (as_setup_fn)as_original("AirPlayReceiverSessionSetup", (void *)AirPlayReceiverSessionSetup);
  if (!orig)
    return -6735;
  if (!as_on())
    return orig(session, request, response);
  char line[160];
  int n = snprintf(line, sizeof line, "SETUP");
  const void *streams = as_is(request, g_cf.dict_type()) ? as_get(request, "streams") : 0;
  if (as_is(streams, g_cf.array_type())) {
    n += snprintf(line + n, sizeof line - n, " streams");
    for (long i = 0; i < g_cf.count(streams) && n < (int)sizeof line - 40; i++) {
      const void *s = g_cf.at(streams, i);
      int e = 0;
      long long type = as_is(s, g_cf.dict_type()) ? as_get_int(s, "type", &e) : -1;
      n += snprintf(line + n, sizeof line - n, " %d%s", (int)type, type == AS_TYPE_ALT ? " (alternate screen)" : "");
    }
  } else
    n += snprintf(line + n, sizeof line - n, " session");
  as_log_obj("SETUP request:", request);
  void *before = response ? *response : 0; /* dumped only if the call set it: an unset out value may be anything */
  int r = orig(session, request, response);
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
    as_log_obj("SETUP response:", *response);
  }
  return r;
}

void AirPlayReceiverSessionTearDown(void *session, void *request, int reason, u8 *done) {
  static as_teardown_fn orig;
  if (!orig)
    orig = (as_teardown_fn)as_original("AirPlayReceiverSessionTearDown", (void *)AirPlayReceiverSessionTearDown);
  if (!orig)
    return;
  if (as_on()) {
    char h[64];
    snprintf(h, sizeof h, "TEARDOWN reason %d, request:", reason);
    as_log_obj(h, request);
  }
  orig(session, request, reason, done);
  if (as_on() && done) {
    char b[48];
    snprintf(b, sizeof b, "TEARDOWN done %d", *done);
    as_log(b);
  }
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
  snprintf(h, sizeof h, "CONTROL %s flags 0x%x params:", as_text(command, c, sizeof c), flags);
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
