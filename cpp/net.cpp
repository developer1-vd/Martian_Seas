#include "net.hpp"

#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <chrono>
#include <thread>
#include <cstdint>
#include <csignal>
#include <cstring>

#if defined(_WIN32)
// Winsock: sockets are handles, errors come from WSAGetLastError and there is no SIGPIPE.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#if defined(_MSC_VER)
using ssize_t = long long;
#endif
#define MSG_NOSIGNAL 0
static bool wouldBlock() {
    int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINTR;
}
static std::string lastError() { return "network error " + std::to_string(WSAGetLastError()); }
static void closeSocket(int fd) { closesocket(SOCKET(fd)); }
static void netStart() {
    static bool started = false;
    if (!started) {
        WSADATA w;
        started = WSAStartup(MAKEWORD(2, 2), &w) == 0;
    }
}
static void setNonBlocking(int fd) {
    u_long on = 1;
    ioctlsocket(SOCKET(fd), FIONBIO, &on);
}
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0  // macOS: SIGPIPE is ignored below instead
#endif
static bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
static std::string lastError() { return std::strerror(errno); }
static void closeSocket(int fd) { close(fd); }
static void netStart() { std::signal(SIGPIPE, SIG_IGN); }  // a closed connection is an error, not a crash
static void setNonBlocking(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }
#endif

static void nonBlocking(int fd) {
    setNonBlocking(fd);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
}

int netListen(int port, std::string& err) {
    netStart();
    int fd = int(socket(AF_INET, SOCK_STREAM, 0));
    if (fd < 0) { err = lastError(); return -1; }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(uint16_t(port));
    if (bind(fd, (sockaddr*)&a, sizeof a) < 0 || listen(fd, 8) < 0) {
        err = lastError();
        closeSocket(fd);
        return -1;
    }
    setNonBlocking(fd);
    return fd;
}

int netAccept(int listenFd, std::string* addr) {
    sockaddr_in from{};
    socklen_t len = sizeof from;
    int fd = int(accept(listenFd, (sockaddr*)&from, &len));
    if (fd >= 0) {
        nonBlocking(fd);
        if (addr) {
            char buf[64] = {0};
            inet_ntop(AF_INET, &from.sin_addr, buf, sizeof buf);
            *addr = buf;
        }
    }
    return fd;
}

int netConnect(const std::string& host, int port, std::string& err) {
    netStart();
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res);
    if (rc != 0) { err = gai_strerror(rc); return -1; }
    int fd = -1;
    for (addrinfo* p = res; p; p = p->ai_next) {
        fd = int(socket(p->ai_family, p->ai_socktype, p->ai_protocol));
        if (fd < 0) continue;
        // Connect without blocking, then wait at most 5 seconds for it to finish
        // (a blocking connect to a computer that never answers can hang for ~20 s).
        nonBlocking(fd);
        if (connect(fd, p->ai_addr, int(p->ai_addrlen)) == 0) break;
#if defined(_WIN32)
        bool pending = WSAGetLastError() == WSAEWOULDBLOCK;
#else
        bool pending = errno == EINPROGRESS;
#endif
        if (pending) {
#if defined(_WIN32)
            SOCKET sock = SOCKET(fd);
#else
            int sock = fd;
#endif
            fd_set wr, ex;
            FD_ZERO(&wr);
            FD_ZERO(&ex);
            FD_SET(sock, &wr);
            FD_SET(sock, &ex);  // Windows reports a refused connection here
            timeval tv{5, 0};
            int ready = select(fd + 1, nullptr, &wr, &ex, &tv);
            int soErr = 0;
            socklen_t len = sizeof soErr;
            if (ready > 0 && getsockopt(fd, SOL_SOCKET, SO_ERROR, (char*)&soErr, &len) == 0 && soErr == 0 && FD_ISSET(sock, &wr)) break;
            if (ready == 0) err = "no answer";
#if defined(_WIN32)
            else err = "network error " + std::to_string(soErr);
#else
            else err = std::strerror(soErr ? soErr : errno);
#endif
        } else {
            err = lastError();
        }
        closeSocket(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

void netPump(Conn& c) {
    if (c.closed || c.fd < 0) return;
    while (!c.out.empty()) {
        ssize_t n = send(c.fd, c.out.data(), int(c.out.size()), MSG_NOSIGNAL);
        if (n > 0) { c.out.erase(0, size_t(n)); continue; }
        if (n < 0 && wouldBlock()) break;
        c.closed = true;
        return;
    }
    // Someone who stops reading (or can't keep up) would make this grow forever.
    if (c.out.size() > kMaxBuffered) { c.closed = true; return; }
    char buf[8192];
    // Take at most this much a frame, so a flood can't hold up the game, and drop
    // a connection whose unread data piles up (or that sends a line without end).
    for (size_t got = 0; got < kMaxReadPerPump;) {
        ssize_t n = recv(c.fd, buf, int(sizeof buf), 0);
        if (n > 0) {
            c.in.append(buf, size_t(n));
            got += size_t(n);
            if (c.in.size() > kMaxBuffered) { c.closed = true; return; }
            continue;
        }
        if (n == 0) { c.closed = true; return; }
        if (wouldBlock()) return;
        c.closed = true;
        return;
    }
}

std::string netAsk(const std::string& host, int port, const std::string& line, double seconds) {
    std::string err;
    Conn c;
    c.fd = netConnect(host, port, err);
    if (c.fd < 0) return "";
    c.out = line + "\n";
    std::string reply;
    auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < seconds) {
        netPump(c);
        if (netLine(c, reply) || c.closed) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    netClose(c);
    return reply;
}

bool netLine(Conn& c, std::string& line) {
    size_t nl = c.in.find('\n');
    if (nl == std::string::npos) return false;
    line = c.in.substr(0, nl);
    c.in.erase(0, nl + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return true;
}

void netClose(Conn& c) {
    if (c.fd >= 0) closeSocket(c.fd);
    c.fd = -1;
    c.closed = true;
}

void netCloseFd(int fd) { if (fd >= 0) closeSocket(fd); }

std::vector<std::string> localAddresses() {
    std::vector<std::string> out;
#if defined(_WIN32)
    netStart();  // starts Winsock
    char name[256];
    if (gethostname(name, sizeof name) != 0) return out;
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    if (getaddrinfo(name, nullptr, &hints, &res) != 0) return out;
    for (addrinfo* p = res; p; p = p->ai_next) {
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &((sockaddr_in*)p->ai_addr)->sin_addr, buf, sizeof buf);
        if (std::strncmp(buf, "127.", 4) != 0) out.push_back(buf);
    }
    freeaddrinfo(res);
    return out;
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    for (ifaddrs* p = list; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &((sockaddr_in*)p->ifa_addr)->sin_addr, buf, sizeof buf);
        if (std::strncmp(buf, "127.", 4) != 0) out.push_back(buf);
    }
    freeifaddrs(list);
    return out;
#endif
}

bool netHttp(const std::string& host, int port, const std::string& method, const std::string& path,
             const std::vector<std::string>& headers, const std::string& body, HttpReply& reply, std::string& err,
             double timeoutSec) {
    reply = HttpReply();
    Conn c;
    c.fd = netConnect(host, port, err);
    if (c.fd < 0) return false;
    c.out = method + " " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) + "\r\n";
    for (auto& h : headers) c.out += h + "\r\n";
    c.out += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(long(timeoutSec * 1000));
    while (!c.closed) {
        netPump(c);
        if (c.closed) break;
        if (std::chrono::steady_clock::now() > until) {
            netClose(c);
            err = "the server took too long to answer";
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    netClose(c);
    return parseHttpReply(c.in, reply, err);
}

// "HTTP/1.1 200 OK\r\n" headers "\r\n\r\n" body. HTTP/1.1 servers (Supabase,
// behind Cloudflare, refuses 1.0) may send the body in chunks: "<hex size>\r\n
// <data>\r\n" ... "0\r\n\r\n".
bool parseHttpReply(const std::string& in, HttpReply& reply, std::string& err) {
    size_t sp = in.find(' ');
    size_t end = in.find("\r\n\r\n");
    if (in.compare(0, 5, "HTTP/") != 0 || sp == std::string::npos || end == std::string::npos) {
        err = in.empty() ? "the server closed the connection" : "the server's answer was not HTTP";
        return false;
    }
    reply.status = std::atoi(in.c_str() + sp + 1);
    std::string head = in.substr(0, end);
    for (auto& ch : head) ch = char(std::tolower((unsigned char)ch));
    bool chunked = false;
    for (size_t at = head.find("\r\ntransfer-encoding:"); at != std::string::npos; at = std::string::npos) {
        size_t eol = head.find("\r\n", at + 2);
        chunked = head.substr(at, eol == std::string::npos ? std::string::npos : eol - at).find("chunked") != std::string::npos;
    }
    if (!chunked) {
        reply.body = in.substr(end + 4);
        return true;
    }
    reply.body.clear();
    size_t pos = end + 4;
    for (;;) {
        size_t eol = in.find("\r\n", pos);
        if (eol == std::string::npos) { err = "the server's answer was cut short"; return false; }
        char* stop = nullptr;
        unsigned long size = std::strtoul(in.c_str() + pos, &stop, 16);  // (";extensions" after the size are ignored)
        if (stop == in.c_str() + pos) { err = "the server's answer was not HTTP"; return false; }
        if (size == 0) return true;
        if (eol + 2 + size > in.size()) { err = "the server's answer was cut short"; return false; }
        reply.body.append(in, eol + 2, size);
        pos = eol + 2 + size + 2;  // the data, then its "\r\n"
    }
}
