// HTTPS for online accounts on a server outside the home network (net.hpp's
// netHttps). TLS is mbedTLS; the server's certificate must be signed by an
// authority this computer trusts (the system's own list) and name the host.
#include "net.hpp"

#if defined(__EMSCRIPTEN__)

bool netHttps(const std::string&, int, const std::string&, const std::string&, const std::vector<std::string>&,
              const std::string&, HttpReply& reply, std::string& err, double) {
    reply = HttpReply();
    err = "no online accounts in the browser demo";
    return false;
}

#else

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {

// The certificate authorities this computer trusts, read once.
struct Trust {
    mbedtls_x509_crt cas;
    int count = 0;
    Trust() {
        mbedtls_x509_crt_init(&cas);
#if defined(_WIN32)
        for (const char* store : {"ROOT", "CA"}) {
            HCERTSTORE h = CertOpenSystemStoreA(0, store);
            if (!h) continue;
            for (PCCERT_CONTEXT c = CertEnumCertificatesInStore(h, nullptr); c; c = CertEnumCertificatesInStore(h, c))
                if (c->dwCertEncodingType == X509_ASN_ENCODING &&
                    mbedtls_x509_crt_parse_der(&cas, c->pbCertEncoded, c->cbCertEncoded) == 0)
                    ++count;
            CertCloseStore(h, 0);
        }
#else
        // Linux distributions and macOS keep the list as one file.
        for (const char* file : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem",
                                 "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", "/etc/ssl/cert.pem", "/usr/local/etc/openssl/cert.pem"}) {
            std::FILE* f = std::fopen(file, "rb");
            if (!f) continue;
            std::fclose(f);
            if (mbedtls_x509_crt_parse_file(&cas, file) >= 0 && cas.version != 0) { count = 1; break; }
        }
#endif
        // A server with its own certificate authority (or a test one): its certificate in PEM.
        if (const char* extra = std::getenv("MARTIAN_SEAS_CA_FILE"))
            if (mbedtls_x509_crt_parse_file(&cas, extra) >= 0 && cas.version != 0) ++count;
    }
};

Trust& trust() {
    static Trust t;
    return t;
}

std::string tlsError(int code) {
    char buf[160];
    mbedtls_strerror(code, buf, sizeof buf);
    return buf;
}

}  // namespace

bool netHttps(const std::string& host, int port, const std::string& method, const std::string& path,
              const std::vector<std::string>& headers, const std::string& body, HttpReply& reply, std::string& err,
              double timeoutSec) {
    reply = HttpReply();
    static std::once_flag once;
    static bool psaOk = false;
    std::call_once(once, [] { psaOk = psa_crypto_init() == PSA_SUCCESS; });
    if (!psaOk) { err = "could not start encryption"; return false; }
    static std::mutex trustM;  // the list is read on first use, from any thread
    {
        std::lock_guard<std::mutex> g(trustM);
        if (trust().count == 0) { err = "this computer's list of trusted certificates was not found"; return false; }
    }

    mbedtls_net_context net;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_net_init(&net);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    struct Cleanup {
        mbedtls_net_context* n; mbedtls_ssl_context* s; mbedtls_ssl_config* c; mbedtls_entropy_context* e; mbedtls_ctr_drbg_context* d;
        ~Cleanup() { mbedtls_net_free(n); mbedtls_ssl_free(s); mbedtls_ssl_config_free(c); mbedtls_ctr_drbg_free(d); mbedtls_entropy_free(e); }
    } cleanup{&net, &ssl, &conf, &entropy, &drbg};

    int rc = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, reinterpret_cast<const unsigned char*>("martian-seas"), 12);
    if (rc != 0) { err = "could not start encryption: " + tlsError(rc); return false; }
    rc = mbedtls_net_connect(&net, host.c_str(), std::to_string(port).c_str(), MBEDTLS_NET_PROTO_TCP);
    if (rc != 0) { err = "could not connect: " + tlsError(rc); return false; }
    mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &trust().cas, nullptr);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_read_timeout(&conf, uint32_t(timeoutSec * 1000));
    if ((rc = mbedtls_ssl_setup(&ssl, &conf)) != 0 || (rc = mbedtls_ssl_set_hostname(&ssl, host.c_str())) != 0) {
        err = "could not start encryption: " + tlsError(rc);
        return false;
    }
    mbedtls_ssl_set_bio(&ssl, &net, mbedtls_net_send, nullptr, mbedtls_net_recv_timeout);

    auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(long(timeoutSec * 1000));
    auto late = [&] { return std::chrono::steady_clock::now() > until; };
    while ((rc = mbedtls_ssl_handshake(&ssl)) != 0) {
        if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
            uint32_t flags = mbedtls_ssl_get_verify_result(&ssl);
            if (flags != 0 && flags != uint32_t(-1)) {
                char why[256];
                mbedtls_x509_crt_verify_info(why, sizeof why, "", flags);
                std::string w = why;
                while (!w.empty() && (w.back() == '\n' || w.back() == ' ')) w.pop_back();
                err = "the server's certificate is not trusted (" + w + ")";
            } else {
                err = "the secure connection failed: " + tlsError(rc);
            }
            return false;
        }
        if (late()) { err = "the server took too long to answer"; return false; }
    }

    std::string req = method + " " + path + " HTTP/1.0\r\nHost: " + host + (port == 443 ? "" : ":" + std::to_string(port)) + "\r\n";
    for (auto& h : headers) req += h + "\r\n";
    req += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    size_t sent = 0;
    while (sent < req.size()) {
        rc = mbedtls_ssl_write(&ssl, reinterpret_cast<const unsigned char*>(req.data() + sent), req.size() - sent);
        if (rc > 0) sent += size_t(rc);
        else if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) { err = "sending failed: " + tlsError(rc); return false; }
        if (late()) { err = "the server took too long to answer"; return false; }
    }

    std::string in;
    unsigned char buf[4096];
    for (;;) {
        rc = mbedtls_ssl_read(&ssl, buf, sizeof buf);
        if (rc > 0) { in.append(reinterpret_cast<char*>(buf), size_t(rc)); if (in.size() > (8u << 20)) break; continue; }
        if (rc == 0 || rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || rc == MBEDTLS_ERR_NET_CONN_RESET) break;  // the reply is complete
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE ||
            rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
            if (late()) { err = "the server took too long to answer"; return false; }
            continue;
        }
        if (rc == MBEDTLS_ERR_SSL_TIMEOUT) { err = "the server took too long to answer"; return false; }
        err = "reading failed: " + tlsError(rc);
        return false;
    }
    mbedtls_ssl_close_notify(&ssl);

    size_t sp = in.find(' ');
    size_t end = in.find("\r\n\r\n");
    if (in.compare(0, 5, "HTTP/") != 0 || sp == std::string::npos || end == std::string::npos) {
        err = in.empty() ? "the server closed the connection" : "the server's answer was not HTTP";
        return false;
    }
    reply.status = std::atoi(in.c_str() + sp + 1);
    reply.body = in.substr(end + 4);
    return true;
}

#endif
