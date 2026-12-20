#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Fixed RAM log. Oldest bytes fall off the front. copy() writes chronological
// text, so the newest line is at the bottom. Secrets registered with
// add_secret() are replaced with "***" before they are stored. A secret
// shorter than 4 characters is ignored so a tiny string cannot blank the log.
template <size_t Cap>
class LogBuf {
 public:
  static constexpr size_t kCapacity = Cap;
  static constexpr int kMaxSecrets = 4;
  static constexpr size_t kMaxSecret = 184;

  void clear() {
    start_ = 0;
    len_ = 0;
  }

  void add_secret(const char* secret) {
    if (!secret) return;
    const size_t n = std::strlen(secret);
    if (n < 4 || n >= kMaxSecret) return;
    for (int i = 0; i < secret_count_; ++i) {
      if (std::strcmp(secrets_[i], secret) == 0) return;
    }
    if (secret_count_ >= kMaxSecrets) return;
    std::memcpy(secrets_[secret_count_], secret, n + 1);
    secret_len_[secret_count_] = static_cast<uint8_t>(n);
    ++secret_count_;
  }

  void append(const char* data, size_t n) {
    if (!data || n == 0) return;
    char local[320];
    while (n) {
      size_t take = n;
      if (take > sizeof local - 1) take = sizeof local - 1;
      std::memcpy(local, data, take);
      local[take] = 0;
      size_t kept = take;
      mask(local, &kept);
      push(local, kept);
      data += take;
      n -= take;
    }
  }

  // Writes a NUL-terminated chronological copy. Drops the oldest bytes when
  // dst cannot hold the whole buffer. Returns the number of text bytes.
  size_t copy(char* dst, size_t cap) const {
    if (!dst || cap == 0) return 0;
    size_t room = cap - 1;
    size_t ncopy = len_ < room ? len_ : room;
    size_t skip = len_ - ncopy;
    size_t idx = (start_ + skip) % Cap;
    size_t first = Cap - idx;
    if (first > ncopy) first = ncopy;
    if (ncopy) std::memcpy(dst, data_ + idx, first);
    if (ncopy > first) std::memcpy(dst + first, data_, ncopy - first);
    dst[ncopy] = 0;
    return ncopy;
  }

  size_t size() const { return len_; }

 private:
  void push(const char* s, size_t n) {
    if (n == 0) return;
    if (n >= Cap) {
      s += n - Cap;
      n = Cap;
      start_ = 0;
      len_ = 0;
    } else if (len_ + n > Cap) {
      const size_t drop = len_ + n - Cap;
      start_ = (start_ + drop) % Cap;
      len_ -= drop;
    }
    const size_t tail = (start_ + len_) % Cap;
    size_t first = Cap - tail;
    if (first > n) first = n;
    std::memcpy(data_ + tail, s, first);
    if (n > first) std::memcpy(data_, s + first, n - first);
    len_ += n;
  }

  void mask(char* s, size_t* n) const {
    for (int i = 0; i < secret_count_; ++i) {
      const size_t sl = secret_len_[i];
      if (sl < 4 || *n < sl) continue;
      size_t pos = 0;
      while (pos + sl <= *n) {
        if (std::memcmp(s + pos, secrets_[i], sl) != 0) {
          ++pos;
          continue;
        }
        std::memmove(s + pos + 3, s + pos + sl, *n - (pos + sl));
        std::memcpy(s + pos, "***", 3);
        *n = *n - sl + 3;
        s[*n] = 0;
        pos += 3;
      }
    }
  }

  char data_[Cap] = {};
  size_t start_ = 0;
  size_t len_ = 0;
  char secrets_[kMaxSecrets][kMaxSecret] = {};
  uint8_t secret_len_[kMaxSecrets] = {};
  int secret_count_ = 0;
};
