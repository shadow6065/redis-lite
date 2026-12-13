# Redis-Lite (C++20)

Lightweight in-memory TCP key-value store built from scratch in C++20 using Winsock2 and RESP-style protocol framing.

## Build & Run
```powershell
g++ -std=c++20 -O2 src/main.cpp -lws2_32 -o redis-lite.exe
.\redis-lite.exe