// HTTP stand-in: requests go to the simulated server (sim_net.cpp).
#pragma once
#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <vector>
#include <utility>

class SimBodyStream : public Stream {
 public:
  void set(const std::string &s) { s_ = s; p_ = 0; }
  size_t write(uint8_t) override { return 0; }
  int available() override { return (int)(s_.size() - p_); }
  int read() override { return p_ < s_.size() ? (unsigned char)s_[p_++] : -1; }
  int peek() override { return p_ < s_.size() ? (unsigned char)s_[p_] : -1; }
 private:
  std::string s_; size_t p_ = 0;
};

class HTTPClient {
 public:
  void setTimeout(uint16_t ms) { timeout_ = ms; }
  void setConnectTimeout(int32_t) {}
  bool begin(WiFiClientSecure &, const String &url) { url_ = url.c_str(); headers_.clear(); return true; }
  bool begin(const String &url) { url_ = url.c_str(); headers_.clear(); return true; }
  void addHeader(const String &k, const String &v) { headers_.push_back({k.c_str(), v.c_str()}); }
  int POST(const String &body);
  int GET();
  String getString() { return String(reply_); }
  Stream &getStream() { stream_.set(reply_); return stream_; }
  int getSize() { return (int)reply_.size(); }
  void end() {}
 private:
  std::string url_, reply_;
  std::vector<std::pair<std::string, std::string>> headers_;
  uint16_t timeout_ = 5000;
  SimBodyStream stream_;
};
