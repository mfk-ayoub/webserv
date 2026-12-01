# Protected Header Zone: Reparse Strategy Bug & Fix

**Context**: Step 12 implementation - Request reading handler with incremental recv  
**Status**: Resolved

## Problem Discovery

During testing of the request reading handler with large body streaming (>16KB), discovered that:
- Simple complete requests worked correctly
- Incremental requests (split packets) worked correctly  
- Large body requests (20KB POST) **hung or failed** with body_size=0

### Symptoms
```
test_large_body... Final state: 0, body size: 0
```
- Connection remained in `CONN_READING_REQUEST` state
- Request body was empty despite sending 20KB
- No parse errors or timeouts

## Root Cause Analysis

### Issue 1: Non-blocking I/O in Tests
**Problem**: Test sockets created with `socketpair()` were **blocking by default**
- Edge-triggered recv loop would block waiting for more data instead of returning EAGAIN
- First test hung on second recv() call after parser returned defer()

**Fix**: Set O_NONBLOCK on both ends of socketpair
```cpp
int flags = fcntl(socks[0], F_GETFL, 0);
fcntl(socks[0], F_SETFL, flags | O_NONBLOCK);
```

### Issue 2: Buffer-Full Handling Order
**Problem**: When buffer reached 16KB capacity, code immediately returned 431 error
- Didn't attempt to parse first
- Parser could have triggered Protected Header Zone rollback, freeing space
- Premature error prevented body streaming

**Fix**: Parse first when buffer full, then check if rollback freed space
```cpp
if (remaining == 0) {
    // Parse first - might trigger rollback
    if (parser_.state() != http::Parser::BODY) {
        parser_.reset();
    }
    parser::InputStream stream(input_buffer_, input_filled_);
    parser::ParseResult<http::Request> result = parser_.parse(stream);
    
    if (result.is_partial()) {
        size_t reset_point = parser_.consumed_bytes();
        if (reset_point > 0 && reset_point < input_filled_) {
            input_filled_ = reset_point;  // Rollback succeeded
            remaining = capacity - input_filled_;
            if (remaining == 0) {
                // Still no space - headers truly too large
                generate_error_response(431, ...);
            }
        }
    }
}
```

### Issue 3: **CRITICAL - Parser Reset During Body Streaming**

**The Fatal Flaw**: Unconditional `parser_.reset()` before every parse

#### What Happened
1. First recv: 16KB (buffer full) → Parse headers + 16336 bytes body
2. Parser copies 16336 bytes to `request_.body`, sets `body_received_=16336`
3. Parser returns `defer()` (need 4144 more bytes, content_length=20480)
4. **Rollback**: `input_filled_ = 48` (header_bytes)
5. Second recv: 4144 bytes into `buffer[48...]` → input_filled=4192
6. **BUG**: `parser_.reset()` called → clears `body_received_` AND `request_.body`!
7. Parser reparses headers + 4144 bytes body
8. Parser thinks `body_received_=4144`, but `content_length=20480`
9. Returns `defer()` again → infinite loop or stuck state

#### Why It's Wrong
The "reparse strategy" assumes we reparse from position 0 after each recv:
- Headers at `buffer[0...header_bytes]` - safe, immutable
- Body window at `buffer[header_bytes...input_filled_]` - reusable

But `parser_.reset()` does this:
```cpp
void Parser::reset() {
    state_ = METHOD;
    request_ = Request();  // ← CLEARS accumulated body!
    content_length_ = 0;
    body_received_ = 0;    // ← LOSES progress tracking!
}
```

**Desynchronization**:
- `request_.body` accumulates data across multiple recv() calls
- `body_received_` tracks how much we've copied
- Reset clears both, but buffer rollback preserves headers
- Parser loses context about what was already processed

#### The Fix: Conditional Reset

**Key insight**: Only reset parser state **before entering BODY phase**

```cpp
// Parse incrementally with reparse strategy
// CRITICAL: Only reset if not already parsing body
// During body streaming, keep parser state (body_received_, request_.body)
if (parser_.state() != http::Parser::BODY) {
    parser_.reset();
}
parser::InputStream stream(input_buffer_, input_filled_);
parser::ParseResult<http::Request> result = parser_.parse(stream);
```

**Why This Works**:
1. First parse: state=METHOD → reset() → parse headers → enter BODY state
2. Subsequent parses: state=BODY → **skip reset** → continue from BODY state
3. Parser maintains `body_received_` counter across recv() calls
4. `request_.body` accumulates all chunks without loss
5. When `body_received_ == content_length_`, parser returns valid()

**Changes Required**:
- Made `Parser::State` public enum
- Added `Parser::state()` getter
- Applied conditional reset in both parse paths (normal recv + buffer-full)

## Protected Header Zone Validation

### Design Recap
- **Headers**: `buffer[0...header_bytes]` - immutable (StringView targets)
- **Body window**: `buffer[header_bytes...16384]` - reusable sliding window
- **Rollback**: After body chunk copied, `input_filled_ = header_bytes`
- **Next recv**: Appends at `buffer[header_bytes]`, overwrites old body (safe)

### Test Scenario: 20KB POST Body
```
Headers: 48 bytes
Body: 20480 bytes (exceeds 16KB buffer)
Content-Length: 20480
```

**Execution Flow**:
```
Recv 1: 16384 bytes → buffer full
  Parse: headers(48) + body(16336) → copied to request_.body
  Rollback: input_filled_ = 48
  State: BODY, body_received_=16336

Recv 2: 4144 bytes at buffer[48]
  input_filled = 48 + 4144 = 4192
  Parse: headers(48) + body(4144) → appended to request_.body
  body_received_ = 16336 + 4144 = 20480 ✓
  body_received_ == content_length_ → return valid()
  State: CONN_PROCESSING
```

### Verification
All three test cases pass:
- ✅ `test_simple_get()` - 39 bytes, complete request
- ✅ `test_incremental()` - Split packet (21+19 bytes)
- ✅ `test_large_body()` - 20KB body in chunks, buffer streaming

## Lessons Learned

### 1. Reparse Strategy Subtlety
Reparsing from position 0 is NOT equivalent to fresh parsing:
- Must preserve state accumulated across iterations
- Reset logic must be **context-aware**
- "Reparse" means "re-scan buffer", not "restart parsing"

### 2. Test Environment Realism
- Blocking vs non-blocking I/O semantics differ significantly
- Edge-triggered epoll requires O_NONBLOCK
- socketpair() defaults are not network-socket defaults

### 3. Buffer Management Complexity
Protected Header Zone adds state dependencies:
- Parser state (METHOD/HEADERS/BODY)
- Buffer cursor position (input_filled_)
- Body accumulation (request_.body, body_received_)

All three must remain synchronized during rollback.

### 4. Incremental Parsing State Machine
The parser is a **stateful incremental parser**, not a stateless one:
- Can be paused mid-body and resumed
- Must maintain progress across buffer reuse cycles
- Reset is an initialization operation, not a per-parse operation

## Implementation Notes

### Modified Files
1. `src/server/Connection.cpp`:
   - Added conditional reset in `handle_read_request()`
   - Fixed buffer-full parse-first logic
   
2. `include/http/Parser.hpp`:
   - Made `State` enum public
   - Added `state()` getter

3. `test/test_request_reading.cpp`:
   - Added O_NONBLOCK to socketpair sockets
   - Adjusted test timing for Unix domain socket buffering

### No Changes Needed
- Parser body handling logic was correct
- Protected Header Zone rollback logic was correct
- consumed_bytes() return value was correct

The bug was **purely in the reset invocation timing**.

## Future Considerations

### Alternative Approaches Not Taken
1. **Separate header/body buffers** - More memory, simpler logic
2. **No reparse strategy** - Track lexer position, more complex state
3. **Stream body directly to disk** - Needed for file uploads anyway

The current approach is optimal for the 16KB buffer constraint with StringView zero-copy headers.

### Potential Enhancements
- Add parser state validation asserts
- Document state transitions explicitly
- Consider state machine visualization for complex parsers
