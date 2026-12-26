// Reads JSON: enough for YouTube's answers. What is not there, or not of that
// kind, is an empty value.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

class Json {
 public:
  static Json Parse(const std::string& text);  // Empty if it is not JSON.

  const Json& operator[](const char* name) const;
  const Json& operator[](size_t index) const { return index < items_.size() ? items_[index] : Nothing(); }
  size_t size() const { return items_.size(); }
  bool Exists() const { return kind_ != kNothing; }
  bool True() const { return text_ == "true"; }
  const std::string& Text() const { return text_; }  // Of a string, a number, true or false.
  double Number(double otherwise = 0) const;  // YouTube has many as strings.

 private:
  enum Kind { kNothing, kValue, kArray, kObject };
  struct Reader;
  static const Json& Nothing();

  Kind kind_ = kNothing;
  std::string text_;
  std::vector<std::string> names_;
  std::vector<Json> items_;
};
