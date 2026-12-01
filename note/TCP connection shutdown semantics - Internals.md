# TCP connection shutdown semantics internals

## 1. What `shutdown()` actually does internally

When we call:

```c
shutdown(sock, SHUT_WR);
```

on a TCP socket, the kernel:

1. **Stops accepting new data from the user to send** (wer `send()` will fail with `EPIPE` after any queued data is flushed).
2. **Queues a TCP FIN** to be sent *after* all queued outbound data is transmitted.
3. **Keeps the receive side open** so we can still `read()` from the socket until the peer sends their FIN (EOF).

Inside the kernel:

* The socket’s send-half state changes to `CLOSE_WAIT` on our side after peer’s FIN.
* The TCP state machine is in **half-close**: outbound is done, inbound may still receive data.
* The FIN isn’t sent until all *already queued* data is acknowledged — which is the “reliability” bit.

So `shutdown(SHUT_WR)` doesn’t cut the wire — it says, “I’m done talking, but I’m still listening.” This preserves TCP’s ordered, reliable delivery guarantees for all data sent before the FIN.


## 2. Why it’s considered reliable

Reliability here means:

* **No silent data loss**: TCP ensures all queued data is acknowledged by the peer before sending FIN.
* By waiting for EOF from the peer, we also ensure they’ve received and processed our data before closing.

If we just `close()` on a non-blocking socket without care, we might:

* Return early while data is still in the kernel buffer
* Cause a TCP RST if `SO_LINGER` is set wrong, dropping unacknowledged data

With the `shutdown` → `read` until EOF sequence, we *force the TCP state machine* to finish the handshake properly on both directions.


## 3. What if `shutdown()` isn't available?

We can approximate a write-half shutdown in constrained environments, but we usually can’t reproduce the kernel’s exact semantics:

* Simply don’t call `write()`/`send()` anymore.
* On some environments, setting the socket to read-only (`fcntl` and closing the duplicate write FD in `dup2`) can mimic a write shutdown — but closing a duplicated write FD may not send a FIN until all references are closed (behavior depends on the platform and descriptor semantics).
* At the raw TCP level, we could mark the FIN flag in the outgoing segment, basically constructing and sending a FIN ourselves which requires privileged raw sockets and effectively replicates what `shutdown(SHUT_WR)` does.

In the end without a proper half-close, we can’t perfectly mimic the “I’m done sending but still want to receive” behavior — we’ll either close both ways or keep both open, or fallback to application-level “End of stream” message (Length prefix or explicit END frame) or protocol-level signals (e.g. TLS close_notify) to indicate “I’m done sending but will still receive.”


## 4. Recommendation

* **Avoid `SO_LINGER` entirely** in non-blocking mode (`O_NONBLOCK`).
* Use `shutdown()` then `read()` until EOF to end the connection reliably.
* If we must use `SO_LINGER`, do it in blocking sockets where we *expect* `close()` to block until timeout, and understand the risk.

