#pragma once

#include <cstddef>
#include <cstdio>

// GitHub access rules shared by the firmware and the host tests.
//
// The token is optional. A public repo is read with no Authorization header.
// A private repo needs a fine-grained token with Contents: Read-only.
// The owner and repo are required: the firmware ships with both blank, and the
// user fills them in on the setup portal.

inline bool github_repo_configured(const char* owner, const char* repo) {
  return owner && owner[0] && repo && repo[0];
}

inline bool github_use_auth(const char* token) { return token && token[0]; }

// Writes the Authorization header line, or an empty string when no token is set.
// Returns false (and writes nothing) if the token does not fit.
inline bool github_auth_header(const char* token, char* out, size_t cap) {
  if (!out || cap == 0) return false;
  out[0] = 0;
  if (!github_use_auth(token)) return true;
  const int n = std::snprintf(out, cap, "Authorization: Bearer %s\r\n", token);
  if (n < 0 || static_cast<size_t>(n) >= cap) {
    out[0] = 0;
    return false;
  }
  return true;
}
