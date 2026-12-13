#include <iostream>
#include <vector>
#include <thread>
#include <chrono>
#include <string>
#include <atomic>
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

void read_lines(SOCKET s, int count) {
    char buf[256];
    int seen = 0;
    while (seen < count) {
        int n = recv(s, buf, sizeof(buf), 0);
        if (n <= 0) break;
        for (int i = 0; i < n; ++i) {
            if (buf[i] == '\n') ++seen;
        }
    }
}

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    constexpr int NUM_CLIENTS = 50;
    constexpr int OPS_PER_CLIENT = 1000; // 500 SET + 500 GET = 50,000 total ops
    std::atomic<int> ready_clients{0};
    std::atomic<bool> start_flag{false};

    std::vector<std::thread> workers;
    for (int id = 0; id < NUM_CLIENTS; ++id) {
        workers.emplace_back([&, id]() {
            SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
            int nodelay = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay));

            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(6379);
            inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

            if (connect(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) return;

            ready_clients++;
            while (!start_flag.load()) std::this_thread::yield();

            for (int i = 0; i < OPS_PER_CLIENT / 2; ++i) {
                std::string key = "k:" + std::to_string(id) + ":" + std::to_string(i);
                std::string set_cmd = "SET " + key + " val123\r\n";
                send(s, set_cmd.data(), (int)set_cmd.size(), 0);
                read_lines(s, 1); // +OK\r\n

                std::string get_cmd = "GET " + key + "\r\n";
                send(s, get_cmd.data(), (int)get_cmd.size(), 0);
                read_lines(s, 2); // $6\r\nval123\r\n
            }
            closesocket(s);
        });
    }

    while (ready_clients.load() < NUM_CLIENTS) std::this_thread::sleep_for(std::chrono::milliseconds(10));

    auto t0 = std::chrono::steady_clock::now();
    start_flag.store(true);
    for (auto& t : workers) t.join();
    auto t1 = std::chrono::steady_clock::now();

    double sec = std::chrono::duration<double>(t1 - t0).count();
    long long total_ops = (long long)NUM_CLIENTS * OPS_PER_CLIENT;
    std::cout << "Completed " << total_ops << " ops across " << NUM_CLIENTS
              << " concurrent clients in " << sec << "s -> "
              << (long long)(total_ops / sec) << " ops/sec\n";

    WSACleanup();
    return 0;
}