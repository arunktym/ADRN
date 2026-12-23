// HTTPS fetch on the ESP-IDF HTTP client with our own trust-anchor check against CaBundle.h.
// Trust: a served certificate is accepted if its issuer is a bundle root (signature verified against
// the root's key), or if the certificate itself is a bundle root (same subject and public key), which
// handles chains that end in a cross-signed copy of a root the bundle already trusts.
#pragma once
#include <Arduino.h>
namespace adrn {
struct HttpsResult { int status = 0; String body; String error; uint32_t ms = 0; };
// GET url. maxBody 0 keeps no body (status only). insecure skips certificate checks.
HttpsResult httpsGet(const String &url, size_t maxBody, int timeoutMs, bool insecure = false, const char *userAgent = "ADRN/1.0");
}
