# Step 11: Accept Handler - Implementation Summary

**Server.cpp** - Edge-triggered accept loop implementation  
**Connection.hpp/cpp** - EventHandler interface implementation  
**EventSource.cpp** - poll_once() method for testing  
**test_accept.cpp** - 5 integration tests  

## Implementation Details

### Architecture

**Accept Flow**:
1. Server listens on configured addresses (Step 10)
2. EPOLLIN event on listen socket → Server::handle_event()
3. Server::accept_connections() - edge-triggered loop
4. accept() until EAGAIN (exhausts pending connections)
5. Allocate Connection from pool via acquire()
6. Set client FD non-blocking + FD_CLOEXEC
7. Register Connection (not Server) with epoll as handler
8. Connection handles its own events (Step 12)

**Connection as EventHandler**:
- Connection now implements EventHandler interface
- Registered with epoll for client socket events
- handle_event() stub (Step 12 implementation)
- is_timed_out() checks 30s since last_activity
- handle_timeout() closes FD and resets

### Key Features

1. **Edge-triggered exhaustion**:
   ```cpp
   while (accepts < MAX_ACCEPTS_PER_EVENT) {
       int client_fd = accept(listen_fd, NULL, NULL);
       if (client_fd == -1) {
           if (errno == EAGAIN || errno == EWOULDBLOCK) {
               break;  // No more connections
           }
           break;  // Other error
       }
       // Process accepted connection
   }
   ```

2. **Rate limiting**:
   - MAX_ACCEPTS_PER_EVENT = 10
   - Prevents SYN flood starvation
   - Remaining connections accepted on next epoll event

3. **Pool exhaustion handling**:
   ```cpp
   Connection* conn = pool_.acquire(client_fd);
   if (!conn) {
       send_503_and_close(client_fd);  // Service unavailable
       continue;
   }
   ```

4. **503 Response**:
   - HTTP/1.0 compliant
   - Sent directly without epoll (blocking OK - tiny response)
   - Socket closed immediately after
   - Content: "Service temporarily full."

5. **Error recovery**:
   - fcntl failure → release connection, continue
   - epoll registration failure → release connection, continue
   - Graceful degradation (accept what we can)

### Connection Lifecycle

**Before Step 11**:
- Connection in pool (CONN_CLOSED state)
- No FD, no handler registration

**After accept()**:
1. Pool allocation: `Connection* conn = pool_.acquire(client_fd)`
2. Connection init: Sets state to CONN_READING_REQUEST
3. set_nonblocking: O_NONBLOCK + FD_CLOEXEC
4. Epoll registration: `add_fd(client_fd, EPOLLIN | EPOLLET, conn)`
5. Connection active, awaiting request (Step 12)

**On timeout**:
1. EventSource checks `conn->is_timed_out(now)` (30s)
2. EventSource calls `conn->handle_timeout(now)`
3. Connection closes FD
4. EventSource calls `del_fd(client_fd)`
5. Connection returned to pool (reset on next acquire)

### EventSource Enhancement

Added `poll_once(timeout_ms)` for testing:
- Single epoll_wait() iteration
- Updates clock
- Checks timeouts
- Dispatches events
- Returns number of events processed
- Enables integration testing without run() loop

### Test Coverage (5 tests)

✅ **test_accept_single_connection**:
- Single client connects
- Verifies accepted (no immediate close)

✅ **test_accept_multiple_connections**:
- 5 concurrent clients
- All accepted successfully

✅ **test_accept_pool_exhaustion**:
- Pool size 3, 5 clients connect
- First 3 accepted, last 2 get 503

✅ **test_accept_nonblocking**:
- Verifies accept path sets non-blocking

✅ **test_accept_rate_limiting**:
- 15 clients (> 10 rate limit)
- First poll accepts 10
- Second poll accepts remaining 5
- All eventually accepted

### Plan Compliance

Per Plan Step 11:
- ✅ Loop accept() until EAGAIN
- ✅ Allocate from pool via acquire()
- ✅ Send 503 on pool exhaustion (stack buffer + send() + close())
- ✅ Set O_NONBLOCK + FD_CLOEXEC via fcntl()
- ✅ Register with epoll EPOLLIN | EPOLLET
- ✅ Record accept timestamp (via Connection::init() → touch())
- ✅ Store in handlers map (via EventSource::add_fd())
- ✅ Rate-limit accepts (max 10 per event)

### Notable Implementation Choices

1. **No peer address tracking**:
   - Plan mentions REMOTE_ADDR for CGI (Step 16)
   - Deferred to CGI step (would need getpeername workaround)
   - accept(listen_fd, NULL, NULL) for now

2. **Connection as handler**:
   - Connection implements EventHandler
   - Server only handles listen sockets
   - Clean separation: accept vs request processing

3. **Timeout simplification**:
   - Fixed 30s timeout for now
   - Step 20 will implement state-specific timeouts
   - (request, idle, CGI, drain)

4. **Error handling**:
   - All failures non-fatal
   - Continue accepting other connections
   - Graceful degradation

5. **503 response inline**:
   - No Response class yet (Step 13+)
   - Hardcoded HTTP/1.0 response
   - Blocking send() acceptable (tiny payload)

## Test Results

**All 98 tests passing**:
- Previous: 93 tests
- New: 5 accept tests
- **Total: 98 tests ✅**

## Integration Points

- **ConnectionPool**: acquire() allocates, returns NULL on exhaustion
- **EventSource**: add_fd() registers Connection as handler
- **Connection**: Now EventHandler, init() sets state to CONN_READING_REQUEST
- **TimeSource**: Connection tracks last_activity via touch()

## Files Modified

1. `include/server/Server.hpp` - Added accept_connections(), send_503_and_close()
2. `src/server/Server.cpp` - Implemented accept loop with rate limiting (70 lines)
3. `include/server/Connection.hpp` - Implements EventHandler interface
4. `src/server/Connection.cpp` - Stub EventHandler methods (28 lines)
5. `include/server/EventSource.hpp` - Added poll_once() for testing
6. `src/server/EventSource.cpp` - Implemented poll_once() (55 lines)
7. `test/test_accept.cpp` - 5 integration tests (280 lines)

**Total: ~433 lines of production + test code**
