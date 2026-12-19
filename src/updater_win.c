#include "updater_win.h"

#include <bcrypt.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef BCRYPT_SHA256_ALGORITHM
#define BCRYPT_SHA256_ALGORITHM L"SHA256"
#endif

#ifndef BCRYPT_SUCCESS
#define BCRYPT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

#ifndef WINHTTP_OPTION_REDIRECT_POLICY
#define WINHTTP_OPTION_REDIRECT_POLICY 88
#endif

#ifndef WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP
#define WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP 1
#endif

#define KC_UPD_MAX_MANIFEST_BYTES (64U * 1024U)
#define KC_UPD_MAX_ZIP_BYTES      (16U * 1024U * 1024U)

typedef HINTERNET (WINAPI *kc_wh_open_fn)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
typedef HINTERNET (WINAPI *kc_wh_connect_fn)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
typedef HINTERNET (WINAPI *kc_wh_open_req_fn)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
typedef BOOL      (WINAPI *kc_wh_set_opt_fn)(HINTERNET, DWORD, LPVOID, DWORD);
typedef BOOL      (WINAPI *kc_wh_set_to_fn)(HINTERNET, int, int, int, int);
typedef BOOL      (WINAPI *kc_wh_send_req_fn)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
typedef BOOL      (WINAPI *kc_wh_recv_resp_fn)(HINTERNET, LPVOID);
typedef BOOL      (WINAPI *kc_wh_query_hdr_fn)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
typedef BOOL      (WINAPI *kc_wh_query_avail_fn)(HINTERNET, LPDWORD);
typedef BOOL      (WINAPI *kc_wh_read_fn)(HINTERNET, LPVOID, DWORD, LPDWORD);
typedef BOOL      (WINAPI *kc_wh_close_fn)(HINTERNET);
typedef BOOL      (WINAPI *kc_wh_crack_url_fn)(LPCWSTR, DWORD, DWORD, LPURL_COMPONENTSW);

typedef struct kc_wh_api {
    kc_wh_open_fn open;
    kc_wh_connect_fn connect;
    kc_wh_open_req_fn open_request;
    kc_wh_set_opt_fn set_option;
    kc_wh_set_to_fn set_timeouts;
    kc_wh_send_req_fn send_request;
    kc_wh_recv_resp_fn receive_response;
    kc_wh_query_hdr_fn query_headers;
    kc_wh_query_avail_fn query_data_available;
    kc_wh_read_fn read_data;
    kc_wh_close_fn close_handle;
    kc_wh_crack_url_fn crack_url;
} kc_wh_api_t;

typedef NTSTATUS (WINAPI *kc_bc_open_alg_fn)(BCRYPT_ALG_HANDLE *, LPCWSTR, LPCWSTR, ULONG);
typedef NTSTATUS (WINAPI *kc_bc_close_alg_fn)(BCRYPT_ALG_HANDLE, ULONG);
typedef NTSTATUS (WINAPI *kc_bc_create_hash_fn)(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE *, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *kc_bc_hash_data_fn)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *kc_bc_finish_hash_fn)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *kc_bc_destroy_hash_fn)(BCRYPT_HASH_HANDLE);
typedef NTSTATUS (WINAPI *kc_bc_gen_random_fn)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, ULONG);

typedef struct kc_bc_api {
    kc_bc_open_alg_fn open_algorithm_provider;
    kc_bc_close_alg_fn close_algorithm_provider;
    kc_bc_create_hash_fn create_hash;
    kc_bc_hash_data_fn hash_data;
    kc_bc_finish_hash_fn finish_hash;
    kc_bc_destroy_hash_fn destroy_hash;
    kc_bc_gen_random_fn gen_random;
} kc_bc_api_t;

static INIT_ONCE g_wh_init_once = INIT_ONCE_STATIC_INIT;
static kc_wh_api_t g_wh_api;
static INIT_ONCE g_bc_init_once = INIT_ONCE_STATIC_INIT;
static kc_bc_api_t g_bc_api;

static SRWLOCK g_upd_http_lock = SRWLOCK_INIT;
static HINTERNET g_upd_active_req = NULL;

static void kc_upd_load_proc(HMODULE mod, const char *name, void *dst_ptr, size_t dst_sz) {
    FARPROC proc = GetProcAddress(mod, name);
    if (proc && dst_sz == sizeof(proc)) {
        memcpy(dst_ptr, &proc, sizeof(proc));
    }
}

static BOOL CALLBACK kc_init_wh_api_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    HMODULE mod = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) {
        return TRUE;
    }
    kc_wh_api_t a;
    memset(&a, 0, sizeof(a));
    kc_upd_load_proc(mod, "WinHttpOpen", &a.open, sizeof(a.open));
    kc_upd_load_proc(mod, "WinHttpConnect", &a.connect, sizeof(a.connect));
    kc_upd_load_proc(mod, "WinHttpOpenRequest", &a.open_request, sizeof(a.open_request));
    kc_upd_load_proc(mod, "WinHttpSetOption", &a.set_option, sizeof(a.set_option));
    kc_upd_load_proc(mod, "WinHttpSetTimeouts", &a.set_timeouts, sizeof(a.set_timeouts));
    kc_upd_load_proc(mod, "WinHttpSendRequest", &a.send_request, sizeof(a.send_request));
    kc_upd_load_proc(mod, "WinHttpReceiveResponse", &a.receive_response, sizeof(a.receive_response));
    kc_upd_load_proc(mod, "WinHttpQueryHeaders", &a.query_headers, sizeof(a.query_headers));
    kc_upd_load_proc(mod, "WinHttpQueryDataAvailable", &a.query_data_available, sizeof(a.query_data_available));
    kc_upd_load_proc(mod, "WinHttpReadData", &a.read_data, sizeof(a.read_data));
    kc_upd_load_proc(mod, "WinHttpCloseHandle", &a.close_handle, sizeof(a.close_handle));
    kc_upd_load_proc(mod, "WinHttpCrackUrl", &a.crack_url, sizeof(a.crack_url));

    if (a.open && a.connect && a.open_request && a.set_option && a.set_timeouts &&
        a.send_request && a.receive_response && a.query_headers &&
        a.query_data_available && a.read_data && a.close_handle && a.crack_url) {
        g_wh_api = a;
    } else {
        FreeLibrary(mod);
    }
    return TRUE;
}

static const kc_wh_api_t *kc_get_wh_api(void) {
    InitOnceExecuteOnce(&g_wh_init_once, kc_init_wh_api_cb, NULL, NULL);
    return g_wh_api.open ? &g_wh_api : NULL;
}

static BOOL CALLBACK kc_init_bc_api_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    HMODULE mod = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) {
        return TRUE;
    }
    kc_bc_api_t a;
    memset(&a, 0, sizeof(a));
    kc_upd_load_proc(mod, "BCryptOpenAlgorithmProvider", &a.open_algorithm_provider, sizeof(a.open_algorithm_provider));
    kc_upd_load_proc(mod, "BCryptCloseAlgorithmProvider", &a.close_algorithm_provider, sizeof(a.close_algorithm_provider));
    kc_upd_load_proc(mod, "BCryptCreateHash", &a.create_hash, sizeof(a.create_hash));
    kc_upd_load_proc(mod, "BCryptHashData", &a.hash_data, sizeof(a.hash_data));
    kc_upd_load_proc(mod, "BCryptFinishHash", &a.finish_hash, sizeof(a.finish_hash));
    kc_upd_load_proc(mod, "BCryptDestroyHash", &a.destroy_hash, sizeof(a.destroy_hash));
    kc_upd_load_proc(mod, "BCryptGenRandom", &a.gen_random, sizeof(a.gen_random));

    if (a.open_algorithm_provider && a.close_algorithm_provider &&
        a.create_hash && a.hash_data && a.finish_hash && a.destroy_hash) {
        g_bc_api = a;
    } else {
        FreeLibrary(mod);
    }
    return TRUE;
}

static const kc_bc_api_t *kc_get_bc_api(void) {
    InitOnceExecuteOnce(&g_bc_init_once, kc_init_bc_api_cb, NULL, NULL);
    return g_bc_api.open_algorithm_provider ? &g_bc_api : NULL;
}

void kc_updater_cancel_active_http(void) {
    const kc_wh_api_t *wh = kc_get_wh_api();
    if (!wh) {
        return;
    }
    /* Close only the active request handle under lock; kc_http_fetch owns h_conn/h_sess. */
    AcquireSRWLockExclusive(&g_upd_http_lock);
    HINTERNET req = g_upd_active_req;
    g_upd_active_req = NULL;
    ReleaseSRWLockExclusive(&g_upd_http_lock);
    if (req) {
        wh->close_handle(req);
    }
}

static bool kc_upd_cancelled(HANDLE stop_event) {
    return stop_event && WaitForSingleObject(stop_event, 0) == WAIT_OBJECT_0;
}

static void kc_upd_set_err(wchar_t err[192], const wchar_t *msg) {
    if (!err) {
        return;
    }
    wcsncpy(err, msg ? msg : L"Update error", 191);
    err[191] = L'\0';
}

typedef struct kc_http_sink {
    char *mem_buf;
    size_t mem_len;
    size_t mem_cap;
    HANDLE file;
    const kc_bc_api_t *bc;
    BCRYPT_HASH_HANDLE hash_h;
    size_t max_bytes;
} kc_http_sink_t;

static bool kc_http_fetch(const wchar_t *url,
                          kc_http_sink_t *sink,
                          HANDLE stop_event,
                          DWORD *out_http_status,
                          wchar_t err[192]) {
    if (out_http_status) {
        *out_http_status = 0U;
    }
    const kc_wh_api_t *wh = kc_get_wh_api();
    if (!wh) {
        kc_upd_set_err(err, L"Windows HTTP library (winhttp.dll) unavailable.");
        return false;
    }

    wchar_t host[256] = L"";
    wchar_t path[1024] = L"";
    URL_COMPONENTSW uc;
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = (DWORD)(sizeof(host) / sizeof(host[0]));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = (DWORD)(sizeof(path) / sizeof(path[0]));

    if (!wh->crack_url(url, 0U, 0U, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS || host[0] == L'\0') {
        kc_upd_set_err(err, L"Invalid HTTPS update URL.");
        return false;
    }

    if (kc_upd_cancelled(stop_event)) {
        kc_upd_set_err(err, L"Cancelled.");
        return false;
    }

    HINTERNET h_sess = wh->open(L"KeychronMouseSuite/2.1",
                                WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS,
                                0U);
    if (!h_sess) {
        h_sess = wh->open(L"KeychronMouseSuite/2.1",
                          WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS,
                          0U);
    }
    if (!h_sess) {
        kc_upd_set_err(err, L"Failed to open WinHTTP session.");
        return false;
    }

    wh->set_timeouts(h_sess, 10000, 8000, 10000, 20000);
    DWORD sec_protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000U; /* TLS 1.2 + 1.3 */
    if (!wh->set_option(h_sess, WINHTTP_OPTION_SECURE_PROTOCOLS, &sec_protos, sizeof(sec_protos))) {
        sec_protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        (void)wh->set_option(h_sess, WINHTTP_OPTION_SECURE_PROTOCOLS, &sec_protos, sizeof(sec_protos));
    }

    HINTERNET h_conn = wh->connect(h_sess, host, uc.nPort, 0U);
    if (!h_conn) {
        wh->close_handle(h_sess);
        kc_upd_set_err(err, L"Could not connect to GitHub.");
        return false;
    }

    HINTERNET h_req = wh->open_request(
        h_conn, L"GET", path[0] ? path : L"/", NULL,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!h_req) {
        wh->close_handle(h_conn);
        wh->close_handle(h_sess);
        kc_upd_set_err(err, L"Could not create HTTPS request.");
        return false;
    }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!wh->set_option(h_req, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir))) {
        wh->close_handle(h_req);
        wh->close_handle(h_conn);
        wh->close_handle(h_sess);
        kc_upd_set_err(err, L"Failed to enforce HTTPS redirect policy.");
        return false;
    }

    AcquireSRWLockExclusive(&g_upd_http_lock);
    g_upd_active_req = h_req;
    ReleaseSRWLockExclusive(&g_upd_http_lock);

    bool ok = false;
    if (kc_upd_cancelled(stop_event)) {
        kc_upd_set_err(err, L"Cancelled.");
        goto cleanup;
    }
    if (!wh->send_request(h_req, WINHTTP_NO_ADDITIONAL_HEADERS, 0U, WINHTTP_NO_REQUEST_DATA, 0U, 0U, 0U) ||
        !wh->receive_response(h_req, NULL)) {
        kc_upd_set_err(err, kc_upd_cancelled(stop_event) ? L"Cancelled."
                                                         : L"Network error contacting GitHub Releases.");
        goto cleanup;
    }

    DWORD status_code = 0U;
    DWORD sc_sz = sizeof(status_code);
    BOOL got_status = wh->query_headers(h_req,
                                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX,
                                        &status_code, &sc_sz, WINHTTP_NO_HEADER_INDEX);
    if (got_status && out_http_status) {
        *out_http_status = status_code;
    }
    if (!got_status || status_code < 200U || status_code >= 300U) {
        if (got_status && status_code == 404U) {
            kc_upd_set_err(err, L"No published release manifest found on GitHub yet (HTTP 404).");
        } else if (err) {
            _snwprintf(err, 192, L"GitHub returned HTTP %lu.", (unsigned long)status_code);
            err[191] = L'\0';
        }
        goto cleanup;
    }

    size_t total = 0U;
    uint8_t chunk[16384];
    for (;;) {
        if (kc_upd_cancelled(stop_event)) {
            kc_upd_set_err(err, L"Cancelled.");
            goto cleanup;
        }
        DWORD avail = 0U;
        if (!wh->query_data_available(h_req, &avail)) {
            kc_upd_set_err(err, L"Download interrupted.");
            goto cleanup;
        }
        if (avail == 0U) {
            ok = true;
            break;
        }
        DWORD to_read = (avail > (DWORD)sizeof(chunk)) ? (DWORD)sizeof(chunk) : avail;
        DWORD read_n = 0U;
        if (!wh->read_data(h_req, chunk, to_read, &read_n)) {
            kc_upd_set_err(err, L"Failed reading response body.");
            goto cleanup;
        }
        if (read_n == 0U) {
            ok = true;
            break;
        }
        if (total + (size_t)read_n > sink->max_bytes) {
            kc_upd_set_err(err, L"Downloaded file exceeds size limit.");
            goto cleanup;
        }
        total += (size_t)read_n;

        if (sink->mem_buf) {
            if (sink->mem_len + (size_t)read_n >= sink->mem_cap) {
                kc_upd_set_err(err, L"Manifest exceeds buffer limit.");
                goto cleanup;
            }
            memcpy(sink->mem_buf + sink->mem_len, chunk, (size_t)read_n);
            sink->mem_len += (size_t)read_n;
            sink->mem_buf[sink->mem_len] = '\0';
        }
        if (sink->file != INVALID_HANDLE_VALUE) {
            DWORD written = 0U;
            if (!WriteFile(sink->file, chunk, read_n, &written, NULL) || written != read_n) {
                kc_upd_set_err(err, L"Failed writing update file to temp storage.");
                goto cleanup;
            }
        }
        if (sink->bc && sink->hash_h) {
            if (!BCRYPT_SUCCESS(sink->bc->hash_data(sink->hash_h, chunk, read_n, 0U))) {
                kc_upd_set_err(err, L"SHA-256 hashing failed.");
                goto cleanup;
            }
        }
    }

cleanup:
    AcquireSRWLockExclusive(&g_upd_http_lock);
    HINTERNET cr_req = g_upd_active_req;
    g_upd_active_req = NULL;
    ReleaseSRWLockExclusive(&g_upd_http_lock);
    if (cr_req) {
        wh->close_handle(cr_req);
    }
    wh->close_handle(h_conn);
    wh->close_handle(h_sess);
    return ok;
}

static void kc_format_sha256_hex(const uint8_t digest[32], char out_hex[65]) {
    static const char k_hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 32U; ++i) {
        out_hex[i * 2U] = k_hex[(digest[i] >> 4) & 0x0FU];
        out_hex[i * 2U + 1U] = k_hex[digest[i] & 0x0FU];
    }
    out_hex[64] = '\0';
}

bool kc_updater_sha256_file(const wchar_t *path, char out_hex[65]) {
    if (!path || !out_hex) {
        return false;
    }
    out_hex[0] = '\0';
    const kc_bc_api_t *bc = kc_get_bc_api();
    if (!bc) {
        return false;
    }
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }

    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash_h = NULL;
    bool ok = false;
    if (!BCRYPT_SUCCESS(bc->open_algorithm_provider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0U))) {
        CloseHandle(f);
        return false;
    }
    if (!BCRYPT_SUCCESS(bc->create_hash(alg, &hash_h, NULL, 0U, NULL, 0U, 0U))) {
        bc->close_algorithm_provider(alg, 0U);
        CloseHandle(f);
        return false;
    }

    uint8_t buf[16384];
    DWORD read_n = 0U;
    bool read_ok = true;
    for (;;) {
        if (!ReadFile(f, buf, (DWORD)sizeof(buf), &read_n, NULL)) {
            read_ok = false;
            break;
        }
        if (read_n == 0U) {
            break;
        }
        if (!BCRYPT_SUCCESS(bc->hash_data(hash_h, buf, read_n, 0U))) {
            read_ok = false;
            break;
        }
    }
    if (read_ok) {
        uint8_t digest[32];
        if (BCRYPT_SUCCESS(bc->finish_hash(hash_h, digest, (ULONG)sizeof(digest), 0U))) {
            kc_format_sha256_hex(digest, out_hex);
            ok = true;
        }
    }

    bc->destroy_hash(hash_h);
    bc->close_algorithm_provider(alg, 0U);
    CloseHandle(f);
    return ok;
}

static bool kc_fetch_manifest_with_retry(const wchar_t *url,
                                         kc_http_sink_t *sink,
                                         HANDLE stop_event,
                                         DWORD *out_status,
                                         wchar_t err[192]) {
    DWORD last_status = 0U;
    for (uint32_t attempt = 0U; attempt < 3U; ++attempt) {
        sink->mem_len = 0U;
        if (sink->mem_buf) {
            sink->mem_buf[0] = '\0';
        }
        if (err) {
            err[0] = L'\0';
        }
        DWORD status = 0U;
        if (kc_http_fetch(url, sink, stop_event, &status, err)) {
            if (out_status) *out_status = status;
            return true;
        }
        last_status = status;
        /* Do not retry deterministic 4xx client errors (e.g. HTTP 404). */
        if ((status >= 400U && status < 500U) ||
            kc_upd_cancelled(stop_event) ||
            attempt + 1U >= 3U) {
            break;
        }
        if (stop_event) {
            if (WaitForSingleObject(stop_event, 400U) == WAIT_OBJECT_0) {
                kc_upd_set_err(err, L"Cancelled.");
                break;
            }
        } else {
            Sleep(400U);
        }
    }
    if (out_status) *out_status = last_status;
    return false;
}

kc_update_check_result_t kc_updater_check_latest(const char *current_ver_str, HANDLE stop_event) {
    kc_update_check_result_t res;
    memset(&res, 0, sizeof(res));

    kc_semver_t local_ver;
    if (!kc_parse_semver(current_ver_str, &local_ver)) {
        kc_upd_set_err(res.error, L"Invalid local version.");
        return res;
    }

    char *json = (char *)calloc(1, KC_UPD_MAX_MANIFEST_BYTES + 1U);
    if (!json) {
        kc_upd_set_err(res.error, L"Out of memory.");
        return res;
    }

    kc_http_sink_t sink;
    memset(&sink, 0, sizeof(sink));
    sink.mem_buf = json;
    sink.mem_cap = KC_UPD_MAX_MANIFEST_BYTES + 1U;
    sink.file = INVALID_HANDLE_VALUE;
    sink.max_bytes = KC_UPD_MAX_MANIFEST_BYTES;

    DWORD http_status = 0U;
    bool ok_fetch = kc_fetch_manifest_with_retry(KC_UPDATE_MANIFEST_URL, &sink, stop_event,
                                                 &http_status, res.error);
    if (!ok_fetch && http_status == 404U && !kc_upd_cancelled(stop_event)) {
        wchar_t legacy_err[192] = L"";
        DWORD legacy_status = 0U;
        if (kc_fetch_manifest_with_retry(KC_UPDATE_LEGACY_MANIFEST_URL, &sink, stop_event,
                                         &legacy_status, legacy_err)) {
            ok_fetch = true;
            res.error[0] = L'\0';
        }
    }
    if (!ok_fetch) {
        free(json);
        return res;
    }

    if (!kc_parse_scoop_manifest(json, sink.mem_len, &res.release)) {
        free(json);
        kc_upd_set_err(res.error, L"Release manifest format not recognized.");
        return res;
    }
    free(json);

    res.ok = true;
    res.update_available = (kc_compare_semver(res.release.version, local_ver) > 0);
    return res;
}

static volatile LONG g_kc_upd_probe_seq = 0;

static bool kc_dir_is_writable(const wchar_t *dir) {
    wchar_t probe[MAX_PATH];
    LONG seq = InterlockedIncrement(&g_kc_upd_probe_seq);
    int pn = _snwprintf(probe, MAX_PATH, L"%ls\\.kc_upd_test_%lu_%lu_%ld.tmp",
                        dir, (unsigned long)GetCurrentProcessId(),
                        (unsigned long)GetCurrentThreadId(), (long)seq);
    if (pn <= 0 || pn >= MAX_PATH) {
        return false;
    }
    probe[MAX_PATH - 1] = L'\0';
    HANDLE h = CreateFileW(probe, GENERIC_WRITE, 0U, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT,
                           NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    CloseHandle(h);
    return true;
}

static bool kc_file_exists_nonempty_regular(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) {
        return false;
    }
    if ((fad.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0U) {
        return false;
    }
    return fad.nFileSizeHigh > 0U || fad.nFileSizeLow > 0U;
}

static bool kc_run_hidden_proc(const wchar_t *app_exe,
                               wchar_t *cmd_line,
                               const wchar_t *cwd_dir,
                               DWORD timeout_ms,
                               HANDLE stop_event) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    memset(&pi, 0, sizeof(pi));

    if (!CreateProcessW(app_exe, cmd_line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, cwd_dir, &si, &pi)) {
        return false;
    }
    HANDLE waits[2] = {pi.hProcess, stop_event};
    DWORD n_waits = stop_event ? 2U : 1U;
    DWORD wres = WaitForMultipleObjects(n_waits, waits, FALSE, timeout_ms);
    DWORD exit_code = 1U;
    bool ok = (wres == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code == 0U);
    if (wres != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1U);
        WaitForSingleObject(pi.hProcess, 3000U);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

static void kc_delete_tree_dir_depth(const wchar_t *dir, int depth) {
    if (!dir || !dir[0] || depth > 32) {
        return;
    }
    DWORD dir_attr = GetFileAttributesW(dir);
    if (dir_attr == INVALID_FILE_ATTRIBUTES) {
        return;
    }
    if ((dir_attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
        if ((dir_attr & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
            RemoveDirectoryW(dir);
        } else {
            DeleteFileW(dir);
        }
        return;
    }
    if ((dir_attr & FILE_ATTRIBUTE_DIRECTORY) == 0U) {
        SetFileAttributesW(dir, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(dir);
        return;
    }

    wchar_t pat[MAX_PATH];
    int pn = _snwprintf(pat, MAX_PATH, L"%ls\\*", dir);
    if (pn <= 0 || pn >= MAX_PATH) {
        return;
    }
    pat[MAX_PATH - 1] = L'\0';
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            wchar_t child[MAX_PATH];
            int cn = _snwprintf(child, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
            if (cn > 0 && cn < MAX_PATH) {
                child[MAX_PATH - 1] = L'\0';
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
                    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
                        RemoveDirectoryW(child);
                    } else {
                        DeleteFileW(child);
                    }
                } else if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
                    kc_delete_tree_dir_depth(child, depth + 1);
                } else {
                    SetFileAttributesW(child, FILE_ATTRIBUTE_NORMAL);
                    DeleteFileW(child);
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(dir, FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryW(dir);
}

void kc_updater_cleanup_dir(const wchar_t *work_dir) {
    kc_delete_tree_dir_depth(work_dir, 0);
}

static bool kc_is_valid_upd_work_dir(const wchar_t *install_dir, const wchar_t *work_dir) {
    if (!install_dir || !install_dir[0] || !work_dir || !work_dir[0]) {
        return false;
    }
    size_t ilen = wcslen(install_dir);
    if (ilen == 0U || install_dir[ilen - 1U] == L'\\' ||
        _wcsnicmp(work_dir, install_dir, ilen) != 0 || work_dir[ilen] != L'\\') {
        return false;
    }
    const wchar_t *leaf = work_dir + ilen + 1U;
    if (_wcsnicmp(leaf, L".kc_upd_", 8U) != 0 || leaf[8] == L'\0') {
        return false;
    }
    for (const wchar_t *p = leaf + 8U; *p != L'\0'; ++p) {
        bool ok_ch = (*p >= L'0' && *p <= L'9') ||
                     (*p >= L'a' && *p <= L'f') ||
                     (*p >= L'A' && *p <= L'F') ||
                     (*p == L'_');
        if (!ok_ch) {
            return false;
        }
    }
    DWORD iattr = GetFileAttributesW(install_dir);
    DWORD wattr = GetFileAttributesW(work_dir);
    if (iattr == INVALID_FILE_ATTRIBUTES || wattr == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    if ((iattr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != FILE_ATTRIBUTE_DIRECTORY) {
        return false;
    }
    if ((wattr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != FILE_ATTRIBUTE_DIRECTORY) {
        return false;
    }
    return true;
}

static bool kc_is_allowed_stage_file(const wchar_t *name) {
    if (!name || !name[0]) {
        return false;
    }
    return _wcsicmp(name, L"keychron-battery-tray.exe") == 0 ||
           _wcsicmp(name, L"keychron-battery.exe") == 0 ||
           _wcsicmp(name, L"keychron-mouse-gui.exe") == 0 ||
           _wcsicmp(name, L"README.md") == 0 ||
           _wcsicmp(name, L"LICENSE") == 0;
}

static bool kc_stage_validate_allowlist(const wchar_t *dir) {
    if (!dir || !dir[0]) return false;
    DWORD attr = GetFileAttributesW(dir);
    if (attr == INVALID_FILE_ATTRIBUTES ||
        (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != FILE_ATTRIBUTE_DIRECTORY) {
        return false;
    }
    wchar_t pat[MAX_PATH];
    int pn = _snwprintf(pat, MAX_PATH, L"%ls\\*", dir);
    if (pn <= 0 || pn >= MAX_PATH) return false;
    pat[MAX_PATH - 1] = L'\0';
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    size_t exe_count = 0U;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if ((fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0U) {
            ok = false;
            break;
        }
        if (!kc_is_allowed_stage_file(fd.cFileName)) {
            ok = false;
            break;
        }
        exe_count++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok && exe_count > 0U;
}

kc_update_install_result_t kc_updater_prepare_install(const kc_release_info_t *release,
                                                      HANDLE stop_event) {
    kc_update_install_result_t res;
    memset(&res, 0, sizeof(res));
    if (!release || !kc_validate_release_url(release->download_url) || strlen(release->sha256_hex) != 64U) {
        kc_upd_set_err(res.error, L"Invalid release metadata.");
        return res;
    }

    wchar_t cur_exe[MAX_PATH];
    DWORD cur_len = GetModuleFileNameW(NULL, cur_exe, MAX_PATH);
    if (cur_len == 0U || cur_len >= MAX_PATH) {
        kc_upd_set_err(res.error, L"Could not locate current executable.");
        return res;
    }
    wcsncpy(res.install_dir, cur_exe, MAX_PATH - 1U);
    res.install_dir[MAX_PATH - 1U] = L'\0';
    wchar_t *slash = wcsrchr(res.install_dir, L'\\');
    if (!slash) {
        kc_upd_set_err(res.error, L"Invalid executable directory.");
        return res;
    }
    *slash = L'\0';

    size_t idir_len = wcslen(res.install_dir);
    if (idir_len == 0U || idir_len >= MAX_PATH - 88U) {
        kc_upd_set_err(res.error, L"Install directory path too long.");
        return res;
    }
    if (!kc_dir_is_writable(res.install_dir)) {
        kc_upd_set_err(res.error, L"Install folder is read-only. Run as Administrator or update manually.");
        return res;
    }

    const kc_bc_api_t *bc = kc_get_bc_api();
    if (!bc) {
        kc_upd_set_err(res.error, L"Windows CNG library (bcrypt.dll) unavailable.");
        return res;
    }

    uint64_t rand64 = ((uint64_t)GetTickCount64() << 16) ^ (uint64_t)GetCurrentProcessId();
    if (bc->gen_random) {
        (void)bc->gen_random(NULL, (PUCHAR)&rand64, (ULONG)sizeof(rand64),
                             0x00000002U /* BCRYPT_USE_SYSTEM_PREFERRED_RNG */);
    }
    int wn = _snwprintf(res.work_dir, MAX_PATH, L"%ls\\.kc_upd_%lu_%016llx",
                        res.install_dir, (unsigned long)GetCurrentProcessId(),
                        (unsigned long long)rand64);
    if (wn <= 0 || wn >= MAX_PATH) {
        kc_upd_set_err(res.error, L"Staging path overflow.");
        return res;
    }
    res.work_dir[MAX_PATH - 1] = L'\0';

    wchar_t stage_dir[MAX_PATH];
    wchar_t zip_path[MAX_PATH];
    int sdn = _snwprintf(stage_dir, MAX_PATH, L"%ls\\stage", res.work_dir);
    int zpn = _snwprintf(zip_path, MAX_PATH, L"%ls\\update.zip", res.work_dir);
    if (sdn <= 0 || sdn >= MAX_PATH - 32 || zpn <= 0 || zpn >= MAX_PATH) {
        kc_upd_set_err(res.error, L"Staging path overflow.");
        return res;
    }

    if (!CreateDirectoryW(res.work_dir, NULL)) {
        kc_upd_set_err(res.error, L"Could not create staging directory.");
        return res;
    }
    if (!CreateDirectoryW(stage_dir, NULL)) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Could not create extract directory.");
        return res;
    }

    wchar_t url_w[512];
    if (MultiByteToWideChar(CP_UTF8, 0, release->download_url, -1, url_w, 512) <= 0) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Invalid release download URL.");
        return res;
    }

    HANDLE zf = CreateFileW(zip_path, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, NULL);
    if (zf == INVALID_HANDLE_VALUE) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Could not create staging zip file.");
        return res;
    }

    BCRYPT_ALG_HANDLE alg = NULL;
    if (!BCRYPT_SUCCESS(bc->open_algorithm_provider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0U))) {
        CloseHandle(zf);
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Failed to initialize SHA-256.");
        return res;
    }

    bool fetched = false;
    bool hashed = false;
    uint8_t digest[32];
    memset(digest, 0, sizeof(digest));

    for (uint32_t attempt = 0U; attempt < 3U; ++attempt) {
        BCRYPT_HASH_HANDLE hash_h = NULL;
        if (!BCRYPT_SUCCESS(bc->create_hash(alg, &hash_h, NULL, 0U, NULL, 0U, 0U))) {
            kc_upd_set_err(res.error, L"Failed to allocate SHA-256 hash.");
            break;
        }
        SetFilePointer(zf, 0, NULL, FILE_BEGIN);
        SetEndOfFile(zf);

        kc_http_sink_t sink;
        memset(&sink, 0, sizeof(sink));
        sink.file = zf;
        sink.bc = bc;
        sink.hash_h = hash_h;
        sink.max_bytes = KC_UPD_MAX_ZIP_BYTES;

        DWORD http_status = 0U;
        res.error[0] = L'\0';
        fetched = kc_http_fetch(url_w, &sink, stop_event, &http_status, res.error);
        if (fetched) {
            hashed = BCRYPT_SUCCESS(bc->finish_hash(hash_h, digest, (ULONG)sizeof(digest), 0U));
            bc->destroy_hash(hash_h);
            break;
        }
        bc->destroy_hash(hash_h);
        if ((http_status >= 400U && http_status < 500U) ||
            kc_upd_cancelled(stop_event) ||
            attempt + 1U >= 3U) {
            break;
        }
        if (stop_event) {
            if (WaitForSingleObject(stop_event, 400U) == WAIT_OBJECT_0) {
                kc_upd_set_err(res.error, L"Cancelled.");
                break;
            }
        } else {
            Sleep(400U);
        }
    }
    bc->close_algorithm_provider(alg, 0U);
    if (fetched && hashed) {
        FlushFileBuffers(zf);
    }
    CloseHandle(zf);

    if (!fetched || !hashed) {
        kc_updater_cleanup_dir(res.work_dir);
        if (fetched) kc_upd_set_err(res.error, L"SHA-256 finalization failed.");
        return res;
    }

    char got_hex[65];
    kc_format_sha256_hex(digest, got_hex);
    if (_stricmp(got_hex, release->sha256_hex) != 0) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"SHA-256 verification failed! Update aborted.");
        return res;
    }

    wchar_t sys_dir[MAX_PATH];
    UINT slen = GetSystemDirectoryW(sys_dir, MAX_PATH);
    if (slen == 0U || slen >= MAX_PATH - 16U) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"System directory unavailable.");
        return res;
    }
    wchar_t tar_exe[MAX_PATH];
    int ten = _snwprintf(tar_exe, MAX_PATH, L"%ls\\tar.exe", sys_dir);
    if (ten <= 0 || ten >= MAX_PATH) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"tar.exe path overflow.");
        return res;
    }
    wchar_t tar_cmd[MAX_PATH * 3 + 64];
    int tcn = _snwprintf(tar_cmd, sizeof(tar_cmd) / sizeof(tar_cmd[0]),
                         L"\"%ls\" -xf \"%ls\" -C \"%ls\"",
                         tar_exe, zip_path, stage_dir);
    if (tcn <= 0 || (size_t)tcn >= sizeof(tar_cmd) / sizeof(tar_cmd[0])) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"tar command line overflow.");
        return res;
    }
    if (!kc_run_hidden_proc(tar_exe, tar_cmd, sys_dir, 30000U, stop_event)) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Failed to extract update archive.");
        return res;
    }

    if (!kc_stage_validate_allowlist(stage_dir)) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Update archive contained unexpected files or unsafe links.");
        return res;
    }

    int hpn = _snwprintf(res.helper_exe, MAX_PATH, L"%ls\\keychron-battery-tray.exe", stage_dir);
    if (hpn <= 0 || hpn >= MAX_PATH || !kc_file_exists_nonempty_regular(res.helper_exe)) {
        kc_updater_cleanup_dir(res.work_dir);
        kc_upd_set_err(res.error, L"Extracted archive missing keychron-battery-tray.exe.");
        return res;
    }

    res.ok = true;
    return res;
}

bool kc_updater_launch_apply_helper(const kc_update_install_result_t *prepared, DWORD parent_pid) {
    if (!prepared || !prepared->ok || !prepared->helper_exe[0] ||
        !prepared->install_dir[0] || !prepared->work_dir[0]) {
        return false;
    }
    size_t hlen = wcslen(prepared->helper_exe);
    size_t ilen = wcslen(prepared->install_dir);
    size_t wlen = wcslen(prepared->work_dir);
    if (prepared->helper_exe[hlen - 1U] == L'\\' ||
        prepared->install_dir[ilen - 1U] == L'\\' ||
        prepared->work_dir[wlen - 1U] == L'\\') {
        return false;
    }
    wchar_t cmd_line[MAX_PATH * 3 + 64];
    int n = _snwprintf(cmd_line, sizeof(cmd_line) / sizeof(cmd_line[0]),
                       L"\"%ls\" --apply-update %lu \"%ls\" \"%ls\"",
                       prepared->helper_exe,
                       (unsigned long)parent_pid,
                       prepared->install_dir,
                       prepared->work_dir);
    if (n <= 0 || (size_t)n >= sizeof(cmd_line) / sizeof(cmd_line[0])) {
        return false;
    }

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    memset(&pi, 0, sizeof(pi));

    if (!CreateProcessW(prepared->helper_exe, cmd_line, NULL, NULL, FALSE,
                        CREATE_NO_WINDOW, NULL, prepared->install_dir, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

static bool kc_swap_binary_rename_aside(const wchar_t *stage_file,
                                        const wchar_t *target_file,
                                        bool required) {
    if (!kc_file_exists_nonempty_regular(stage_file)) {
        return !required;
    }
    wchar_t old_file[MAX_PATH];
    int on = _snwprintf(old_file, MAX_PATH, L"%ls.old", target_file);
    if (on <= 0 || on >= MAX_PATH) {
        return false;
    }

    bool moved_aside = false;
    DWORD t_attr = GetFileAttributesW(target_file);
    if (t_attr != INVALID_FILE_ATTRIBUTES) {
        if ((t_attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0U) {
            return false;
        }
        for (int tries = 0; tries < 20; ++tries) {
            DWORD o_attr = GetFileAttributesW(old_file);
            if (o_attr != INVALID_FILE_ATTRIBUTES) {
                if ((o_attr & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
                    return false;
                }
                if ((o_attr & FILE_ATTRIBUTE_REPARSE_POINT) == 0U) {
                    SetFileAttributesW(old_file, FILE_ATTRIBUTE_NORMAL);
                }
                DeleteFileW(old_file);
            }
            if (MoveFileExW(target_file, old_file, MOVEFILE_REPLACE_EXISTING)) {
                moved_aside = true;
                break;
            }
            Sleep(150U);
        }
        if (!moved_aside) {
            return false;
        }
    }

    if (!CopyFileW(stage_file, target_file, FALSE)) {
        if (moved_aside) {
            MoveFileExW(old_file, target_file, MOVEFILE_REPLACE_EXISTING);
        }
        return false;
    }
    if (moved_aside) {
        if (!DeleteFileW(old_file)) {
            MoveFileExW(old_file, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        }
    }
    return true;
}

int kc_updater_run_apply_mode(DWORD parent_pid, const wchar_t *install_dir, const wchar_t *work_dir) {
    if (!kc_is_valid_upd_work_dir(install_dir, work_dir)) {
        return 1;
    }

    wchar_t stage_dir[MAX_PATH];
    int sdn = _snwprintf(stage_dir, MAX_PATH, L"%ls\\stage", work_dir);
    if (sdn <= 0 || sdn >= MAX_PATH) {
        return 1;
    }
    if (!kc_stage_validate_allowlist(stage_dir)) {
        return 1;
    }

    wchar_t self_exe[MAX_PATH];
    DWORD self_len = GetModuleFileNameW(NULL, self_exe, MAX_PATH);
    if (self_len == 0U || self_len >= MAX_PATH) {
        return 1;
    }
    size_t stg_len = wcslen(stage_dir);
    if (_wcsnicmp(self_exe, stage_dir, stg_len) != 0 || self_exe[stg_len] != L'\\') {
        return 1;
    }

    if (parent_pid != 0U && parent_pid != GetCurrentProcessId()) {
        HANDLE hp = OpenProcess(SYNCHRONIZE, FALSE, parent_pid);
        if (hp) {
            WaitForSingleObject(hp, 15000U);
            CloseHandle(hp);
        } else {
            Sleep(500U);
        }
    }

    static const wchar_t *k_bins[3] = {
        L"keychron-battery-tray.exe",
        L"keychron-battery.exe",
        L"keychron-mouse-gui.exe"
    };
    bool ok = true;
    for (size_t i = 0U; i < 3U; ++i) {
        wchar_t src[MAX_PATH], dst[MAX_PATH];
        int sn = _snwprintf(src, MAX_PATH, L"%ls\\%ls", stage_dir, k_bins[i]);
        int dn = _snwprintf(dst, MAX_PATH, L"%ls\\%ls", install_dir, k_bins[i]);
        if (sn <= 0 || sn >= MAX_PATH || dn <= 0 || dn >= MAX_PATH) {
            ok = false;
            break;
        }
        src[MAX_PATH - 1U] = L'\0';
        dst[MAX_PATH - 1U] = L'\0';
        if (!kc_swap_binary_rename_aside(src, dst, (i == 0U))) {
            if (i == 0U) {
                ok = false;
                break;
            }
        }
    }

    wchar_t tray_target[MAX_PATH];
    int tn = _snwprintf(tray_target, MAX_PATH, L"%ls\\keychron-battery-tray.exe", install_dir);
    if (tn > 0 && tn < MAX_PATH && kc_file_exists_nonempty_regular(tray_target)) {
        size_t ttlen = wcslen(tray_target);
        size_t wdlen = wcslen(work_dir);
        if (ttlen > 0U && tray_target[ttlen - 1U] != L'\\' &&
            wdlen > 0U && work_dir[wdlen - 1U] != L'\\') {
            wchar_t relaunch_cmd[MAX_PATH * 2 + 32];
            int rn = _snwprintf(relaunch_cmd, sizeof(relaunch_cmd) / sizeof(relaunch_cmd[0]),
                                L"\"%ls\" --cleanup-update \"%ls\"", tray_target, work_dir);
            if (rn > 0 && (size_t)rn < sizeof(relaunch_cmd) / sizeof(relaunch_cmd[0])) {
                STARTUPINFOW si;
                PROCESS_INFORMATION pi;
                memset(&si, 0, sizeof(si));
                si.cb = sizeof(si);
                memset(&pi, 0, sizeof(pi));
                if (CreateProcessW(tray_target, relaunch_cmd, NULL, NULL, FALSE,
                                   0U, NULL, install_dir, &si, &pi)) {
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                }
            }
        }
    }
    return ok ? 0 : 1;
}

void kc_updater_cleanup_stale(const wchar_t *install_dir, const wchar_t *specific_work_dir) {
    if (!install_dir || !install_dir[0]) {
        return;
    }
    if (specific_work_dir && kc_is_valid_upd_work_dir(install_dir, specific_work_dir)) {
        for (int tries = 0; tries < 20; ++tries) {
            kc_updater_cleanup_dir(specific_work_dir);
            if (GetFileAttributesW(specific_work_dir) == INVALID_FILE_ATTRIBUTES) {
                break;
            }
            Sleep(150U);
        }
    }

    static const wchar_t *k_old[3] = {
        L"keychron-battery-tray.exe.old",
        L"keychron-battery.exe.old",
        L"keychron-mouse-gui.exe.old"
    };
    for (size_t i = 0U; i < 3U; ++i) {
        wchar_t p[MAX_PATH];
        int n = _snwprintf(p, MAX_PATH, L"%ls\\%ls", install_dir, k_old[i]);
        if (n > 0 && n < MAX_PATH) {
            DWORD pattr = GetFileAttributesW(p);
            if (pattr != INVALID_FILE_ATTRIBUTES && (pattr & FILE_ATTRIBUTE_DIRECTORY) == 0U) {
                if ((pattr & FILE_ATTRIBUTE_REPARSE_POINT) == 0U) {
                    SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
                }
                DeleteFileW(p);
            }
        }
    }

    wchar_t pat[MAX_PATH];
    int pn = _snwprintf(pat, MAX_PATH, L"%ls\\.kc_upd_*", install_dir);
    if (pn > 0 && pn < MAX_PATH) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
                    wchar_t dir[MAX_PATH];
                    int dn = _snwprintf(dir, MAX_PATH, L"%ls\\%ls", install_dir, fd.cFileName);
                    if (dn > 0 && dn < MAX_PATH && kc_is_valid_upd_work_dir(install_dir, dir)) {
                        kc_updater_cleanup_dir(dir);
                    }
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
}
