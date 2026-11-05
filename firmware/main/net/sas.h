#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// Builds an Azure shared access signature:
//   SharedAccessSignature sr=<resource>&sig=<sig>&se=<expiry>[&skn=<key_name>]
// `key_b64` is the base64 symmetric key. `key_name` may be NULL.
bool sas_token(const char *resource_uri, const char *key_b64, time_t expiry, const char *key_name, char *out,
    size_t cap);

// RFC 3986 percent-encoding of everything but unreserved characters.
void sas_url_encode(const char *in, char *out, size_t cap);
