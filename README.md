# MANTIS — Memory Arena & Native Tracking Infrastructure System

Mantis is a lightweight, 16-byte aligned custom memory allocator written in C, built on top of `mmap` with segregated free lists, immediate block coalescing, and minimal metadata overhead (4-byte block headers).

> [!WARNING]
> **Project Status: Stage 1 (Early Release)**
>
> This repository currently represents the first stage of the Mantis allocator. Several advanced features are already implemented locally or in active testing, and I will be rolling them out gradually — sometimes with frequent, incremental updates (such as adding a single function along with its documentation and benchmarks). Community feedback, bug reports, and ideas are super welcome and directly shape the next steps!
>
> **Please note:**
> - Stage 1 is **not thread-safe** — use it from a single thread only (see [Known Bottlenecks](#known-bottlenecks-and-areas-for-improvement)).
> - It is **not yet a drop-in replacement** for `malloc`/`free` (e.g. `mantfree(NULL)` is not a no-op yet).
> - The current `make test` is a benchmark and stress harness. A proper **correctness test suite will be added a bit later** (see [Testing](#testing)).

---

## Table of Contents

- [Current Features (Stage 1)](#current-features-stage-1)
- [Benchmarks](#benchmarks)
  - [1. Sequential Fresh Allocation](#1-sequential-fresh-allocation-without-free)
  - [2. Mixed and Random Size Workloads](#2-mixed-and-random-size-workloads)
  - [3. Allocation into Freed Holes](#3-allocation-into-freed-holes)
  - [4. Deallocation and Pair Benchmarks](#4-deallocation-free-and-pair-benchmarks)
  - [5. Full-Arena Stress Test](#5-full-arena-stress-test-and-coalescing-200-mib-arena)
- [Known Bottlenecks and Areas for Improvement](#known-bottlenecks-and-areas-for-improvement)
- [Testing](#testing)
- [Roadmap](#roadmap)
- [Build and Installation](#build-and-installation)
- [Quick Start](#quick-start)
- [Contributing and Feedback](#contributing-and-feedback)

---

## Current Features (Stage 1)

- **16-byte memory alignment** guaranteed for all returned pointers.
- **Compact 4-byte `BlockHeader`** design with size-class bucketing (`FreeList` for free blocks and `OccList` for large allocations, i.e. blocks above 128 KiB). The header occupies the last 4 bytes of a 16-byte slot, so user data always starts on a 16-byte boundary. The 12 bytes between the end of the data and the next header are usable, so a block of `n` units holds `16·n + 12` bytes. Block sizes therefore step through 28, 44, 60, 76, … usable bytes, and the **minimum block occupies 32 bytes** (28 usable).
- **Immediate block coalescing** — adjacent free blocks are merged on `mantfree` to prevent heap fragmentation.
- **Fixed 200 MiB arena** reserved with a single `mmap` call; no dynamic growth yet (see Stage 2).
- **Zero external dependencies** beyond standard POSIX/Linux system calls (`mmap`). The library is linked with `-pthread` in preparation for thread safety, but does not use any threading primitives yet.
- **Flexible build targets:** compiles as both a static (`libmantis.a`) and a shared (`libmantis.so`) C library.

---

## Benchmarks

**Setup**

| Parameter | Value |
|---|---|
| Compiler flags | `cc -Wall -Wextra -O2 -fPIC` |
| CPU pinning | single core (the benchmark pins itself to the core it starts on; core 8 in the reported run) |
| Threads | single-threaded benchmarks only |
| Statistic | median of 21 runs |
| Warm-up | glibc heap pre-warmed (96 MiB) to eliminate page-fault noise |
| Unit | nanoseconds per operation (**ns/op**) — lower is better |

In the tables, the **faster** result in each row is in bold. In the charts, the **bars** are glibc and the **line** is Mantis.

> [!NOTE]
> All results are from a single machine and a single-threaded workload. Block sizes in the benchmarks go up to 8800 B, so the large-block path (above 128 KiB) is not covered yet. Results on your hardware will differ — benchmark reports from other machines are very welcome.

### 1. Sequential Fresh Allocation (Without free)

| Block Size | Iterations | glibc malloc | Mantis | Speedup |
|---:|---:|---:|---:|---:|
| 16 B | 2,000 | 8.7 ns | **4.1 ns** | 2.13x |
| 33 B | 2,000 | 8.3 ns | **5.5 ns** | 1.51x |
| 64 B | 2,000 | 8.9 ns | **7.5 ns** | 1.19x |
| 75 B | 2,000 | 9.9 ns | **7.5 ns** | 1.32x |
| 1024 B | 1,000 | 12.8 ns | **10.6 ns** | 1.21x |
| 8800 B | 200 | 27.4 ns | **18.3 ns** | 1.50x |

```mermaid
xychart-beta
    title "Fresh Allocation (ns/op) — bars: glibc malloc, line: Mantis"
    x-axis ["16B", "33B", "64B", "75B", "1KB", "8.8KB"]
    y-axis "Latency (ns)" 0 --> 30
    bar [8.7, 8.3, 8.9, 9.9, 12.8, 27.4]
    line [4.1, 5.5, 7.5, 7.5, 10.6, 18.3]
```

### 2. Mixed and Random Size Workloads

| Workload Scenario | Iterations | glibc | Mantis | Speedup |
|---|---:|---:|---:|---:|
| 16..8800 B cycle alloc | 10,000 | 21.3 ns | **8.7 ns** | 2.43x |
| 16..8800 B cycle free (forward) | 10,000 | **12.6 ns** | 16.0 ns | 0.78x |
| 16..8800 B cycle free (reverse) | 10,000 | 6.1 ns | **4.8 ns** | 1.27x |
| 1..2000 B random alloc | 10,000 | 27.0 ns | **9.0 ns** | 3.01x |
| 1..2000 B random free (forward) | 10,000 | 19.2 ns | **15.4 ns** | 1.24x |
| 1..2000 B random free (reverse) | 10,000 | 20.0 ns | **5.3 ns** | 3.78x |

```mermaid
xychart-beta
    title "Mixed and Random Workloads (ns/op) — bars: glibc, line: Mantis"
    x-axis ["C Alloc", "C Free F", "C Free R", "R Alloc", "R Free F", "R Free R"]
    y-axis "Latency (ns)" 0 --> 30
    bar [21.3, 12.6, 6.1, 27.0, 19.2, 20.0]
    line [8.7, 16.0, 4.8, 9.0, 15.4, 5.3]
```

> **Legend:** `C` = cycle (16..8800 B), `R` = random (1..2000 B), `F` = forward free order, `R` (after "Free") = reverse free order.

### 3. Allocation into Freed Holes

| Block Size | Iterations | glibc malloc | Mantis | Speedup |
|---:|---:|---:|---:|---:|
| 16 B | 5,000 | 4.2 ns | **3.9 ns** | 1.06x |
| 64 B | 5,000 | **4.4 ns** | 6.2 ns | 0.72x |
| 1024 B | 2,500 | **7.2 ns** | 7.3 ns | 0.99x |
| 8800 B | 500 | 9.4 ns | **5.7 ns** | 1.66x |

```mermaid
xychart-beta
    title "Allocation into Freed Holes (ns/op) — bars: glibc malloc, line: Mantis"
    x-axis ["16B", "64B", "1KB", "8.8KB"]
    y-axis "Latency (ns)" 0 --> 12
    bar [4.2, 4.4, 7.2, 9.4]
    line [3.9, 6.2, 7.3, 5.7]
```

### 4. Deallocation (free) and Pair Benchmarks

#### 4.1. Sequential free

| Block Size | Iterations | glibc | Mantis | Relative Speed |
|---:|---:|---:|---:|---:|
| 16 B | 10,000 | **4.0 ns** | 14.6 ns | 0.28x |
| 24 B | 10,000 | **4.1 ns** | 15.0 ns | 0.28x |
| 64 B | 10,000 | **4.3 ns** | 15.1 ns | 0.29x |
| 89 B | 10,000 | **5.2 ns** | 16.4 ns | 0.32x |
| 96 B | 10,000 | **4.4 ns** | 14.8 ns | 0.30x |
| 1024 B | 5,000 | **9.1 ns** | 17.5 ns | 0.52x |
| 8800 B | 1,000 | **8.5 ns** | 15.5 ns | 0.54x |

```mermaid
xychart-beta
    title "Sequential Free (ns/op) — bars: glibc free, line: Mantis free"
    x-axis ["16B", "24B", "64B", "89B", "96B", "1KB", "8.8KB"]
    y-axis "Latency (ns)" 0 --> 20
    bar [4.0, 4.1, 4.3, 5.2, 4.4, 9.1, 8.5]
    line [14.6, 15.0, 15.1, 16.4, 14.8, 17.5, 15.5]
```

#### 4.2. Freeing Every Other Block (Even vs. Odd Coalescing Cost)

Freeing **even** blocks leaves both neighbors occupied (no merge occurs), while freeing **odd** blocks triggers immediate boundary-tag coalescing with both adjacent free blocks:

| Block Size & Pattern | Iterations | glibc | Mantis | Relative Speed |
|---|---:|---:|---:|---:|
| 16 B (even) | 5,000 | **4.4 ns** | 6.2 ns | 0.71x |
| 16 B (odd) | 5,000 | **4.4 ns** | 16.2 ns | 0.27x |
| 64 B (even) | 5,000 | **4.9 ns** | 6.7 ns | 0.73x |
| 64 B (odd) | 5,000 | **4.4 ns** | 16.1 ns | 0.27x |
| 1024 B (even) | 2,500 | **7.6 ns** | 13.6 ns | 0.56x |
| 1024 B (odd) | 2,500 | **10.0 ns** | 16.5 ns | 0.60x |
| 8800 B (even) | 500 | 8.8 ns | **7.7 ns** | 1.14x |
| 8800 B (odd) | 500 | **11.6 ns** | 18.0 ns | 0.64x |

```mermaid
xychart-beta
    title "Even vs Odd Free (ns/op) — bars: glibc free, line: Mantis free"
    x-axis ["16E", "16O", "64E", "64O", "1KE", "1KO", "8.8KE", "8.8KO"]
    y-axis "Latency (ns)" 0 --> 20
    bar [4.4, 4.4, 4.9, 4.4, 7.6, 10.0, 8.8, 11.6]
    line [6.2, 16.2, 6.7, 16.1, 13.6, 16.5, 7.7, 18.0]
```

> **Legend:** `E` = even blocks, `O` = odd blocks.

#### 4.3. Tight malloc + free Pair (1,000,000 Iterations)

| Block Size | Iterations | glibc | Mantis | Relative Speed |
|---:|---:|---:|---:|---:|
| 16 B | 1,000,000 | **5.5 ns** | 13.0 ns | 0.42x |
| 64 B | 1,000,000 | **5.5 ns** | 13.0 ns | 0.42x |
| 1024 B | 1,000,000 | **5.5 ns** | 13.3 ns | 0.41x |

```mermaid
xychart-beta
    title "Malloc + Free Pair (ns/op) — bars: glibc, line: Mantis"
    x-axis ["16B", "64B", "1KB"]
    y-axis "Latency (ns)" 0 --> 16
    bar [5.5, 5.5, 5.5]
    line [13.0, 13.0, 13.3]
```

### 5. Full-Arena Stress Test and Coalescing (200 MiB Arena)

To verify block reuse and coalescing, the entire arena is filled to capacity, every 2nd (or 4th) block is freed, an oversized allocation is checked to ensure it returns `NULL` while holes remain isolated, and 20 full reuse cycles are executed before freeing everything.

> **Note:** *Data Volume* counts only the requested payload. Each block occupies the rounded-up size plus a 16-byte slot for the header, so a 16 B request occupies 32 B and a 64 B request occupies 80 B. This is why 16 B blocks fill the 200 MiB arena with only 100 MiB of data.

| Block Size | Pattern | Total Blocks | Data Volume | Freed / Reused | Free Latency | Alloc Latency | Coalescing Check |
|---:|---|---:|---:|---:|---:|---:|---|
| 16 B | Every 2nd | 6,553,534 | 100.0 MiB | 3,276,767 | 7.7 ns | 7.7 ns | ✅ 100% coalesced (0 leaks) |
| 64 B | Every 2nd | 2,621,413 | 160.0 MiB | 1,310,706 | 14.7 ns | 17.3 ns | ✅ 100% coalesced (0 leaks) |
| 64 B | Every 4th | 2,621,413 | 160.0 MiB | 655,353 | 27.1 ns | 37.3 ns | ✅ 100% coalesced (0 leaks) |
| 1024 B | Every 2nd | 201,647 | 196.9 MiB | 100,823 | 20.2 ns | 21.2 ns | ✅ 100% coalesced (0 leaks) |
| 8800 B | Every 2nd | 23,787 | 199.6 MiB | 11,893 | 22.4 ns | 26.9 ns | ✅ 100% coalesced (0 leaks) |

```mermaid
xychart-beta
    title "Full-Arena Stress Test (ns/op) — bars: Mantis free, line: Mantis alloc"
    x-axis ["16B 1/2", "64B 1/2", "64B 1/4", "1KB 1/2", "8.8KB 1/2"]
    y-axis "Latency (ns)" 0 --> 40
    bar [7.7, 14.7, 27.1, 20.2, 22.4]
    line [7.7, 17.3, 37.3, 21.2, 26.9]
```

---

## Known Bottlenecks and Areas for Improvement

While Stage 1 achieves strong allocation speeds and full coalescing in the stress tests, several areas require further engineering work.

### 1. `mantfree()` latency overhead (~13–18 ns vs. glibc's ~4–5.5 ns)

**Root cause:** on every single `mantfree()` call, Mantis:

- checks adjacent blocks (inspecting the headers of both previous and next neighbors to see if they are free) to perform immediate coalescing;
- updates the segregated free lists (unlinking and re-inserting blocks when merging).

Even when neighbors are occupied (even blocks), reading and verifying neighbor metadata adds constant overhead. When neighbors are free (odd blocks), unlinking and merging increases latency from 6.2 ns to 16.2 ns for 16-byte blocks.

**Planned fix:** introduce a lightweight per-thread small-block cache (similar to `tcache`) and deferred/lazy coalescing to bypass neighbor checks on hot paths and bring `mantfree()` and `malloc + free` pair latency down to the ~4–5 ns range.

### 2. No thread safety (single global arena)

**Root cause:** Stage 1 uses one global arena and one global set of free lists, and there is **no locking at all** — neither during allocation and deallocation, nor during lazy initialization of the arena. Calling `mantalloc`/`mantfree` from several threads at the same time is undefined behavior.

**Planned fix:** first a global lock as a correctness baseline, then thread-local arenas and lock-free fast paths (Stage 3). Once the lock is in place, contention will become a measurable bottleneck of its own.

### 3. Fixed initial arena capacity

**Root cause:** Stage 1 operates within a fixed pre-mapped arena; allocations exceeding the remaining capacity return `NULL` rather than dynamically growing.

**Planned fix:** automatic multi-arena chaining and dedicated `mmap` backing for oversized blocks (Stage 2).

### 4. Incomplete POSIX allocator drop-in surface

**Missing functions:** `mantcalloc`, `mantrealloc`, `aligned_alloc`, and `LD_PRELOAD` symbol interposition (`malloc`/`free` wrappers) are still in progress.

**Behavior that differs from the C standard:**

- `mantfree(NULL)` terminates the process with `exit(1)` instead of doing nothing, as `free(NULL)` does. Freeing an invalid pointer or double-freeing a block also terminates the process.
- The size argument of `mantalloc` is a signed `int`, not `size_t`: a single request is limited to 2 GiB, and a negative value is not rejected.

**Planned fix:** standard-conforming `NULL` handling, `size_t` sizes, and the missing API functions before `LD_PRELOAD` support is added.

### 5. Block granularity and minimum block size

**Root cause:** the header itself is only 4 bytes, but blocks are allocated in 16-byte steps with usable sizes of 28, 44, 60, … bytes, and the smallest block is 32 bytes (28 usable). Every request from 1 to 28 bytes therefore occupies 32 B of the arena, and requests that are an exact multiple of 16 (16, 64, 1024, …) occupy 16 B more than requested.

**Planned fix:** pool allocators for fixed-size small objects (see the Roadmap), which do not need a per-object header.

### 6. Fixed-size free-list table

**Current state:** the table of free-block sizes has a fixed capacity of 256 slots, and the rehash function that is meant to grow it is not wired in yet. How the allocator behaves when a very large number of *different* free-block sizes exist at the same time has **not been tested yet**.

**Planned:** a dedicated stress test for this case, with results published here later, and table growth if the test shows it is needed.

### 7. Large-block path is not benchmarked

**Root cause:** allocations above 128 KiB are tracked through `OccList` in 512-byte units, but the current benchmarks stop at 8800 B, so this path has no performance numbers and only limited test coverage.

**Planned fix:** add large-block benchmarks and tests together with Stage 2 (dedicated `mmap` backing for oversized blocks).

### Summary

| # | Issue | Impact | Planned fix | Stage |
|---:|---|---|---|---|
| 1 | `mantfree()` latency (~13–18 ns vs ~4–5.5 ns) | Slower `free` and `malloc + free` pairs | Per-thread small-block cache + lazy coalescing | — |
| 2 | No thread safety | Single-threaded use only | Global lock, then thread-local arenas and lock-free fast paths | 3 |
| 3 | Fixed arena capacity | `NULL` when the arena is full | Multi-arena chaining + `mmap` for large blocks | 2 |
| 4 | Incomplete POSIX API | No drop-in replacement yet | `calloc`, `realloc`, `aligned_alloc`, `LD_PRELOAD`, standard `free(NULL)` | — |
| 5 | 32 B minimum block, 16 B steps | Tiny requests occupy 32 B; 16 B requests use 50% of their block | Pool allocators for small fixed-size objects | — |
| 6 | Fixed free-list table (256 slots) | Not verified yet — results will be shown later | Stress test, then table growth if needed | — |
| 7 | Large blocks not benchmarked | No numbers for allocations above 128 KiB | Large-block benchmarks and tests | 2 |

---

## Testing

The current `make test` target builds and runs `main.c`, which is a **benchmark and stress harness** rather than a unit test suite:

- it compares Mantis against glibc on the workloads described above;
- the full-arena test prints `OK` / `FAIL` for block reuse, coalescing and the `NULL`-on-exhaustion check;
- the process exit code does not reflect those `FAIL` results yet.

> [!NOTE]
> **More tests will be added a bit later.** Planned: automated correctness tests with a non-zero exit code on failure (alignment, data integrity, double-free and invalid-pointer handling, coalescing invariants), large-block tests, free-list table stress tests, and multi-threaded tests once thread safety lands.

---

## Roadmap

Many of these components are already partially built and will be published step by step:

- [ ] **Multi-Arena & Large Object Support** — dedicated arenas for oversized allocations and automatic arena expansion.
- [ ] **Automated Test Suite** — correctness, edge-case and (later) multi-threaded tests with proper pass/fail exit codes.
- [ ] **Pool & Arena Allocators** — specialized fixed-size pool and region-based allocators for high-throughput workloads.
- [ ] **Thread Safety & Fast `free` Path** — per-thread caches, lazy coalescing, and per-thread arena architecture for safe, low-latency concurrent allocations.
- [ ] **Built-in Memory Debugger (Valgrind alternative)** — lightweight native memory tracking, leak detection, and heap inspection without external instrumentation overhead.
- [ ] **Full Standard API** — `calloc`, `realloc`, and `LD_PRELOAD` drop-in replacement support.

---

## Build and Installation

### Requirements

- Linux / WSL
- GCC
- GNU Make

### Build the library

Clone the repository and run `make` to build both `libmantis.a` and `libmantis.so`:

```bash
git clone https://github.com/maximemitlin-lgtm/mantis-allocator.git
cd mantis-allocator
make
```

### Run benchmarks and stress tests

```bash
make test
```

This builds the library and runs the benchmark and stress harness from `main.c` (see [Testing](#testing)). A full run takes from about ten seconds to a couple of minutes depending on the machine — wait for the `Done` message. A dedicated correctness test suite will be added later.

### System-wide installation (optional)

Install headers to `/usr/local/include` and libraries to `/usr/local/lib`:

```bash
sudo make install
```

---

## Quick Start

### Usage example

> [!IMPORTANT]
> Stage 1 is single-threaded only, the arena is fixed at 200 MiB, and `mantalloc` returns `NULL` when it is exhausted — always check the result.

Include `mantis.h` in your C project:

```c
#include <stdio.h>
#include "mantis.h"

int main(void) {
    int *arr = (int *)mantalloc(10 * sizeof(int));

    if (!arr) {
        return 1;
    }

    for (int i = 0; i < 10; i++) {
        arr[i] = i * 10;
    }

    printf("arr[5] = %d\n", arr[5]);

    mantfree(arr);
    return 0;
}
```

### Compiling your code with Mantis

Local linking:

```bash
gcc main.c -L. -Wl,-rpath,. -lmantis -pthread -o app
```

If installed system-wide (`sudo make install`):

```bash
gcc main.c -lmantis -pthread -o app
```

---

## Contributing and Feedback

Since this project is evolving iteratively, any feedback — whether it's benchmark results on your machine, edge-case bug reports, or architectural suggestions — is greatly appreciated.

Feel free to open an [Issue](https://github.com/maximemitlin-lgtm/mantis-allocator/issues) or submit a Pull Request!

If you find Mantis useful, consider giving the repository a ⭐ on GitHub.
