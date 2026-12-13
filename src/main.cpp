#include <iostream>
#include <string>
#include <sstream>
#include <unordered_map>
#include <algorithm>
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

class KVStore {
    std::unordered_map<std::string, std::string> db_;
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
            return "+OK\r\n";
        }
        if (cmd == "GET") {
            iss >> key;
            if (key.empty()) return "-ERR syntax\r\n";
            auto it = db_.find(key);
            if (it == db_.end()) return "$-1\r\n";
            return "$" + std::to_string(it->second.size()) + "\r\n" + it->second + "\r\n";
        }
        if (cmd == "DEL") {
            iss >> key;
            if (key.empty()) return "-ERR syntax\r\n";
            return ":" + std::to_string(db_.erase(key)) + "\r\n";
        }
        return "-ERR unknown command\r\n";
    }
};

void handle_client(SOCKET fd, KVStore& kv) {
    char buf[4096];
    std::string stream;
    while (true) {
        int n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        stream.append(buf, n);

        size_t pos;
        while ((pos = stream.find('\n')) != std::string::npos) {
            std::string line = stream.substr(0, pos);
            stream.erase(0, pos + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string res = kv.exec(line);
            if (!res.empty()) send(fd, res.data(), (int)res.size(), 0);
        }
    }
}

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    SOCKET server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(6379);

    if (bind(server_fd, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(server_fd, SOMAXCONN) == SOCKET_ERROR) return 1;
    std::cout << "Redis-lite running on 6379...\n";

    KVStore kv;
    while (true) {
        SOCKET client_fd = accept(server_fd, nullptr, nullptr);
        if (client_fd == INVALID_SOCKET) continue;
        handle_client(client_fd, kv);
        closesocket(client_fd);
    }
}