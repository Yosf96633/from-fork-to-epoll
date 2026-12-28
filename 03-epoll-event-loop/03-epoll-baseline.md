# Epoll Event Loop Server: Empirical Cost Analysis

## Overview

This report measures the memory and thread cost of a single-threaded, non-blocking **`epoll` event-loop TCP server**, compared against Stage 01 (process-per-connection) and Stage 02 (thread pool).

Goal: Verify that a single event-loop thread can serve 1,000 concurrent connections while keeping memory flat and eliminating the idle-worker blocking problem of the thread pool.

---

## Test Environment

- **OS:** Linux Mint (x86_64)
- **Server:** `./server` — listening socket and accepted client sockets registered with `epoll`; client sockets set to `O_NONBLOCK`; single thread runs `epoll_wait()`
- **Client:** `./client --once --hold 30`
- **Stress Driver:** `python3 stress.py -n 1000 -t 30`
- **Listen Backlog:** 128
- **FD Limit (`ulimit -n`):** raised to 4096 for 1,000+ open sockets in one process

---

## Test Case: 1,000 Concurrent Client Burst

**Command:**
```bash
python3 stress.py -n 1000 -t 30
```

**Client driver output:**
```text
[launcher] started 1000 clients
1000/1000 requests answered in 41.84s
```

**Server Measurements:**

| Metric | Value |
|---|---|
| Server processes | **1** |
| Server threads (`nlwp`) | **1** |
| Total server RSS | **3,396 KB (~3.4 MB)** |
| Requests handled | 1000 / 1000 |

**Observation commands used:**
```bash
ps -C server -o pid,rss --no-headers | awk '{sum+=$2} END {print "total RSS KB:", sum}'
ps -o nlwp= -p $(pgrep -x server)
```

---

## Direct Comparison Across All 3 Stages (1,000 Connections)

| Metric | Stage 01: Fork | Stage 02: Thread Pool | Stage 03: Epoll |
|---|---|---|---|
| Server processes | ~1,006 | 1 | **1** |
| Server threads | ~1,006 | 9 (1 main + 8 workers) | **1** |
| Total RSS | ~1,075,540 KB (~1.05 GB) | ~3,744 KB (~3.7 MB) | **~3,396 KB (~3.4 MB)** |
| Idle client blocks worker? | No (dedicated process) | **Yes** | **No** |
| Scales with N connections | Process count & RAM 1:1 | Fixed threads, queue backs up if workers blocked | Fixed 1 thread, O(1) per ready fd |

---

## Key Findings

1. **Single thread handles all 1,000 connections.**  
   `nlwp = 1`, no worker threads, no `fork()` per client.

2. **Memory is the lowest of the three stages (~3.4 MB).**  
   Idle connections cost only kernel socket buffers + epoll watch list entries. No thread stacks, no process structs.

3. **Non-blocking sockets + `epoll_wait()` avoid idle blocking.**  
   Unlike Stage 02, a silent client does not freeze the server; `epoll_wait()` only wakes when sockets are actually readable.

4. **One-message-per-connection behavior in this benchmark:**  
   After `recv()` and `send("Got it\n")`, the server removes the fd from epoll and closes it. For multi-message persistent connections, omit the `EPOLL_CTL_DEL`/`close()` in the `bytes > 0` branch and only close on `bytes == 0` (client disconnect).

---

## Trade-offs

- **Complexity:** requires per-connection state handling (`EAGAIN`, partial reads, disconnects).
- **Single-thread CPU bound:** one `epoll` thread uses one CPU core. For multi-core scaling, modern servers run multiple event-loop threads/processes (e.g. Nginx workers + `SO_REUSEPORT`).
- **FD limit:** a single process holding 1,000+ client sockets requires `ulimit -n` raised above the default 1024 soft limit.

---

## Reproduction

```bash
cd 03-epoll-event-loop
g++ server.cpp -o server
g++ client.cpp -o client

ulimit -n 4096
./server
# in another terminal:
python3 stress.py -n 1000 -t 30
# in a third terminal:
ps -C server -o pid,rss --no-headers | awk '{sum+=$2} END {print "total RSS KB:", sum}'
ps -o nlwp= -p $(pgrep -x server)
```