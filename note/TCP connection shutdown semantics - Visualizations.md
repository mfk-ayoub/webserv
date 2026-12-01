# TCP connection shutdown semantics visualizations

## Semantics

### 1. Default `close()`

```mermaid
sequenceDiagram
    box Host
    participant App as Application layer
    participant Kernel as Transport layer
    end

    participant Peer

    App->>Kernel: Invoke close()
    Kernel->>Peer: Send queued data
    Kernel->>Peer: Send FIN
    Peer->>Kernel: Send data ACK
    Peer->>Kernel: Send FIN ACK
    Peer->>Kernel: Send FIN
    Kernel-->>App: Connection teardown completes
```

### 2. Timed `close()`

```mermaid
sequenceDiagram
    box Host
    participant App as Application layer
    participant HostKernel as Transport layer
    end

    box Peer
    participant PeerKernel as Transport layer
    end

    App->>HostKernel: Invoke setsockopt() with SO_LINGER (Timeout T)
    App->>HostKernel: Invoke close()
    HostKernel->>PeerKernel: Send queued data
    HostKernel-->>App: Block until ACKs or linger timeout elapsed
    HostKernel->>PeerKernel: Send FIN
    PeerKernel->>HostKernel: Send FIN ACK
```

### 3. Abortive `close()`

```mermaid
sequenceDiagram
    box Host
    participant App as Application layer
    participant HostKernel as Transport layer
    end

    box Peer
    participant PeerKernel as Transport layer
    end

    App->>HostKernel: Invoke setsockopt() with SO_LINGER (Timeout 0)
    App->>HostKernel: Invoke close()
    HostKernel->>PeerKernel: Send RST
    PeerKernel->>HostKernel: Abort connection
```

### 4. Graceful close (`shutdown()` then `read()` until EOF)

```mermaid
sequenceDiagram
    box Host
    participant App as Application layer
    participant HostKernel as Transport layer
    end

    box Peer
    participant PeerKernel as Transport layer
    end


    App->>HostKernel: Invoke shutdown() on write end (Half-close)
    HostKernel->>PeerKernel: Send queued data
    HostKernel->>PeerKernel: Send FIN
    PeerKernel->>HostKernel: Send data ACK
    PeerKernel->>HostKernel: Send FIN ACK
    PeerKernel->>HostKernel: Send remaining data
    App->>HostKernel: Invoke read() until EOF
    App->>HostKernel: Invoke close() (Full-close)
```

## Mapping to TCP States transitions

### 1. Default `close()`

```mermaid
stateDiagram-v2
    [*] --> ESTABLISHED
    ESTABLISHED --> FIN_WAIT_1: Host invoke close() (Sends FIN)
    FIN_WAIT_1 --> FIN_WAIT_2: Peer send FIN ACK
    FIN_WAIT_2 --> TIME_WAIT: Peer send FIN
    TIME_WAIT --> CLOSED: Timeout
```

### 2. Timed `close()`

```mermaid
stateDiagram-v2
    [*] --> ESTABLISHED
    ESTABLISHED --> FIN_WAIT_1: Host invoke close() (Sends FIN)/Blocks until ACK or linger timeout elapsed
    FIN_WAIT_1 --> FIN_WAIT_2: Peer send FIN ACK
    FIN_WAIT_2 --> TIME_WAIT: Peer send FIN
    TIME_WAIT --> CLOSED: Timeout
```

### 3. Abortive `close()`

```mermaid
stateDiagram-v2
    [*] --> ESTABLISHED
    ESTABLISHED --> CLOSED: Host invoke close() (Sends RST)
```

### 4. Graceful close (`shutdown()` then `read()` until EOF)

```mermaid
stateDiagram-v2
    [*] --> ESTABLISHED
    ESTABLISHED --> FIN_WAIT_1: Host invoke shutdown() on write end (Half-close/Sends FIN)
    FIN_WAIT_1 --> FIN_WAIT_2: Peer send FIN ACK
    FIN_WAIT_2 --> TIME_WAIT: Peer send FIN/Host invoke read() until EOF
    TIME_WAIT --> CLOSED: Timeout
```

