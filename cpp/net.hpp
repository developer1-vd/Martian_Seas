#pragma once
// Tiny non-blocking TCP helpers. Messages are text lines ending in '\n'.
#include <string>
#include <vector>

struct Conn {
    int fd = -1;
    std::string in, out;
    bool closed = false;
    int playerId = -1;
};

int netListen(int port, std::string& err);                     // returns listening fd or -1
int netAccept(int listenFd);                                    // -1 if nobody is waiting
int netConnect(const std::string& host, int port, std::string& err);
void netPump(Conn& c);                                          // send what we can, read what is there
bool netLine(Conn& c, std::string& line);                       // pop one complete line
void netClose(Conn& c);
void netCloseFd(int fd);
std::vector<std::string> localAddresses();                      // IPv4 addresses others can join
