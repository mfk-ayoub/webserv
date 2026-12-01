# TCP connection shutdown semantics overview (Interaction between `SO_LINGER` and `O_NONBLOCK`)

## 1. Context

TCP is *reliable*, but **reliability stops at the kernel’s socket buffer**.
If we `close()` a socket, the kernel tries to send any queued data — but depending on socket options, blocking mode, and timeouts, the close may or may not wait for all data to be acknowledged.

`SO_LINGER` and `O_NONBLOCK` change the way `close()` behaves:

* **`SO_LINGER`** (`setsockopt(..., SO_LINGER, ...)`) lets us control whether `close()` waits for pending data to be sent and acknowledged, and for how long.

  * `SO_LINGER` with `l_onoff=1` and `l_linger>0`: `close()` becomes *blocking* up to `l_linger` seconds while the TCP FIN/ACK completes or resets if time expires.
  * `SO_LINGER` with `l_onoff=1` and `l_linger=0`: `close()` aborts the connection immediately, sending a TCP RST and discarding unsent data — this **breaks reliability**.

* **`O_NONBLOCK`** (`fcntl(fd, F_SETFL, O_NONBLOCK)`) changes I/O calls so they return immediately rather than blocking — including the `close()` if combined with linger.

When we mix them, subtle and often undesirable things happen:

* If we set **`O_NONBLOCK`** and **`SO_LINGER`**, `close()` can still *fail* with `EWOULDBLOCK` before sending all data, because non-blocking mode forbids it from waiting.
* If we set **`SO_LINGER`** to 0 (RST on close) to avoid blocking, we throw away unacknowledged data — TCP stops being reliable.

That’s why we shouldn't try to guarantee TCP reliability by mixing `SO_LINGER` with non-blocking sockets. We’ll either block unpredictably, get partial sends, or reset the connection prematurely.


## 2. The recommended alternative  (`shutdown()` then `read()` until EOF)

The “`shutdown()`followed by`read()` until EOF technique is a but a *graceful close*:

1. **Invoke `shutdown(sock, SHUT_WR)`**
   This tells TCP: “I’m done sending, but I’m still willing to read.”
   TCP sends a FIN, indicating end of data in the sending direction.

2. **Continue reading until `read()` returns EOF**
   This ensures the peer has sent all their final data and acknowledged ours.
   By the time we hit EOF, TCP’s graceful teardown is complete.

3. **Invoke `close()`**
   At this point, no data is lost, and we’re not blocking unpredictably.

Because non-blocking processes usually uses some multiplexing machinery to wait for readability, it works fine in non-blocking mode.


## 3. Why is `SO_LINGER` vs `O_NONBLOCK` a problem?

This boild down to *when using non-blocking sockets, `SO_LINGER` doesn't work the way people expect*. If we turn on both linger and non-blocking, we’ve entered undefined-behavior territory: our close might fail early, block unpredictably, or reset the connection:

* **TCP is full-duplex**: shutdown is half-close, `close()` is full-close.
  Mixing `SO_LINGER` with non-blocking often means `close()` won’t actually wait for sends, which defeats the point of `SO_LINGER`.
* Non-blocking `close()` with linger enabled can *return before all data is sent*, peer might get truncated data without error visible to our side.
* Setting linger to 0 to avoid blocking means we send an RST — essentially throwing away unsent data and skipping TCP’s reliability contract.


## 4. Expanded practical implications:

* If our app depends on all data being received **before** the connection closes, the only safe, portable, non-blocking approach is:

  * Ensure `send()` returns all bytes
  * Call `shutdown(SHUT_WR)`
  * Wait for peer EOF

* `SO_LINGER` can be okay in blocking mode batch tools or single-threaded command-line utilities, but is risky in non-blocking servers.
* In a high-performance event-driven server using `SO_LINGER` is almost always unnecessary and can cause subtle bugs.

