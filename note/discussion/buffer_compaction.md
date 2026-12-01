# Buffer Compaction for Body Streaming

## Problem (Confirmed Critical Bug)

**Issue**: The 16KB buffer architecture had a ceiling on request body size.

### Root Cause
- **Headers**: Zero-copy `StringView` pointers → Must stay in buffer
- **Body**: Copied to `std::string request_.body` → Should be removed from buffer
- **Bug**: Body bytes stayed in buffer after copying, filling it up

### Failure Scenario
```
1. Upload 1MB file with Content-Length: 1048576
2. Recv #1: Read 16KB, copy to request_.body, BUT buffer still full
3. Recv #2: remaining = 16384 - 16384 = 0 → FAIL "Buffer Full"
```

**Effective Ceiling**: ~(16KB - Header_Size) for any request body

## Solution: Buffer Compaction During Body Phase

### Design Decision
We use **Hybrid Strategy**:
- **Headers phase**: Reparse strategy (reset parser, re-read from position 0)
  - Keeps implementation simple
  - Zero-copy StringView stays valid
- **Body phase**: Cursor strategy with buffer compaction
  - After copying chunk to `request_.body`, compact buffer
  - Move unconsumed bytes to start via `memmove()`
  - Update offsets in parser

### Why Not memmove() Compaction?
**CRITICAL**: Cannot move data to buffer[0] - would overwrite headers!
- StringView pointers target buffer[0...header_bytes]
- Moving body bytes to position 0 destroys method/path/headers
- Result: Segfault or garbage data when accessing request later

**Protected Header Zone is simpler and safer**:
- No memmove() needed (just integer reset)
- Headers never touched (StringView always valid)
- Body overwritten automatically on next recv (already copied)

### Implementation

#### Parser Changes
```cpp
// Track where body starts in buffer
std::size_t body_start_offset_;
std::size_t header_bytes_;  // Size of protected header zone

// Returns safe cursor reset point (header_bytes)
std::size_t consumed_bytes() const {
    if (state_ == BODY) {
        // Return protected zone size
        // Connection will reset input_filled_ to this value
        return header_bytes_;
    }
    return 0;  // Not in body phase
}
```

#### Connection Changes (Step 12 implementation)
```cpp
// After each parse() during request reading:
std::size_t reset_point = parser_.consumed_bytes();
if (reset_point > 0 && reset_point < input_filled_) {
    // Reset cursor to end of headers (Protected Header Zone)
    // This discards body bytes while keeping headers intact
    input_filled_ = reset_point;
}
// Next recv() appends at buffer[header_bytes], overwriting old body
```

### Flow Example: 1MB Upload

```
Initial: Content-Length: 1048576, 16KB buffer

Recv #1: Read 16KB (headers + 14KB body)
  - Parse: Headers complete, header_bytes_ = 2048 (PROTECTED ZONE)
  - Body: Copy 14KB to request_.body, body_received_ = 14336
  - Reset cursor: consumed_bytes() = 2048
  - input_filled_ = 2048 (headers preserved, body discarded!)

Recv #2: Read at buffer[2048]
  - Recv 14KB into buffer[2048...16384]
  - Parse: Reparse from 0 (sees headers + new 14KB body)
  - Body: Copy 14KB to request_.body, body_received_ = 28672
  - Reset cursor: input_filled_ = 2048

Recv #3: Read at buffer[2048] (overwrites Recv #2 body, safe!)
  - Recv 14KB into buffer[2048...16384]
  - Parse: Reparse from 0 (sees headers + new 14KB body)
  - Body: Copy to request_.body, body_received_ = 43008
  - Reset cursor: input_filled_ = 2048

... (continues until 1048576 bytes received)

Final: 
  - request_.body.size() = 1048576
  - buffer[0...2048] = headers (NEVER overwritten, StringView valid)
  - buffer[2048...end] = last body chunk (garbage after copy)
  - Buffer usage: 2048 (headers) + 14336 (body window) = 16384 bytes
```

### Benefits
1. **Unlimited body size**: Stream GB files with 16KB buffer
2. **Zero-copy headers**: StringView still valid (never moved)
3. **Minimal changes**: Only affects body parsing phase
4. **Backward compatible**: Headers still use reparse strategy

### Performance
- **Headers**: O(header_size) reparse per recv (acceptable, ~2KB)
- **Body**: O(1) cursor reset per recv (no data movement!)
- **Memory**: Fixed 16KB (protected headers + body window)

### Alternative Considered: memmove() to Position 0
Initial proposal: Compact buffer by moving to start with memmove().

**FATAL FLAW - Rejected**:
- Would overwrite headers at buffer[0]
- StringView pointers (method, path, headers) would become garbage
- Memory safety violation, potential segfault

**Corrected to Protected Header Zone**:
- Reporter's original suggestion: reset input_filled_ = header_bytes
- Simple, safe, no data movement needed
- Headers remain untouched for StringView validity

## Status
- ✅ Parser updated with consumed_bytes() (Protected Header Zone)
- ✅ Removed mark_compacted() (not needed, just reset cursor)
- ✅ Connection.cpp documented with corrected implementation
- ⏳ Step 12 will implement cursor reset logic
- ✅ Verified compiles with no warnings

## Testing Plan (Step 12)
1. Test 1KB body (smaller than window)
2. Test 20KB body (1 compaction)
3. Test 1MB body (64 compactions)
4. Verify headers remain valid via StringView
5. Stress test with concurrent large uploads
