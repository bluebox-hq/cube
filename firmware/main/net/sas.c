#include "net/sas.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "mbedtls/base64.h"
#include "mbedtls/md.h"

void sas_url_encode(const char *in, char *out, size_t cap)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *in && o + 4 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = HEX[c >> 4];
            out[o++] = HEX[c & 15];
        }
    }
    out[o] = '\0';
}

bool sas_token(
    const char *resource_uri, const char *key_b64, time_t expiry, const char *key_name, char *out, size_t cap)
{
    unsigned char key[128];
    size_t key_len = 0;
    if (mbedtls_base64_decode(key, sizeof(key), &key_len, (const unsigned char *)key_b64, strlen(key_b64)) !=
        0) {
        return false;
    }

    char resource_enc[256];
    sas_url_encode(resource_uri, resource_enc, sizeof(resource_enc));

    char to_sign[300];
    int n = snprintf(to_sign, sizeof(to_sign), "%s\n%lld", resource_enc, (long long)expiry);
    if (n <= 0 || n >= (int)sizeof(to_sign)) {
        return false;
    }

    unsigned char hmac[32];
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (mbedtls_md_hmac(md, key, key_len, (const unsigned char *)to_sign, (size_t)n, hmac) != 0) {
        return false;
    }

    unsigned char sig_b64[64];
    size_t sig_len = 0;
    if (mbedtls_base64_encode(sig_b64, sizeof(sig_b64), &sig_len, hmac, sizeof(hmac)) != 0) {
        return false;
    }
    sig_b64[sig_len] = '\0';
    char sig_enc[128];
    sas_url_encode((const char *)sig_b64, sig_enc, sizeof(sig_enc));

    n = snprintf(out, cap, "SharedAccessSignature sr=%s&sig=%s&se=%lld%s%s", resource_enc, sig_enc,
        (long long)expiry, key_name ? "&skn=" : "", key_name ? key_name : "");
    return n > 0 && n < (int)cap;
}
