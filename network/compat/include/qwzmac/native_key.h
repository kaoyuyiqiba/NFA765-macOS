/* WPA2 password preparation in the management worker, before radio locks. */
#ifndef QWZMAC_NATIVE_KEY_H
#define QWZMAC_NATIVE_KEY_H
#include <qwzmac/attach.h>
#include <qwzmac/pbkdf2.h>
static inline int
qwzmac_native_wpa2_key(struct qwzmac_native_join *r)
{
    int error = EINVAL;
    if (r->secured != 1 || r->frequency_mhz || !r->ssid_len || r->ssid_len > 32 ||
        r->password_len < 8 || r->password_len > 63) goto done;
    for (unsigned i = 0; i < r->password_len; ++i)
        if (r->password[i] < 32 || r->password[i] > 126) goto done;
    error = pkcs5_pbkdf2((const char *)r->password, r->password_len,
        r->ssid, r->ssid_len, r->pmk, sizeof(r->pmk), 4096) ? EINVAL : 0;
done:
    explicit_bzero(r->password, sizeof(r->password));
    r->password_len = 0;
    if (error) explicit_bzero(r->pmk, sizeof(r->pmk));
    return error;
}
#endif
