#include "json.h"

#include <stdlib.h>
#include <string.h>

struct Json::Reader {
  const char* at;
  const char* end;

  void Space() {
    while (at < end && (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t')) ++at;
  }
  bool Take(char c) {
    Space();
    if (at == end || *at != c) return false;
    ++at;
    return true;
  }

  bool Hex(uint32_t* code) {
    if (end - at < 4) return false;
    *code = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = *at++;
      const int digit = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
      if (digit < 0) return false;
      *code = *code << 4 | digit;
    }
    return true;
  }

  static void Add(uint32_t code, std::string* out) {
    if (code < 0x80) {
      *out += static_cast<char>(code);
      return;
    }
    const int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
    static const unsigned char kFirst[] = {0, 0xC0, 0xE0, 0xF0};
    *out += static_cast<char>(kFirst[more] | code >> (6 * more));
    for (int i = more - 1; i >= 0; --i) *out += static_cast<char>(0x80 | (code >> (6 * i) & 0x3F));
  }

  bool String(std::string* out) {
    if (!Take('"')) return false;
    while (at < end && *at != '"') {
      if (*at != '\\') {
        *out += *at++;
        continue;
      }
      if (++at == end) return false;
      const char c = *at++;
      if (c == 'u') {
        uint32_t code, low;
        if (!Hex(&code)) return false;
        if (code >= 0xD800 && code < 0xDC00) {  // Half of a pair.
          if (end - at < 6 || at[0] != '\\' || at[1] != 'u') return false;
          at += 2;
          if (!Hex(&low) || low < 0xDC00 || low > 0xDFFF) return false;
          code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        }
        Add(code, out);
      } else {
        const char* const kind = strchr("nrtbf", c);
        *out += kind && c ? "\n\r\t\b\f"[kind - "nrtbf"] : c;
      }
    }
    return at < end && *at++ == '"';
  }

  bool Value(Json* out, int depth) {
    Space();
    if (at == end || depth > 64) return false;
    if (*at == '"') {
      out->kind_ = kValue;
      return String(&out->text_);
    }
    if (*at == '{' || *at == '[') {
      const bool object = *at++ == '{';
      const char close = object ? '}' : ']';
      out->kind_ = object ? kObject : kArray;
      if (Take(close)) return true;
      do {
        if (object) {
          out->names_.emplace_back();
          Space();
          if (!String(&out->names_.back()) || !Take(':')) return false;
        }
        out->items_.emplace_back();
        if (!Value(&out->items_.back(), depth + 1)) return false;
      } while (Take(','));
      return Take(close);
    }
    const char* const start = at;
    while (at < end && !strchr(",]} \n\r\t", *at)) ++at;
    out->text_.assign(start, at);
    if (out->text_ == "null") {
      out->text_.clear();
      return true;
    }
    out->kind_ = kValue;
    return out->text_ == "true" || out->text_ == "false" || (!out->text_.empty() && strchr("-0123456789", out->text_[0]));
  }
};

Json Json::Parse(const std::string& text) {
  Reader reader{text.data(), text.data() + text.size()};
  Json json;
  if (!reader.Value(&json, 0)) return Json();
  reader.Space();
  return reader.at == reader.end ? json : Json();
}

const Json& Json::Nothing() {
  static const Json nothing;
  return nothing;
}

const Json& Json::operator[](const char* name) const {
  for (size_t i = 0; i < names_.size(); ++i)
    if (names_[i] == name) return items_[i];
  return Nothing();
}

double Json::Number(double otherwise) const { return text_.empty() || kind_ != kValue ? otherwise : strtod(text_.c_str(), nullptr); }
