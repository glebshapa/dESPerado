#pragma once

#include <string>

namespace netExport {

inline std::string html(const std::string& value) {
  std::string result;
  for (unsigned char c : value) {
    switch (c) {
      case '&': result += "&amp;"; break;
      case '<': result += "&lt;"; break;
      case '>': result += "&gt;"; break;
      case '"': result += "&quot;"; break;
      case '\'': result += "&#39;"; break;
      default: result += (c < 32 || c == 127) ? ' ' : static_cast<char>(c);
    }
  }
  return result;
}

inline std::string csv(const std::string& value) {
  std::string result = "\"";
  for (unsigned char c : value) {
    if (c <= 32 || c == 127) continue;
    if (c == '=' || c == '+' || c == '-' || c == '@') result += '\'';
    break;
  }
  for (unsigned char c : value) {
    if (c == '"') result += '"';
    result += (c < 32 || c == 127) ? ' ' : static_cast<char>(c);
  }
  result += '"';
  return result;
}

inline std::string url(const std::string& value) {
  const char* hex = "0123456789ABCDEF";
  std::string result;
  for (unsigned char c : value) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
      result += static_cast<char>(c);
    } else {
      result += '%';
      result += hex[c >> 4];
      result += hex[c & 15];
    }
  }
  return result;
}

inline bool visibleFileName(const std::string& value) {
  if (value.empty() || value.front() == '.' || value.size() > 255) return false;
  for (unsigned char c : value) {
    if (c < 32 || c == 127 || c == '/' || c == '\\') return false;
  }
  return true;
}

}  // namespace netExport
