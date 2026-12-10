// LittleFS stand-in: files in memory, kept across a simulated restart.
#pragma once
#include <Arduino.h>
#include <memory>

struct SimFile;
class File : public Stream {
 public:
  File() {}
  File(std::shared_ptr<SimFile> f, bool write) : f_(f), w_(write) {}
  explicit operator bool() const { return (bool)f_; }
  size_t write(uint8_t c) override;
  size_t write(const uint8_t *b, size_t n) override;
  using Print::write;
  int available() override;
  int read() override;
  size_t read(uint8_t *buf, size_t n);
  int peek() override;
  bool seek(uint32_t pos);
  size_t position() const { return pos_; }
  size_t size() const;
  void close() { f_.reset(); }
 private:
  std::shared_ptr<SimFile> f_;
  bool w_ = false;
  size_t pos_ = 0;
};

class LittleFSFS {
 public:
  bool begin(bool formatOnFail = false);
  bool exists(const char *path);
  File open(const char *path, const char *mode);
  bool remove(const char *path);
  bool rename(const char *from, const char *to);
};
extern LittleFSFS LittleFS;
