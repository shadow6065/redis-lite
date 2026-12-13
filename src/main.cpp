#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <chrono>
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

using Clock = std::chrono::steady_clock;

class KVStore {
    std::unordered_map<std::string, std::string> db_;
    std::unordered_map<std::string, Clock::time_point> expiry_;

    bool purge_if_expired(const std::string& key) {
        auto it = expiry_.find(key);
        if (it != expiry_.end() && Clock::now() >= it->second) {
            db_.erase(key);
            expiry_.erase(it);
            return true;
        }
        return false;
    }

public:
    std::string exec(const std::string& line) {
        std::istringstream iss(line);
        std::string cmd, key, val;
        iss >> cmd;
        if (cmd.empty()) return "";
        std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);

        if (cmd == "PING") return "+PONG\r\n";

        if (cmd == "SET") {
            iss >> key;
            std::getline(iss >> std::ws, val);
            if (key.empty() || val.empty()) return "-ERR syntax\r\n";
            db_[key] = val;
            expiry_.erase(key);
            return "+OK\r\n";
        }

        if (cmd == "GET") {
            iss >> key;
            if (key.empty()) return "-ERR syntax\r\n";
            purge_if_expired(key);
            auto it = db_.find(key);
            if (it == db_.end()) return "$-1\r\n";
            return "$" + std::to_string(it->second.size()) + "\r\n" + it->second + "\r\n";
        }

        if (cmd == "DEL") {
            iss >> key;
            if (key.empty()) return "-ERR syntax\r\n";
            purge_if_expired(key);
            expiry_.erase(key);
            return ":" + std::to_string(db_.erase(key)) + "\r\n";
        }

        if (cmd == "EXPIRE") {
            long long seconds = 0;
            if (!(iss >> key >> seconds)) return "-ERR syntax\r\n";
            purge_if_expired(key);
            if (db_.find(key) == db_.end()) return ":0\r\n";
            if (seconds <= 0) {
                db_.erase(key);
                expiry_.erase(key);
            } else {
                expiry_[key] = Clock::now() + std::chrono::seconds(seconds);
            }
            return ":1\r\n";
        }

        if (cmd == "TTL") {
            iss >> key;
            if (key.empty()) return "-ERR syntax\r\n";
            purge_if_expired(key);
            if (db_.find(key) == db_.end()) return ":-2\r\n";
            auto it = expiry_.find(key);
            if (it == expiry_.end()) return ":-1\r\n";
            auto rem = std::chrono::duration_cast<std::chrono::seconds>(it->second - Clock::now()).count();
            return ":" + std::to_string(std::max(0LL, rem)) + "\r\n";
        }

        if (cmd == "INCR") {
            iss >> key;
            if (key.empty()) return "-ERR syntax\r\n";
            purge_if_expired(key);
            long long num = 0;
            auto it = db_.find(key);
            if (it != db_.end()) {
                try {
                    size_t idx = 0;
                    num = std::stoll(it->second, &idx);
                    if (idx != it->second.size()) return "-ERR value is not an integer\r\n";
                } catch (...) {
                    return "-ERR value is not an integer\r\n";
                }
            }
            num++;
            db_[key] = std::to_string(num);
            return ":" + std::to_string(num) + "\r\n";
        }

        return "-ERR unknown command\r\n";
    }
};

void set_nonblocking(SOCKET s) {
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
}

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    SOCKET server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    set_nonblocking(server_fd);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(6379);

    if (bind(server_fd, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(server_fd, SOMAXCONN) == SOCKET_ERROR) return 1;
    std::cout << "Redis-lite (WSAPoll non-blocking) running on 6379...\n";

    KVStore kv;
    std::vector<WSAPOLLFD> fds = {{server_fd, POLLRDNORM, 0}};
    std::unordered_map<SOCKET, std::string> client_buffers;
    char buf[4096];

    while (true) {
        int ready = WSAPoll(fds.data(), (ULONG)fds.size(), -1);
        if (ready == SOCKET_ERROR) break;

        for (size_t i = 0; i < fds.size(); ++i) {
            if (fds[i].revents == 0) continue;

            // New incoming connection
            if (fds[i].fd == server_fd) {
                while (true) {
                    SOCKET client_fd = accept(server_fd, nullptr, nullptr);
                    if (client_fd == INVALID_SOCKET) break;
                    set_nonblocking(client_fd);
                    fds.push_back({client_fd, POLLRDNORM, 0});
                }
            } 
            // Client socket event
            else {
                SOCKET cfd = fds[i].fd;
                bool closed = (fds[i].revents & (POLLHUP | POLLERR | POLLNVAL)) != 0;

                if (fds[i].revents & POLLRDNORM) {
                    int n = recv(cfd, buf, sizeof(buf), 0);
                    if (n <= 0) {
                        closed = true;
                    } else {
                        auto& stream = client_buffers[cfd];
                        stream.append(buf, n);
                        size_t pos;
                        while ((pos = stream.find('\n')) != std::string::npos) {
                            std::string line = stream.substr(0, pos);
                            stream.erase(0, pos + 1);
                            if (!line.empty() && line.back() == '\r') line.pop_back();
                            std::string res = kv.exec(line);
                            if (!res.empty()) send(cfd, res.data(), (int)res.size(), 0);
                        }
                    }
                }

                if (closed) {
                    closesocket(cfd);
                    client_buffers.erase(cfd);
                    fds.erase(fds.begin() + i);
                    --i;
                }
            }
        }
    }
}