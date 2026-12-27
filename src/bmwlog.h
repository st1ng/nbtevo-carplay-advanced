// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// bmwlog.h: BMW's own CarPlay lines of the system log (sloginfo) for rghook.log, and so for "Save logs to USB". The KOMBI worker
// (rgkombi.cpp) already follows `sloginfo -w`; with debug_log / usb_log every line goes through here.
// The system log also holds the CarPlay Wi-Fi's name and password, Bluetooth addresses, phone names and positions, so this is an
// allow list with everything doubtful taken out, not a copy:
//   * only lines that name the iAP2 stack or the position feed (kTake);
//   * none that speak of Wi-Fi, keys, Bluetooth, names or numbers of a device (kDrop), and no hex dumps;
//   * of the rest: text in quotes, an NMEA sentence's fields, addresses, long digit / hex runs and decimals become '*'.
// No line is known from a car yet. At most kPerMinute lines a minute and kMax a session, so a chatty process neither fills the disk nor
// uses everything up before the moment that matters.
#pragma once

namespace bmwlog {

const unsigned kPerMinute = 60, kMax = 6000;
const char *const kTake[] = { "ipod", "iap2", "iap_", "nmea", "gpgga", "gprmc", "pascd", "locationinfo", "startlocation", "stoplocation",
                              "fffa", "fffb", "fffc" };
const char *const kDrop[] = { "wifi", "wi-fi", "wlan", "wpa", "ssid", "psk", "pass", "pwd", "key", "secret", "token", "credential",
                              "cert", "blue", "bdaddr", "bd_addr", "mac", "serial", "vin", "phone", "name", "number", "uuid", "udid",
                              "5702", "5703" };

inline char low(char c) {
  return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}
inline bool has(const char *s, const char *p) {  // p in lower case
  for (; *s; s++) {
    unsigned i = 0;
    while (p[i] && low(s[i]) == p[i])
      i++;
    if (!p[i])
      return true;
  }
  return false;
}
inline bool digit(char c) {
  return c >= '0' && c <= '9';
}
inline bool hex(char c) {
  return digit(c) || (low(c) >= 'a' && low(c) <= 'f');
}
inline bool word(char c) {
  return digit(c) || (low(c) >= 'a' && low(c) <= 'z');
}
// four two-digit hex groups in a row: a dump of a message (it may hold anything) or an address
inline bool dump(const char *s) {
  unsigned run = 0;
  for (unsigned i = 0; s[i];) {
    if (word(s[i])) {
      unsigned b = i;
      bool h = true;
      while (word(s[i]))
        h = hex(s[i++]) && h;
      if (h && i - b == 2) {
        if (++run >= 4)
          return true;
      } else
        run = 0;
    } else
      i++;
  }
  return false;
}
// the line without sloginfo's time ("Dec 18 10:12:13") into o; false = not one to keep
inline bool clean(const char *s, char *o, unsigned cap) {
  bool take = false;
  for (unsigned i = 0; i < sizeof kTake / sizeof *kTake && !take; i++)
    take = has(s, kTake[i]);
  if (!take)
    return false;
  for (unsigned i = 0; i < sizeof kDrop / sizeof *kDrop; i++)
    if (has(s, kDrop[i]))
      return false;
  unsigned colons = 0, p = 0;
  for (unsigned i = 0; s[i] && i < 20; i++)
    if (s[i] == ':' && ++colons == 2 && digit(s[i + 1]) && digit(s[i + 2])) {
      p = i + 3;
      break;
    }
  s += p;
  while (*s == ' ' || *s == '\t')
    s++;
  if (dump(s))
    return false;
  unsigned k = 0;
  for (unsigned i = 0; s[i] && k + 2 < cap;) {
    char c = s[i];
    if (c == '"' || c == '\'') {  // quoted text (to its end, or the line's)
      o[k++] = '*';
      i++;
      while (s[i] && s[i] != c)
        i++;
      if (s[i])
        i++;
    } else if (c == '$') {  // an NMEA sentence: its name only
      o[k++] = c;
      i++;
      while (word(s[i]) && k + 2 < cap)
        o[k++] = s[i++];
      if (s[i] == ',') {
        o[k++] = '*';
        while (s[i] && s[i] != ' ')
          i++;
      }
    } else if (word(c)) {
      unsigned b = i, d = 0;
      bool h = true;
      while (word(s[i]) || (s[i] == '.' && digit(s[i + 1]) && i > b && digit(s[i - 1]))) {  // a decimal is one word
        if (s[i] == '.')
          d += 8;
        else {
          h = hex(s[i]) && h;
          d += digit(s[i]);
        }
        i++;
      }
      if (d >= 6 || (h && d && i - b >= 8)) {
        o[k++] = '*';
      } else
        while (b < i && k + 2 < cap)
          o[k++] = s[b++];
    } else {
      o[k++] = c >= ' ' && c < 127 ? c : ' ';
      i++;
    }
  }
  o[k] = 0;
  return k > 0;
}

struct Budget {
  unsigned from, n, total, skipped;
  bool any;
  // may one more line go out at now (ms)? *left = lines left out in the minute that just ended (0 = none to speak of)
  bool take(unsigned now, unsigned *left) {
    *left = 0;
    if (!any || now - from >= 60000) {
      *left = skipped;
      any = true;
      from = now;
      n = skipped = 0;
    }
    if (n >= kPerMinute || total >= kMax) {
      skipped++;
      return false;
    }
    n++;
    total++;
    return true;
  }
};

}  // namespace bmwlog
