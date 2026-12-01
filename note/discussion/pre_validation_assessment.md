# Pre-Validation Assessment Report

**Date:** December 5, 2025
**Status:** In-Progress Analysis
**Purpose:** Validate TCP shutdown semantics, FD/memory leaks, CGI implementation, and concurrent connection handling

---

## 1. TCP Connection Shutdown Semantics

### Reference Specification (from TCP docs):
- **Graceful Close Pattern**: `shutdown(SHUT_WR)` → `read()` until EOF → `close()`
- **Avoid SO_LINGER**: Non-blocking sockets + SO_LINGER = unpredictable behavior
- **Half-Close**: shutdown(SHUT_WR) sends FIN but keeps receive side open
- **Reliability**: Ensures all queued data is acknowledged before closing

### Current Implementation Analysis:

#### ✅ **CORRECT PATH: Normal Response Completion**
**Location:** `Connection::handle_write_response()` lines 369-376
```cpp
shutdown(fd_, SHUT_WR);  // Send FIN
state_ = CONN_DRAINING;
drain_start_ = time_source_->now();
// Modify epoll to EPOLLIN only (drain phase)
if (event_source_) {
    event_source_->mod_fd(fd_, EPOLLIN | EPOLLET);
}
```
**Analysis:** ✅ Follows spec perfectly
- Calls `shutdown(SHUT_WR)` after sending all response data
- Transitions to CONN_DRAINING state
- Registers for EPOLLIN to drain peer's final data
- Sets drain_start_ timestamp for timeout enforcement

#### ✅ **CORRECT PATH: File Streaming Completion**
**Location:** `Connection::handle_write_response()` lines 443-450
```cpp
close(streaming_fd_);
streaming_fd_ = -1;
shutdown(fd_, SHUT_WR);  // Send FIN
state_ = CONN_DRAINING;
drain_start_ = time_source_->now();
```
**Analysis:** ✅ Follows spec perfectly
- Closes file descriptor first (regular file)
- Then applies TCP shutdown sequence identically

#### ✅ **CORRECT PATH: Drain Phase**
**Location:** `Connection::handle_drain()` lines 481-510
```cpp
// Graceful close: drain peer's final transmission
char discard_buffer[4096];

while (true) {
    ssize_t n = recv(fd_, discard_buffer, sizeof(discard_buffer), 0);
    
    if (n > 0) {
        // Received data - discard and continue draining
        continue;
    } else if (n == 0) {
        // Peer sent FIN - clean shutdown complete
        close(fd_);
        fd_ = -1;
        state_ = CONN_CLOSED;
        return;
    } else {
        // n < 0: error or would block
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // Edge-triggered exhaustion - wait for next EPOLLIN
            return;
        }
        // Real error - force close
        close(fd_);
        fd_ = -1;
        state_ = CONN_CLOSED;
        return;
    }
}
```
**Analysis:** ✅ Perfect implementation
- Reads and discards data until peer FIN (n==0)
- Handles EAGAIN properly (edge-triggered)
- Closes FD only after peer FIN or error
- Updates state to CONN_CLOSED

#### ✅ **CORRECT PATH: Drain Timeout**
**Location:** `Connection::is_timed_out()` lines 818-820
```cpp
case CONN_DRAINING:
    timeout = timeout_config_->drain_timeout;
    break;
```
**Location:** `Connection::handle_timeout()` lines 789-791
```cpp
// Other timeouts - close connection
if (fd_ >= 0) {
    close(fd_);
    fd_ = -1;
}
```
**Analysis:** ✅ Timeout enforcement works
- Drain timeout configured separately (5s typical)
- Timeout handler closes FD if drain takes too long
- Prevents indefinite hangs

### ⚠️ **POTENTIAL ISSUE: Error Paths Without Drain**

**Location:** `Connection::handle_read_request()` lines 333-347
```cpp
} else if (n == 0) {
    // Client closed connection (EOF)
    state_ = CONN_CLOSED;
    return;
} else {
    // n < 0: error or would block
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
        // Edge-triggered exhaustion - normal, wait for next EPOLLIN
        return;
    }
    // Real error (ECONNRESET, etc.) - close connection
    state_ = CONN_CLOSED;
    return;
}
```

**Analysis:** ⚠️ **Missing close() call**
- Sets `state_ = CONN_CLOSED` but **never calls `close(fd_)`**
- FD remains open until connection is released to pool
- FD is eventually closed in `Connection::reset()` (line 99)
- **Root Cause:** Relying on pool release to close FD

**Impact:**
- FD stays in epoll set until EventSource detects CONN_CLOSED state
- Not a leak (FD eventually closed in reset()), but **violates immediate cleanup principle**
- If EventSource doesn't check state before dispatching, could dispatch events to closed connection

#### ⚠️ **POTENTIAL ISSUE: handle_write_response Error Paths**

**Location:** `Connection::handle_write_response()` lines 383-397
```cpp
} else if (n == 0) {
    // Should not happen with send() on stream socket
    state_ = CONN_CLOSED;
    return;
} else {
    // n < 0: error or would block
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
        // Edge-triggered exhaustion - wait for next EPOLLOUT
        return;
    }
    // Real error - close connection
    state_ = CONN_CLOSED;
    return;
}
```

**Analysis:** ⚠️ **Same issue - missing close() call**
- Error paths set CONN_CLOSED without calling `close(fd_)`
- Inconsistent with drain path which explicitly closes FD

#### ⚠️ **POTENTIAL ISSUE: File Streaming Error Paths**

**Location:** Multiple places in file streaming (lines 414-473)
```cpp
// Pattern repeats:
close(streaming_fd_);
streaming_fd_ = -1;
state_ = CONN_CLOSED;
return;
```

**Analysis:** ⚠️ **Closes streaming_fd_ but not client fd_**
- Closes the file descriptor but not the socket
- Socket FD left dangling until pool release

### 🔴 **CRITICAL ISSUE: EventSource Cleanup**

**Location:** `EventSource::run()` line 73
```cpp
// Remove from epoll and handlers map (handler already closed FD)
del_fd(fd);
```

**Comment says "handler already closed FD"** but **Connection never closes FD on timeout!**

**Location:** `Connection::handle_timeout()` lines 789-791
```cpp
// Other timeouts - close connection
if (fd_ >= 0) {
    close(fd_);
    fd_ = -1;
}
```

**Analysis:** ✅ Actually does close FD!
- My initial reading was wrong - timeout handler DOES close FD
- Comment in EventSource is misleading but behavior is correct

### ⚠️ **ARCHITECTURAL ISSUE: EventHandler Lifecycle Contract**

**Problem:** Unclear ownership contract between EventSource and Connection

**Current Behavior:**
1. Connection sets `state_ = CONN_CLOSED` on errors
2. EventSource checks `is_timed_out()` or needs to detect CONN_CLOSED state
3. Connection FD gets closed in either:
   - `handle_timeout()` (explicit close)
   - `Connection::reset()` (pool release)
   - `~Connection()` (server shutdown)

**Question:** Who owns the FD closure responsibility?
- If Connection: Should close FD immediately when setting CONN_CLOSED
- If EventSource: Should call Connection::close() before del_fd()
- Current: **Split responsibility creates ambiguity**

### 🔴 **CRITICAL BUG: No Cleanup for CONN_CLOSED Connections**

**Finding:** EventSource has **NO MECHANISM** to detect and clean up CONN_CLOSED connections!

**Evidence:**
1. `EventSource::run()` only removes connections via timeout path
2. When `Connection::handle_event()` sets `state_ = CONN_CLOSED`, it just returns
3. FD stays in epoll, handler stays in map, connection stays acquired from pool
4. No code iterates handlers checking for CONN_CLOSED state
5. No code in main.cpp checks connection states

**Impact:**
- **FD Leak**: Socket FDs accumulate in epoll indefinitely
- **Connection Pool Leak**: Connections never released back to pool
- **Memory Leak**: Connection objects remain acquired
- **Eventual Pool Exhaustion**: Server will stop accepting connections

**Reproduction:**
1. Client sends invalid HTTP request
2. Connection sets `state_ = CONN_CLOSED` (line 345)
3. Connection returns from handle_event()
4. EventSource continues main loop
5. Connection never cleaned up - FD/pool slot lost forever

**Root Cause:** Architectural flaw in lifecycle management
- Connection expects EventSource to call `pool_.release()` after errors
- EventSource has no reference to ConnectionPool
- No coordination between EventSource and Server/ConnectionPool

---

## 2. FD Leak Analysis

### Potential Leak Vectors:

#### ✅ **Client Socket FD**
- Opened: `accept()` in Server.cpp line 240
- Closed paths:
  1. `Connection::reset()` line 99 ✅
  2. `Connection::handle_drain()` lines 495, 506 ✅
  3. `Connection::handle_timeout()` line 789 ✅
  4. `~Connection()` line 86 ✅
- **Status:** Properly closed in all paths

#### ✅ **Streaming File FD**
- Opened: StaticFileHandler via `open()`
- Closed paths:
  1. `Connection::reset()` line 103 ✅
  2. `Connection::handle_write_response()` multiple locations ✅
- **Status:** Properly closed

#### ✅ **CGI Pipe FDs**
- Opened: CGIHandler.cpp line 67 `pipe()`
- Child side closed: lines 98-114 (dup2 then close originals) ✅
- Parent side closed:
  1. `Connection::handle_cgi_write()` lines 536, 542 ✅
  2. `Connection::handle_cgi_read()` lines ~575 ✅
  3. `Connection::reset()` lines 109, 113 ✅
  4. `Connection::handle_timeout()` lines 775-780 ✅
- **Status:** Properly closed

#### ✅ **Listen Socket FDs**
- Opened: Server.cpp line 88-122 `socket()`
- Registered: Server.cpp line 38 `event_source_.add_fd()`
- Closed:
  1. Server constructor cleanup (line 42) on exception ✅
  2. ~Server() lines 57-58 ✅
- **Status:** Properly closed

#### ✅ **Epoll FD**
- Opened: EventSource.cpp line 15 `epoll_create()`
- Closed: EventSource.cpp line 31 `~EventSource()` ✅
- **Status:** Properly closed

### ⚠️ **Edge Case: Connection Errors During Event Handling**

**Scenario:**
1. `Connection::handle_read_request()` encounters error
2. Sets `state_ = CONN_CLOSED` (lines 335, 345)
3. Returns to EventSource
4. EventSource continues dispatching events
5. **FD still in epoll set, not deregistered**

**Question:** Does EventSource check connection state after handle_event()?

**Search Needed:**
```cpp
// Is there logic like this somewhere?
if (conn->state() == CONN_CLOSED) {
    event_source_.del_fd(fd);
    pool_.release(conn);
}
```

---

## 3. Memory Leak Analysis

### ✅ **Connection Pool**
- Allocated: ConnectionPool.cpp line 18 `new Connection[capacity]`
- Freed: ConnectionPool.cpp line 25 `delete[] pool_`
- **Status:** RAII, properly managed

### ✅ **Router**
- Allocated: Server.cpp line 20 `new handler::Router`
- Freed: Server.cpp line 60 `delete router_`
- **Status:** Properly managed

### ✅ **CGI Output Buffer**
- Type: `std::string cgi_output_` (member variable)
- Growth: Connection.cpp line 573 `cgi_output_.append()`
- Limit: Line 576 checks 10MB limit
- Cleared: Connection.cpp line 69 `cgi_output_.clear()`
- **Status:** Bounded growth, properly cleared on reset

### ✅ **Request/Response Objects**
- Type: Value members `http::Request request_`, `http::Response response_`
- Reset: Connection.cpp lines 128-129 assign default-constructed instances
- **Status:** Automatic cleanup via destructors

---

## 4. CGI Implementation Assessment

### Issue from CGI_semantics_assessment.md:

#### 🔴 **CRITICAL: Shebang Parsing is Non-Standard**

**Current Implementation:** `CGIHandler::parse_shebang()` lines 190-240
- Reads first 512 bytes of script
- Checks for `#!` magic
- Extracts interpreter path

**Problem:** This is **NOT** how standard web servers work!

**Standard Approaches:**
1. **OS Native (execve magic):** Kernel reads shebang if file is executable
2. **Config Mapping (Apache/Nginx):** `.php` → `/usr/bin/php-cgi`

**Limitations of Current Approach:**
- ❌ **PHP files without shebangs fail** (start with `<?php`, not `#!`)
- ❌ **Compiled binaries fail** (start with ELF magic `\x7fELF`, not `#!`)
- ❌ **Security risk:** Script controls interpreter (malicious shebang)

#### ⚠️ **Missing: Config-Based Interpreter Mapping**

**Expected Config:**
```toml
[server.cgi]
extension = ".php"
handler = "/usr/bin/php-cgi"

[[server.cgi]]
extension = ".py"
handler = "/usr/bin/python3"
```

**Current Config:** Only has `cgi_enabled = true/false` flag

**Recommendation:** Add interpreter mapping to config **before** assessment

#### ⚠️ **Missing: REMOTE_ADDR Implementation**

**Location:** CGIHandler.cpp line 136
```cpp
build_environment(request, route, script_path, "0.0.0.0"); // TODO: Get peer addr from connection
```

**Problem:** Hardcoded "0.0.0.0" instead of real peer address

**Required Fix:**
- Connection stores `peer_addr_` (struct sockaddr_storage) from accept()
- Need helper to convert to string via `inet_ntop()`
- Pass real IP to build_environment()

#### ✅ **Correct: FD_CLOEXEC on Pipes**

**Location:** CGIHandler.cpp lines 76-79
```cpp
fcntl(pipe_stdin[0], F_SETFD, FD_CLOEXEC);
fcntl(pipe_stdin[1], F_SETFD, FD_CLOEXEC);
fcntl(pipe_stdout[0], F_SETFD, FD_CLOEXEC);
fcntl(pipe_stdout[1], F_SETFD, FD_CLOEXEC);
```

**Analysis:** ✅ Correct
- Sets FD_CLOEXEC atomically after pipe creation
- Defense-in-depth loop closes FDs 3-256 in child (lines 114-116)

#### ✅ **Correct: Non-Blocking Pipe I/O**

**Location:** CGIHandler.cpp lines 166-167
```cpp
fcntl(pipe_stdin[1], F_SETFL, O_NONBLOCK);
fcntl(pipe_stdout[0], F_SETFL, O_NONBLOCK);
```

**Analysis:** ✅ Correct
- Parent pipe ends are non-blocking
- Registered with epoll for async I/O

#### ✅ **Correct: CGI Process Reaping**

**Location:** Connection.cpp lines 715-740 `reap_cgi_process()`
```cpp
pid_t result = waitpid(cgi_pid_, &status, WNOHANG);
```

**Analysis:** ✅ Correct
- Uses WNOHANG (non-blocking)
- Called from EventSource timeout loop
- Prevents zombie processes

---

## 5. Concurrent Connection Handling

### Verification Needed:

#### 1. **Edge-Triggered Exhaustion Pattern**

**Check locations:**
- `handle_read_request()` recv() loop ✅
- `handle_write_response()` send() loop ✅
- `handle_drain()` recv() loop ✅
- `handle_cgi_write()` write() loop ✅
- `handle_cgi_read()` read() loop ✅
- `Server::accept_connections()` accept() loop ✅

**Pattern:** All locations loop until EAGAIN/EWOULDBLOCK ✅

#### 2. **Connection Isolation**

**Test Case:** Does slow client block other connections?
- Answer: NO - each connection has independent state machine
- Evidence: Integration test (test_slow_client_isolation) passed

#### 3. **Partial Request Handling**

**Test Case:** Does incremental parsing work?
- Answer: YES - parser returns `defer()` for partial requests
- Evidence: Integration test (test_partial_request) passed

#### 4. **Connection Pool Exhaustion**

**Behavior:** Server sends 503 and continues serving existing connections
- Location: Server.cpp lines 243-244
- Evidence: Manual testing showed 503 response when pool full

---

## 6. Action Items

### 🔴 **SHOW-STOPPER (Must Fix Immediately):**

#### 1. **Add EventSource cleanup loop for CONN_CLOSED connections**
   **Problem:** Connections that error during handle_event() are never cleaned up
   **Solution:** Add cleanup loop after event dispatch:
   ```cpp
   // After dispatching events in EventSource::run()
   std::vector<int> closed_fds;
   for (std::map<int, EventHandler*>::iterator it = handlers_.begin(); 
        it != handlers_.end(); ++it) {
       Connection* conn = dynamic_cast<Connection*>(it->second);
       if (conn && conn->state() == CONN_CLOSED) {
           closed_fds.push_back(it->first);
       }
   }
   for (size_t i = 0; i < closed_fds.size(); ++i) {
       del_fd(closed_fds[i]);
       // Need pool reference to call pool_.release()
   }
   ```
   **Challenge:** EventSource doesn't have ConnectionPool reference!
   **Alternative Solutions:**
   - A) Add cleanup callback to EventHandler interface
   - B) Make Connection close FD immediately + set special marker
   - C) Pass ConnectionPool to EventSource constructor

#### 2. **Add close(fd_) calls to all CONN_CLOSED transitions**
   **Locations:** Lines 335, 345, 385, 395, 424, 460, 473 (see analysis above)
   **Current:** Sets state without closing FD
   **Fix:** Add `close(fd_); fd_ = -1;` before every `state_ = CONN_CLOSED;`
   **Rationale:** Immediate cleanup, prevents stale FD in epoll

### CRITICAL (Must Fix Before Validation):

#### 3. **Implement config-based CGI interpreter mapping**
   **Problem:** Shebang-only approach fails for PHP/binaries
   **Solution:** Add to Config.cpp:
   ```cpp
   struct CGIMapping {
       std::string extension;  // ".php", ".py", ".pl"
       std::string handler;    // "/usr/bin/php-cgi", "/usr/bin/python3"
   };
   std::vector<CGIMapping> cgi_mappings;
   ```
   **Update CGIHandler:** Check config mappings before parsing shebang

#### 4. **Fix REMOTE_ADDR implementation**
   **Problem:** Hardcoded "0.0.0.0" in CGIHandler.cpp line 136
   **Solution:**
   - Add helper to Connection: `std::string peer_ip_string() const`
   - Use `inet_ntop()` to convert `peer_addr_` to string
   - Pass real IP to `build_environment()`

### HIGH PRIORITY (Should Fix):

#### 5. **Document EventHandler FD ownership contract**
   **Problem:** Split responsibility between EventSource/Connection unclear
   **Solution:** Update EventHandler interface documentation with lifecycle rules

### ARCHITECTURAL DECISION NEEDED:

**Question:** Who should close the FD when connection errors?
- **Option A:** Connection closes immediately (defensive)
- **Option B:** EventSource cleanup loop closes (centralized)
- **Option C:** Both (redundant but safe)

**Recommendation:** Option C (defense-in-depth)
- Connection closes FD immediately when entering CONN_CLOSED
- EventSource cleanup loop releases to pool
- Provides redundancy, no way for FD to leak

---

## 7. Test Plan

### Unit Tests Needed:
1. **TCP Shutdown Sequence Test**
   - Verify shutdown(SHUT_WR) called before close()
   - Verify drain phase reads until EOF
   - Verify drain timeout enforced

2. **FD Leak Test**
   - Open/close 10000 connections
   - Check /proc/self/fd count before/after
   - Verify no FD leaks

3. **CGI Interpreter Selection Test**
   - Test .php without shebang → should use config handler
   - Test .py with shebang → should use shebang
   - Test compiled binary → should execute directly

### Integration Tests Needed:
1. **Concurrent Connection Stress Test**
   - 100 simultaneous connections
   - Verify isolation (slow client doesn't block others)

2. **CGI Environment Variable Test**
   - Verify REMOTE_ADDR is real IP (not 0.0.0.0)
   - Verify all CGI/1.1 variables present

---

## Status Summary

### ✅ **WORKING:**
- TCP shutdown sequence (normal path)
- FD cleanup in all normal paths
- Connection pool management
- CGI pipe management
- Edge-triggered exhaustion
- Connection isolation

### ⚠️ **NEEDS ATTENTION:**
- Missing close() calls in error paths
- CGI interpreter selection (shebang-only)
- REMOTE_ADDR hardcoded to "0.0.0.0"
- EventSource CONN_CLOSED detection

### ❌ **CRITICAL BUGS:**
- Connection sets CONN_CLOSED without closing FD
- No config-based CGI interpreter mapping
- PHP/binary CGI scripts will fail

---

**Next Steps:** Address critical issues before proceeding to validation phase.
