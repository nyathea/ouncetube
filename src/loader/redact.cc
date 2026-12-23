#include "redact.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace {
bool IsWord(char c) { return isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool IsHex(char c) { return isxdigit(static_cast<unsigned char>(c)); }

// The length of a colon at p, also as links write it, or 0.
size_t Colon(const char* p) {
  if (*p == ':') return 1;
  if (!strncasecmp(p, "%3a", 3)) return 3;
  return strncasecmp(p, "%253a", 5) ? 0 : 5;
}

// Each returns the length of an address at p, or 0.
size_t Version4(const char* p) {
  const char* s = p;
  for (int part = 0; part < 4; ++part) {
    if (part && *s++ != '.') return 0;
    int value = 0, digits = 0;
    for (; isdigit(static_cast<unsigned char>(*s)) && digits < 4; ++digits) value = value * 10 + (*s++ - '0');
    if (!digits || digits > 3 || value > 255) return 0;
  }
  // A full stop may follow, but not one more part, as in a version number.
  if (IsWord(*s) || (*s == '.' && isdigit(static_cast<unsigned char>(s[1])))) return 0;
  return s - p;
}

size_t Version6(const char* p) {
  const char* s = p;
  int groups = 0, colons = 0;
  bool gap = false;  // A "::".
  for (;;) {
    int digits = 0;
    // The last 32 bits may be a version 4 address.
    if (const size_t n = colons ? Version4(s) : 0) {
      s += n, groups += 2;
      break;
    }
    while (IsHex(*s)) ++s, ++digits;
    if (digits > 4) return 0;
    if (digits) ++groups;
    const size_t colon = Colon(s);
    if (!colon) break;
    if (!digits && colons) gap = true;
    if (!digits && !colons && !Colon(s + colon)) return 0;
    // Punctuation after an address: "address 2001:db8::1: failed".
    if (digits && !IsHex(s[colon]) && !Colon(s + colon)) break;
    s += colon, ++colons;
  }
  if (IsWord(*s)) return 0;
  // "a::b" is more likely code. Public addresses start with a 2 or 3.
  if (strcspn(p, "0123456789") >= static_cast<size_t>(s - p)) return 0;
  return groups >= 2 && (gap || groups == 8) ? s - p : 0;
}

// The value of a link's "ip", whatever it looks like: ?ip=..., /ip/...
size_t Parameter(const char* p) {
  if (!strchr("?&/", *p) || strncmp(p + 1, "ip", 2) || !strchr("=/", p[3]) || !p[3]) return 0;
  return 4;
}

std::string RedactAddresses(const char* text) {
  std::string out;
  const char* kept = text;  // From here on it has yet to be copied.
  const auto replace = [&](const char* from, size_t length) {
    out.append(kept, from - kept);
    out += "[IP]";
    kept = from + length;
  };
  for (const char* p = text; *p;) {
    if (const size_t name = Parameter(p)) {
      p += name;
      if (const size_t length = strcspn(p, "&/?# \t\r\n\"'<>")) replace(p, length), p += length;
      continue;
    }
    // Not within a word or number, but %3D and the like may come before.
    const bool starts = p == text || (!IsWord(p[-1]) && !(p[-1] == '.' && p - 1 > text && isdigit(static_cast<unsigned char>(p[-2])))) ||
                        (p - text >= 3 && p[-3] == '%' && IsHex(p[-2]) && IsHex(p[-1]));
    if (starts && (IsHex(*p) || Colon(p))) {
      size_t length = Version4(p);
      if (!length) length = Version6(p);
      if (length) {
        replace(p, length), p += length;
        continue;
      }
    }
    ++p;
  }
  return out.append(kept);
}

constexpr char kHidden[] = "[hidden]";

bool EndsWith(const std::string& text, const char* end) {
  const size_t n = strlen(end);
  return text.size() >= n && !strcasecmp(text.c_str() + text.size() - n, end);
}

// Copies a link, which starts at p and has its host at `host`. Returns its end.
const char* VideoId(const char* p);
const char* Link(const char* p, const char* host, std::string* out) {
  const char* const end = p + strcspn(p, " \t\r\n\"'<>");
  const char* const path = host + strcspn(host, "/?# \t\r\n\"'<>");
  std::string name(host, path);
  out->append(p, host);
  const bool video = EndsWith(name, ".googlevideo.com");
  *out += video ? "[server].googlevideo.com" : name;
  if (path == end) return end;
  // Pictures of videos and people, and the segments that were looked up.
  if (video || EndsWith(name, ".ytimg.com") || EndsWith(name, ".ggpht.com") || EndsWith(name, ".googleusercontent.com") ||
      EndsWith(name, ".ajay.app")) {
    *out += *path;
    *out += kHidden;
    return end;
  }
  const char* const query = path + strcspn(path, "?# \t\r\n\"'<>");
  for (const char* s = path; s < query;) {
    if (const char* id = VideoId(s)) {
      out->append(s, id);
      *out += kHidden;
      s = id + 11;
    } else {
      *out += *s++;
    }
  }
  if (query != end) {
    *out += *query;
    *out += kHidden;
  }
  return end;
}

bool IsId(char c) { return IsWord(c) || c == '-'; }

// Where a video's ID starts, if p is the name before one, else null.
const char* VideoId(const char* p) {
  const char* s = nullptr;
  for (const char* name : {"video_id", "videoId", "docid", "watch?v", "watch%3Fv", "/vi/", "/vi_webp/", "/shorts/", "/embed/", "/live/"})
    if (!strncasecmp(p, name, strlen(name))) s = p + strlen(name);
  if (!s) return nullptr;
  // What may be between: = : quotes, spaces, and those as links write them.
  for (;;) {
    if (*s && strchr("=:\"'\\ ", *s)) ++s;
    else if (!strncasecmp(s, "%3D", 3) || !strncasecmp(s, "%22", 3) || !strncasecmp(s, "%3A", 3)) s += 3;
    else break;
  }
  size_t length = 0;
  while (IsId(s[length])) ++length;
  return length == 11 ? s : nullptr;
}

std::string RedactLinks(const char* text) {
  std::string out;
  for (const char* p = text; *p;) {
    if (!strncasecmp(p, "http", 4)) {
      const char* s = p + 4 + (tolower(static_cast<unsigned char>(p[4])) == 's');
      if (!strncmp(s, "://", 3)) {
        p = Link(p, s + 3, &out);
        continue;
      }
    }
    if (const char* id = VideoId(p)) {
      out.append(p, id);
      out += kHidden;
      p = id + 11;
      continue;
    }
    // A server's name on its own, such as rr4---sn-abc.
    if (IsId(*p) && (p == text || !IsId(p[-1]))) {
      const char* end = p;
      while (IsId(*end)) ++end;
      const std::string word(p, end);
      if (word.find("---sn-") != std::string::npos || !strncmp(p, "sn-", 3)) {
        out += "[server]";
        p = end;
        continue;
      }
    }
    out += *p++;
  }
  return out;
}
}  // namespace

std::string RedactLog(const char* text) { return RedactAddresses(RedactLinks(text).c_str()); }
