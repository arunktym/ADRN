#include "Https.h"
#include "CaBundle.h"
#include "../hal/Log.h"
#include <esp_http_client.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <mbedtls/md.h>
#include <string.h>

namespace adrn {
// ---- bundle lookup (same layout as esp_crt_bundle: count, then [nameLen keyLen name key]...) ----
static const uint8_t **s_crts = nullptr; static int s_num = 0;
static void bundleInit() {
    if (s_crts) return;
    int num = CA_BUNDLE[0] << 8 | CA_BUNDLE[1];
    const uint8_t **crts = (const uint8_t **)malloc(sizeof(void *) * num); if (!crts) return;
    const uint8_t *p = CA_BUNDLE + 2;
    for (int i = 0; i < num; i++) { crts[i] = p; size_t nl = p[0] << 8 | p[1], kl = p[2] << 8 | p[3]; p += 4 + nl + kl; }
    s_num = num; s_crts = crts;                      // published only when complete: two tasks make HTTPS calls
}
// Find a bundle entry whose subject equals name (exact length match).
static const uint8_t *bundleFind(const uint8_t *name, size_t len, size_t &keyLen) {
    int lo = 0, hi = s_num - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2; const uint8_t *e = s_crts[mid]; size_t nl = e[0] << 8 | e[1];
        int c = memcmp(name, e + 4, len < nl ? len : nl); if (c == 0) c = (int)len - (int)nl;
        if (c == 0) { keyLen = e[2] << 8 | e[3]; return e + 4 + nl; }
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return nullptr;
}
static bool checkSignature(mbedtls_x509_crt *child, const uint8_t *key, size_t keyLen) {
    mbedtls_pk_context pk; mbedtls_pk_init(&pk);
    bool ok = false;
    if (mbedtls_pk_parse_public_key(&pk, key, keyLen) == 0) {
        const mbedtls_md_info_t *md = mbedtls_md_info_from_type(child->sig_md);
        unsigned char hash[MBEDTLS_MD_MAX_SIZE];
        if (md && mbedtls_md(md, child->tbs.p, child->tbs.len, hash) == 0)
            ok = mbedtls_pk_verify_ext(child->sig_pk, child->sig_opts, &pk, child->sig_md, hash, mbedtls_md_get_size(md), child->sig.p, child->sig.len) == 0;
    }
    mbedtls_pk_free(&pk);
    return ok;
}
static int verifyCb(void *, mbedtls_x509_crt *crt, int depth, uint32_t *flags) {
    uint32_t f = *flags & ~(uint32_t)MBEDTLS_X509_BADCERT_BAD_MD;
    if (f == 0) return 0;
    if (f != MBEDTLS_X509_BADCERT_NOT_TRUSTED) { Log.printf("[tls] depth %d flags 0x%x\n", depth, (unsigned)*flags); return 0; }
    size_t kl = 0; const uint8_t *key;
    // served cert is itself a trusted root (subject + public key match)?
    if ((key = bundleFind(crt->subject_raw.p, crt->subject_raw.len, kl)) && kl == crt->pk_raw.len && memcmp(key, crt->pk_raw.p, kl) == 0) { *flags = 0; return 0; }
    // issuer is a trusted root and signs this cert?
    if ((key = bundleFind(crt->issuer_raw.p, crt->issuer_raw.len, kl)) && checkSignature(crt, key, kl)) { *flags = 0; return 0; }
    Log.printf("[tls] untrusted chain at depth %d\n", depth);
    return MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
}
static mbedtls_x509_crt s_dummy; static bool s_dummyInit = false;
static esp_err_t attachBundle(void *conf) {
    bundleInit();
    if (!s_dummyInit) { mbedtls_x509_crt_init(&s_dummy); s_dummyInit = true; }
    mbedtls_ssl_config *c = (mbedtls_ssl_config *)conf;
    mbedtls_ssl_conf_ca_chain(c, &s_dummy, nullptr);        // forces the NOT_TRUSTED path into our callback
    mbedtls_ssl_conf_verify(c, verifyCb, nullptr);
    mbedtls_ssl_conf_authmode(c, MBEDTLS_SSL_VERIFY_REQUIRED);
    return ESP_OK;
}

// "TLS not verified" checks: the TLS layer refuses to connect with no verification method at all, so give it one
// that accepts any certificate.
static esp_err_t attachInsecure(void *conf) { mbedtls_ssl_conf_authmode((mbedtls_ssl_config *)conf, MBEDTLS_SSL_VERIFY_NONE); return ESP_OK; }

struct Ctx { String *body; size_t max; };
static esp_err_t onEvent(esp_http_client_event_t *e) {
    if (e->event_id == HTTP_EVENT_ON_DATA) { Ctx *x = (Ctx *)e->user_data; if (x->body && x->body->length() < x->max) { size_t n = e->data_len; if (x->body->length() + n > x->max) n = x->max - x->body->length(); x->body->concat((const char *)e->data, n); } }
    return ESP_OK;
}
HttpsResult httpsGet(const String &url, size_t maxBody, int timeoutMs, bool insecure, const char *userAgent) {
    HttpsResult r; Ctx ctx{ maxBody ? &r.body : nullptr, maxBody };
    esp_http_client_config_t cfg = {};
    cfg.url = url.c_str(); cfg.timeout_ms = timeoutMs; cfg.user_agent = userAgent; cfg.event_handler = onEvent; cfg.user_data = &ctx;
    cfg.buffer_size = 2048; cfg.buffer_size_tx = 1024; cfg.max_redirection_count = 3;
    if (url.startsWith("https://")) { if (insecure) { cfg.skip_cert_common_name_check = true; cfg.crt_bundle_attach = attachInsecure; } else cfg.crt_bundle_attach = attachBundle; }
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) { r.error = "bad URL"; return r; }
    uint32_t t0 = millis(); esp_err_t err = esp_http_client_perform(h); r.ms = millis() - t0;
    if (err == ESP_OK) r.status = esp_http_client_get_status_code(h);
    else { r.status = -1; r.error = err == ESP_ERR_HTTP_CONNECT ? "connection failed" : err == ESP_ERR_HTTP_FETCH_HEADER ? "no response" : err == ESP_ERR_HTTP_EAGAIN ? "timed out" : esp_err_to_name(err); }
    esp_http_client_cleanup(h);
    return r;
}
}
