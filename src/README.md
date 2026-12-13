# Redis-Lite (C++20)

Single-threaded, non-blocking in-memory TCP key-value store built from scratch in C++20 using `WSAPoll` event multiplexing and RESP-style protocol framing.

## Performance
- **Throughput:** ~`<YOUR_OPS_SEC>` ops/sec across 50 concurrent TCP clients (50,000 mixed `SET`/`GET` operations on localhost).

## Build & Run
```powershell
# Server
g++ -std=c++20 -O2 src/main.cpp -lws2_32 -o redis-lite.exe
.\redis-lite.exe

# Benchmark
g++ -std=c++20 -O2 src/bench.cpp -lws2_32 -o bench.exe
.\bench.exe