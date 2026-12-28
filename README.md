# from-fork-to-epoll

A hands-on study of TCP server concurrency in C++ on Linux. The project implements three server architectures, exercises them with concurrent clients, and compares their process, thread, and memory costs.

The progression is deliberately practical:

`process per connection` → `thread pool` → `non-blocking event loop`

## What this project demonstrates

Most socket tutorials stop at `socket()` → `bind()` → `listen()` → `accept()`. This repository goes one step further and explores the architectural decision that determines how a server behaves under many simultaneous connections: how work is assigned and how much operating-system overhead each connection creates.

Each stage includes:

- a standalone C++ server;
- a matching C++ client;
- a Python stress driver; and
- a benchmark report with measurements and trade-offs.

## Architecture roadmap

| Stage | Architecture | Concurrency model | Status |
| :---: | :--- | :--- | :---: |
| **01** | [Process-per-connection](./01-process-per-connection/) | `fork()` per client connection | ✅ Complete |
| **02** | [Thread pool](./02-thread-pool/) | Fixed worker threads with a shared queue | ✅ Complete |
| **03** | [Event loop (`epoll`)](./03-epoll-event-loop/) | One thread with non-blocking I/O | ✅ Complete |

## Benchmark snapshot

The following measurements were recorded with 1,000 concurrent clients. RSS means resident set size; the figures describe the server processes only.

| Stage | Architecture | Server processes | Server threads | Total server RSS |
| :---: | :--- | ---: | ---: | ---: |
| **01** | Process-per-connection (`fork`) | ~1,006 | 1,006 | ~1,075 MB (~1.05 GB) |
| **02** | Thread pool (8 workers) | 1 | 9 | ~3.7 MB (3,744 KB) |
| **03** | Event loop (`epoll`) | 1 | 1 | ~3.4 MB (3,396 KB) |

The result is a clear change in scaling behavior: approximately `~1 MB/connection` in the fork model, then a fixed thread/process footprint in the thread-pool and event-loop models.

> These are empirical measurements from this project’s Linux Mint test environment, not universal capacity guarantees. See each report for methodology, caveats, and reproduction commands.

## Stage guide

### 01 — Process-per-connection

The parent accepts a connection and calls `fork()`. A child owns the client socket, handles `recv()`/`send()`, and exits when the connection ends.

- Simple isolation model with one process per client.
- Approximately **~1 MB RSS per concurrent connection** in the measured idle workload.
- Process count and scheduling overhead grow linearly with connection count.
- Report: [01-fork-baseline.md](./01-process-per-connection/01-fork-baseline.md)

### 02 — Thread pool

One process accepts connections and places client file descriptors in a shared `std::queue<int>`. Eight worker threads consume the queue using `std::mutex` and `std::condition_variable`.

- The server remains at **1 process and 9 threads** (1 main thread plus 8 workers).
- Measured server RSS is **~3.7 MB**, independent of the 1,000-client burst.
- A blocking `recv()` still occupies a worker, so idle long-lived clients can exhaust the pool.
- Report: [02-threadpool-baseline.md](./02-thread-pool/02-threadpool-baseline.md)

### 03 — Non-blocking `epoll` event loop

The server uses non-blocking client sockets and `epoll_wait()` to process sockets only when they are ready.

- One thread monitors all registered connections.
- Measured server RSS is **~3.4 MB** with 1,000 concurrent clients.
- An idle client does not occupy a worker because there are no per-connection worker threads.
- Report: [03-epoll-baseline.md](./03-epoll-event-loop/03-epoll-baseline.md)

## Repository layout

```text
from-fork-to-epoll/
├── 01-process-per-connection/
│   ├── server.cpp
│   ├── client.cpp
│   ├── stress.py
│   └── 01-fork-baseline.md
├── 02-thread-pool/
│   ├── server.cpp
│   ├── client.cpp
│   ├── stress.py
│   └── 02-threadpool-baseline.md
├── 03-epoll-event-loop/
│   ├── server.cpp
│   ├── client.cpp
│   ├── stress.py
│   └── 03-epoll-baseline.md
├── .gitignore
└── README.md
```

## Run a stage

### Prerequisites

- Linux (tested on Linux Mint, x86_64)
- `g++` with C++17 or later
- Python 3
- `nc` (netcat), optional for manual testing

Each stage is self-contained. The commands below use Stage 03; replace the directory name to try another implementation.

### 1. Build and start the server

```bash
cd 03-epoll-event-loop
g++ server.cpp -o server
g++ client.cpp -o client

# A single-process server keeps all client sockets in one process.
# Raise the soft limit before testing 1,000+ concurrent sockets.
ulimit -n 4096

./server
```

### 2. Run the concurrent-client stress test

In a second terminal, from the same stage directory:

```bash
python3 stress.py -n 1000 -t 30
```

The driver launches 1,000 clients, sends one request per client, and reports how many requests received a server response.

### 3. Inspect server resources

In a third terminal:

```bash
ps -C server -o pid,rss --no-headers \
  | awk '{sum += $2} END {print "total RSS KB:", sum}'

ps -o nlwp= -p "$(pgrep -x server)"
```

`ps -C server` and `pgrep -x server` intentionally match the executable name exactly, avoiding unrelated processes whose command lines happen to contain `./server`.

## What to compare

When moving from one stage to the next, focus on three questions:

1. How many processes or threads are created as connections increase?
2. What happens when a client remains connected but sends no data?
3. Which resource becomes the next constraint: memory, scheduling, worker availability, or file descriptors?

The benchmark reports answer these questions with the measured numbers and explain the trade-off behind each architecture.

## Environment

- **OS:** Linux Mint (x86_64)
- **Compiler:** `g++`
- **Stress driver:** Python 3
- **Network:** loopback (`127.0.0.1`)
- **Server port:** `8080`

## Learning path

Start with [Stage 01](./01-process-per-connection/), read its benchmark report, then compare the implementation and measurements with [Stage 02](./02-thread-pool/) and [Stage 03](./03-epoll-event-loop/). The reports are intended to be read alongside the source code.
