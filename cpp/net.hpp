#pragma once
#include <cstddef>
// Tiny non-blocking TCP helpers. Messages are text lines ending in '\n'.
#include <string>
#include <vector>

// Limits on one connection: what is read in one frame, and what may wait
// unsent or unread before the connection is dropped.
constexpr size_t kMaxReadPerPump = 1 << 20;  // 1 MB
constexpr size_t kMaxBuffered = 8 << 20;     // 8 MB
struct Conn {
    int fd = -1;
    std::string in, out;
    bool closed = false;
    int playerId = -1;
};

int netListen(int port, std::string& err);                     // returns listening fd or -1
int netAccept(int listenFd, std::string* addr = nullptr);      // -1 if nobody is waiting; addr: the caller's IP
int netConnect(const std::string& host, int port, std::string& err);
// Connects, sends `line`, and waits (at most `seconds`) for one line back; "" if none.
// Blocks: call it from a background thread.
std::string netAsk(const std::string& host, int port, const std::string& line, double seconds);
void netPump(Conn& c);                                          // send what we can, read what is there
bool netLine(Conn& c, std::string& line);                       // pop one complete line
void netClose(Conn& c);
void netCloseFd(int fd);
std::vector<std::string> localAddresses();                      // IPv4 addresses others can join

// One plain HTTP request (HTTP/1.1 with "Connection: close", so the reply ends
// when the server closes the connection). Blocks for at most timeoutSec. Returns false only when the server
// could not be reached or did not answer; any HTTP status counts as an answer.
struct HttpReply {
    int status = 0;
    std::string body;
};
// Reads a whole HTTP/1.x reply (status line, headers, body; a chunked body is
// put back together). False, with err set, if it isn't one.
bool parseHttpReply(const std::string& in, HttpReply& reply, std::string& err);
bool netHttp(const std::string& host, int port, const std::string& method, const std::string& path,
             const std::vector<std::string>& headers, const std::string& body, HttpReply& reply, std::string& err,
             double timeoutSec = 8);
// The same over HTTPS (tls.cpp), for a server outside the home network. The
// server's certificate must be trusted by this computer and name the host.
bool netHttps(const std::string& host, int port, const std::string& method, const std::string& path,
              const std::vector<std::string>& headers, const std::string& body, HttpReply& reply, std::string& err,
              double timeoutSec = 10);
