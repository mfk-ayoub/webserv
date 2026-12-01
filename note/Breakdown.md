# Webserv Architecture Breakdown

This document provides a comprehensive breakdown of the webserv HTTP/1.0 server implementation, explaining how all components work together from startup to shutdown.

---

## 1. High-Level Architecture

```
┌─────────────────────────────────────────────────────────────────────┐
│                           main.cpp                                  │
│  ┌──────────────┐  ┌───────────────┐  ┌──────────────────────────┐  │
│  │ Config Load  │→ │ EventSource   │→ │ Server                   │  │
│  │ (TOML Parse) │  │ (epoll loop)  │  │ (listen + accept)        │  │
│  └──────────────┘  └───────────────┘  └──────────────────────────┘  │
└─────────────────────────────────────────────────────────────────────┘
                              ↓
┌──────────────────────────────────────────────────────────────────────┐
│                    ConnectionPool                                    │
│  ┌─────────────────────────────────────────────────────────────────┐ │
│  │ Connection[0] │ Connection[1] │ ... │ Connection[max_conn-1]    │ │
│  │ (fd, state,   │               │     │                           │ │
│  │  buffers,     │               │     │                           │ │
│  │  parser)      │               │     │                           │ │
│  └─────────────────────────────────────────────────────────────────┘ │
└──────────────────────────────────────────────────────────────────────┘
                              ↓
┌─────────────────────────────────────────────────────────────────────┐
│                      Request Handling                               │
│  ┌──────────────┐  ┌───────────────┐  ┌──────────────────────────┐  │
│  │ http::Parser │→ │ Router        │→ │ Handler                  │  │
│  │ (lazy parse) │  │ (route match) │  │ (Static/Upload/CGI/Redir)│  │
│  └──────────────┘  └───────────────┘  └──────────────────────────┘  │
└─────────────────────────────────────────────────────────────────────┘
```

---

## 2. Component Layers

### Layer 1: Parser Infrastructure (`parser/`)
Generic, reusable parsing primitives shared by TOML and HTTP parsers.

| Component        | Purpose                                                      |
| ---------------- | ------------------------------------------------------------ |
| `StringView`     | Non-owning string slice into fixed buffers (prevents copies) |
| `InputStream`    | Character stream with position/line tracking                 |
| `CharClass`      | Character classification (is_digit, is_alpha, etc.)          |
| `Lexer<Policy>`  | Policy-based tokenizer (TOML/HTTP use different policies)    |
| `ParseResult<T>` | Result monad: `valid(T)` / `partial()` / `invalid(msg)`      |

**Key Design**: StringView references fixed-size buffers in Connection, enabling zero-copy lazy parsing that survives across epoll iterations.

#### Parser/Lexer Zero-Copy Architecture

The parsing system is designed around a critical constraint: **non-blocking I/O with incremental parsing**. Data arrives in chunks via `recv()`, and the parser must handle partial requests across multiple `epoll` iterations without copying data.

```
Fixed Input Buffer (64KB)                 StringView References
┌────────────────────────────────────┐
│ GET /path HTTP/1.0\r\n             │    method_ ──► "GET"
│ Host: example.com\r\n              │    path_   ──► "/path"
│ Content-Length: 12\r\n             │    headers["Host"] ──► "example.com"
│ \r\n                               │
│ Hello World!                       │    body ──► "Hello World!"
└────────────────────────────────────┘
        ↑                                      ↑
    Buffer never reallocates              Views point into buffer
```

**How It Works:**

1. **InputStream** wraps the fixed `input_buffer_[]` with position tracking
2. **Lexer** consumes characters, creating `StringView` slices into the buffer
3. **Parser** uses FSM states (METHOD→PATH→VERSION→HEADERS→BODY→COMPLETE)
4. **ParseResult** returns `defer()` when more data needed, preserving state
5. On next `recv()`, parsing resumes exactly where it left off

**Body Offset Tracking:**

When resuming body parsing after headers are complete, the parser tracks `body_start_offset_`:
```cpp
// In Parser::parse() - resuming in BODY state
if (state_ == BODY && body_start_offset_ > 0) {
    lexer.consume(body_start_offset_);  // Skip to body start
}
```

This prevents re-parsing headers and ensures body data is read from the correct buffer position.

**Why This Matters for Upload Integrity:**

Without proper offset tracking, resuming body parsing would read from buffer position 0 (headers), corrupting uploaded file data with HTTP header bytes.

### Layer 2: Configuration (`config/`)
TOML parsing and configuration model.

| Component       | Purpose                                                           |
| --------------- | ----------------------------------------------------------------- |
| `TOMLCharClass` | TOML-specific character classification                            |
| `Parser`        | TOML subset parser (tables, arrays, key-value)                    |
| `Document`      | Key-value storage with dotted key access                          |
| `Config`        | Structured configs: `GlobalConfig`, `ServerConfig`, `RouteConfig` |

### Layer 3: HTTP Protocol (`http/`)
HTTP/1.0 request parsing and response generation.

| Component       | Purpose                                              |
| --------------- | ---------------------------------------------------- |
| `HTTPCharClass` | HTTP-specific character rules (token, field chars)   |
| `Parser`        | Lazy HTTP parser (incremental, handles partial data) |
| `Request`       | Parsed request: method, path, headers, body          |
| `Response`      | Response builder: status, headers, body              |

### Layer 4: Server Infrastructure (`server/`)
Event-driven I/O and connection management.

| Component        | Purpose                                            |
| ---------------- | -------------------------------------------------- |
| `EventSource`    | epoll wrapper, main event loop, timeout management |
| `EventHandler`   | Interface for fd event callbacks                   |
| `TimeSource`     | Monotonic clock for timeout calculations           |
| `Connection`     | Client connection FSM with fixed buffers           |
| `ConnectionPool` | Pre-allocated connection slots                     |
| `Server`         | Listen socket management, accept handling          |
| `Trace`          | Optional debug logging to `/tmp/webserv_trace.log` |

### Layer 5: Request Handlers (`handler/`)
Request processing logic.

| Component           | Purpose                                   |
| ------------------- | ----------------------------------------- |
| `Handler`           | Abstract interface for request processing |
| `Router`            | Route matching + handler dispatch         |
| `StaticFileHandler` | Serve files, directory listing, DELETE    |
| `UploadHandler`     | File upload via POST                      |
| `CGIHandler`        | Fork/exec CGI scripts                     |
| `RedirectHandler`   | HTTP 301/302 redirects                    |

---

## 3. Startup Flow

```
main(argc, argv)
    │
    ├─1─► Parse command line (config file path)
    │
    ├─2─► load_config_file()
    │     ├─► Read file contents
    │     ├─► parser::InputStream(content)
    │     ├─► config::Parser.parse(stream) → Document
    │     └─► config::load_config(doc) → GlobalConfig
    │         └─► Validates paths, converts to ServerConfig/RouteConfig
    │
    ├─3─► Create EventSource (epoll instance)
    │
    ├─4─► Create ConnectionPool(max_connections)
    │     └─► Pre-allocates Connection array with fixed buffers
    │
    ├─5─► Setup signal handlers (SIGINT, SIGTERM → shutdown)
    │
    ├─6─► Create Server(cfg, event_source, pool)
    │     └─► For each ServerConfig:
    │         └─► For each listen address:
    │             ├─► Create socket (IPv4 or IPv6)
    │             ├─► Set SO_REUSEADDR
    │             ├─► Bind to address:port
    │             ├─► Listen(backlog=128)
    │             ├─► Set non-blocking
    │             └─► Register with EventSource (EPOLLIN|EPOLLET)
    │
    └─7─► event_source.run() [Main Event Loop]
```

---

## 4. Event Loop (EventSource::run)

```
while (!shutdown_requested_) {
    │
    ├─1─► epoll_wait(epfd, events, MAX_EVENTS, 1000ms)
    │     └─► Returns list of ready file descriptors
    │
    ├─2─► clock_.update()  [Update monotonic timestamp]
    │
    ├─3─► Check timeouts on all active connections
    │     └─► If timeout exceeded → close connection
    │
    └─4─► For each ready event:
          │
          ├─► Look up EventHandler from fd→handler map
          │
          └─► Call handler->handle_event(fd, events)
              │
              ├─► Server::handle_event() if listen socket
              │   └─► Accept new connections
              │
              └─► Connection::handle_event() if client socket
                  └─► Read/write/process based on state
}
```

---

## 5. Connection Lifecycle

### State Machine
```
                        ┌────────────────┐
                        │ CONN_READING   │◄──────────────────────┐
            accept()    │ _REQUEST       │                       │
     ───────────────►   └───────┬────────┘                       │
                                │ request complete               │
                                ▼                                │
                        ┌────────────────┐                       │
                        │ CONN_PROCESSING│                       │
                        └───────┬────────┘                       │
                                │                                │
          ┌─────────────────────┼─────────────────────┐          │
          │ CGI                 │ Static/Upload       │          │
          ▼                     ▼                     │          │
  ┌────────────────┐    ┌────────────────┐            │          │
  │CONN_CGI_WRITING│    │CONN_WRITING    │            │          │
  └───────┬────────┘    │_RESPONSE       │            │          │
          │             └───────┬────────┘            │          │
          ▼                     │                     │          │
  ┌────────────────┐            │                     │          │
  │CONN_CGI_READING│            │                     │          │
  └───────┬────────┘            │                     │          │
          │                     │                     │          │
          └─────────────────────┴─────────────────────┘          │
                                │                                │
                                ▼                                │
                        ┌────────────────┐                       │
                        │ CONN_DRAINING  │───(HTTP/1.1)──────────┘
                        └───────┬────────┘   (not implemented)
                                │
                                ▼
                        ┌────────────────┐
                        │ CONN_CLOSED    │
                        └────────────────┘
                                │
                                ▼
                        Release to pool
```

### Fixed Buffers
Each Connection has fixed-size buffers that never reallocate:
- `input_buffer_[INPUT_BUFFER_SIZE]` - Request data (default 64KB)
- `output_buffer_[OUTPUT_BUFFER_SIZE]` - Response data (default 64KB)
- `file_buffer_[FILE_BUFFER_SIZE]` - File streaming (default 32KB)

**Critical**: StringView from http::Parser references `input_buffer_`. Reallocation would invalidate views, so buffers are fixed at compile time.

---

## 6. Request Processing Flow

```
Connection::handle_event(EPOLLIN)
    │
    ├─1─► recv(fd, input_buffer + filled, remaining)
    │
    ├─2─► parser_.parse(input_buffer, filled)
    │     │
    │     ├─► PARTIAL: Need more data, return to epoll
    │     │
    │     ├─► INVALID: Generate 400 Bad Request
    │     │
    │     └─► VALID: Proceed to routing
    │
    └─3─► router_->route(request, response, connection)
          │
          ├─► match_route(path)
          │   └─► Longest prefix match on configured routes
          │
          ├─► validate_method(request, route)
          │   └─► Check method in route.methods (405 if not)
          │
          ├─► Validate max_body_size
          │   └─► 413 if exceeded
          │
          └─► select_handler(request, route)
              │
              ├─► redirect_to set? → RedirectHandler
              ├─► cgi_enabled? → CGIHandler
              ├─► upload_dir + POST? → UploadHandler
              └─► default → StaticFileHandler
```

---

## 7. Handler Details

### StaticFileHandler
```
process(request, route, response, connection)
    │
    ├─► Resolve path: route.root + request.path
    │
    ├─► If directory:
    │   ├─► Try index file (route.index)
    │   └─► If directory_listing enabled → generate listing
    │
    ├─► If file:
    │   ├─► Check access() for read permission
    │   ├─► stat() for size
    │   ├─► Set streaming mode for large files:
    │   │   └─► connection.set_streaming(fd, size)
    │   └─► Return 200 with Content-Type
    │
    └─► If DELETE method:
        └─► unlink() file, return 204 No Content
```

### UploadHandler

**Semantic:** Raw body storage - writes POST body directly to file. For multipart 
form uploads, use CGI with a script that parses multipart data.

**Route Requirement:** `upload_dir` must be set, method must be POST.

**Filename Resolution:**
1. Extract from URL path: `/upload/myfile.txt` → `myfile.txt`
2. Strip query strings: `/upload/file.txt?v=1` → `file.txt`
3. If empty path, generate unique: `upload_<hex>.bin`

**Filename Sanitization:**
- Allowed: alphanumeric, `.`, `-`, `_`, `,`, `(`, `)`, `[`, `]`, `@`, `#`, `$`, `%`, `+`, `=`, `~`
- Spaces converted to underscores
- Rejected: `/`, `\`, `..`, null bytes, hidden files (starting with `.`)
- Maximum: 255 characters

```
process(request, route, response, connection)
    │
    ├─► Validate POST method (405 otherwise)
    │
    ├─► Validate Content-Length header (411 if missing)
    │
    ├─► Check max_body_size (413 if exceeded)
    │
    ├─► Reject multipart/form-data (415 - use CGI instead)
    │
    ├─► Determine filename:
    │   ├─► From URI path (after last /, query stripped)
    │   └─► Generate unique if path empty
    │
    ├─► Sanitize filename (remove dangerous chars)
    │
    ├─► Write to: route.upload_dir + "/" + filename
    │   └─► open(O_CREAT|O_EXCL, 0644) prevents overwrite
    │
    └─► Return 201 Created with Location header
```

### CGIHandler
```
process(request, route, response, connection)
    │
    ├─► Resolve script path from request
    │
    ├─► Validate script exists and is executable
    │
    ├─► Determine interpreter (route.cgi_handler or shebang)
    │
    ├─► Setup pipes: stdin_pipe, stdout_pipe
    │
    ├─► fork()
    │   │
    │   ├─► Child:
    │   │   ├─► dup2() pipes to stdin/stdout
    │   │   ├─► Close all other FDs
    │   │   ├─► chdir() to script directory
    │   │   ├─► Setup CGI environment variables
    │   │   └─► execve(interpreter, [script], env)
    │   │
    │   └─► Parent:
    │       ├─► Close unused pipe ends
    │       ├─► Set pipes non-blocking
    │       ├─► Register with epoll
    │       └─► Set connection state to CONN_CGI_WRITING
    │
    └─► Event loop handles pipe I/O asynchronously
```

### RedirectHandler
```
process(request, route, response, connection)
    │
    ├─► Set status: route.redirect_code (301 or 302)
    │
    ├─► Set Location header: route.redirect_to
    │
    └─► Return redirect response
```

---

## 8. Configuration Directives

### Global Settings

| Directive         | Default | Description          |
| ----------------- | ------- | -------------------- |
| `max_connections` | 1024    | Connection pool size |

### Server Block (`[[server]]`)

| Directive       | Default            | Description                      |
| --------------- | ------------------ | -------------------------------- |
| `listen`        | `["0.0.0.0:8080"]` | Array of interface:port pairs    |
| `root`          | `.`                | Document root directory          |
| `index`         | `index.html`       | Default index file               |
| `error_pages`   | (none)             | Directory for custom error pages |
| `timeout`       | 30                 | Request timeout in seconds       |
| `max_body_size` | 1048576            | Default max body size (1MB)      |

### Route Block (`[[server.routes]]`)

| Directive           | Default      | Description                  |
| ------------------- | ------------ | ---------------------------- |
| `path`              | `/`          | URL path prefix              |
| `methods`           | `["GET"]`    | Allowed HTTP methods         |
| `root`              | (inherit)    | Override document root       |
| `index`             | `index.html` | Default index file           |
| `directory_listing` | false        | Enable directory listing     |
| `redirect_to`       | (none)       | Redirect target URL          |
| `redirect_code`     | 0            | HTTP redirect code (301/302) |
| `upload_dir`        | (none)       | Upload directory path        |
| `max_body_size`     | (inherit)    | Max body size for this route |
| `cgi_enabled`       | false        | Enable CGI execution         |
| `cgi_handler`       | (none)       | CGI interpreter path         |
| `cgi_extensions`    | []           | CGI file extensions          |

### Inheritance Rules

Routes inherit unset values from their parent server block:

| Field           | Sentinel Value    | Inherits From          |
| --------------- | ----------------- | ---------------------- |
| `root`          | empty string `""` | `server.root`          |
| `index`         | empty string `""` | `server.index`         |
| `max_body_size` | `0`               | `server.max_body_size` |

**Note:** `methods` does not inherit - defaults to `["GET"]` if not set.

**Implementation:** After loading all routes, the config loader propagates server values to routes with sentinel values. This ensures handlers always see complete configuration.

---

## 9. Route Semantic Types

Routes have implicit semantic types that govern their behavior. This is **not** a filesystem property—it's a **policy** based on route configuration.

### The Three Route Axes

```
Request URI → Location/Route Match → Logical Root Mapping → Handler Semantics
```

1. **Route (location)**: What conceptual intent does this path represent?
2. **Root mapping**: What filesystem location does it resolve to?
3. **Handler type**: What kind of representation is acceptable?

### Inferred Route Types

| Route Type   | Inferred From                     | Semantic Intent      | Directory Behavior      |
| ------------ | --------------------------------- | -------------------- | ----------------------- |
| **STATIC**   | No `upload_dir`, no `cgi_enabled` | Document serving     | Index → Autoindex → 403 |
| **UPLOAD**   | `upload_dir` set                  | Write endpoint       | **Always 403**          |
| **CGI**      | `cgi_enabled = true`              | Executable namespace | **Always 403**          |
| **REDIRECT** | `redirect_to` set                 | URL redirection      | N/A                     |

### Index and Autoindex Configuration

The `index` and `autoindex` directives control directory behavior:

#### Configuration Knobs

| Directive   | Values           | Description                                      |
| ----------- | ---------------- | ------------------------------------------------ |
| `index`     | filename or `""` | Default file to serve for directory requests     |
| `autoindex` | `true`/`false`   | Enable directory listing when index not found    |

#### Special Values

- `index = "index.html"` — Look for `index.html` in directories
- `index = ""` — **Disable index file lookup** (always use autoindex if enabled)
- `autoindex = true` — Show directory listing as fallback
- `autoindex = false` — Return 403 if no index file found

#### Complete Semantic Matrix

| `index` setting | `autoindex` | Index file exists? | Result                  |
| --------------- | ----------- | ------------------ | ----------------------- |
| `"index.html"`  | `false`     | **Yes**            | 200 + serve index.html  |
| `"index.html"`  | `false`     | **No**             | 403 Forbidden           |
| `"index.html"`  | `true`      | **Yes**            | 200 + serve index.html  |
| `"index.html"`  | `true`      | **No**             | 200 + directory listing |
| `""`            | `true`      | (ignored)          | 200 + directory listing |
| `""`            | `false`     | (ignored)          | 403 Forbidden           |

**Key Insight**: When `index = ""` is explicitly set, index file lookup is **skipped entirely**. The directory listing (if enabled) always shows, even if an `index.html` exists.

#### Configuration Examples

```toml
# Standard static route - serve index.html, fallback to listing
[[server.routes]]
path = "/docs"
index = "index.html"
autoindex = true

# Directory browser - always show listing, never serve index
[[server.routes]]
path = "/browse"
index = ""
autoindex = true

# Secure route - no listing, must have index file
[[server.routes]]
path = "/private"
index = "index.html"
autoindex = false
```

### Directory Listing Rules

> **Directory listing is a fallback representation for static document routes only.**

This is the semantic rule, not a filesystem quirk.

#### Static Routes (`/`, `/static`, `/assets`)

| autoindex | Condition                | Result               |
| --------- | ------------------------ | -------------------- |
| enabled   | directory, no index file | **200 + listing**    |
| enabled   | directory, index exists  | **200 + index file** |
| disabled  | directory (any)          | **403 Forbidden**    |
| n/a       | file                     | **200 + file**       |

#### Upload Routes (`/upload`, `/data`)

| autoindex | Condition | Result                    |
| --------- | --------- | ------------------------- |
| any       | directory | **403 Forbidden**         |
| any       | file      | depends (usually 403/404) |

**Why?** Listing leaks upload targets, filenames, and internal structure—violating endpoint intent.

#### CGI Routes (`/cgi-bin`, `/api`)

| autoindex | Condition       | Result                |
| --------- | --------------- | --------------------- |
| any       | directory       | **403 Forbidden**     |
| any       | executable file | **200 + exec result** |
| any       | non-executable  | **403 or 404**        |

**Why?** Listing executable paths is a security bug, not a feature.

### Why 403 and Not 404?

| Status | Meaning                                          |
| ------ | ------------------------------------------------ |
| 404    | Resource does not exist                          |
| 403    | Resource exists but representation is disallowed |

Directories **do exist**, but their representation is denied. Returning 404 would be lying.

### Implementation

In `StaticFileHandler::process()` for directories:

```cpp
bool is_static_route = route.upload_dir.empty() && !route.cgi_enabled;

if (!is_static_route) {
    response = http::Response::error(403, "Forbidden");
    return false;
}
// ... then normal index/autoindex logic for static routes
```

---

## 10. Path Resolution

### Static Files (Nginx root-style)
```
file_path = route.root + request.path

Example:
  request:     /images/photo.jpg
  route.path:  /images
  route.root:  /var/www
  result:      /var/www/images/photo.jpg
```

### Uploads
```
file_path = route.upload_dir + "/" + filename

Example:
  request:         POST /upload/photo.jpg
  route.upload_dir: /tmp/uploads
  result:          /tmp/uploads/photo.jpg
```

### CGI Scripts
```
script_path = route.root + request.path

Example:
  request:     /cgi-bin/script.py
  route.path:  /cgi-bin
  route.root:  /var/www
  result:      /var/www/cgi-bin/script.py
```

---

## 10. Error Handling

### Custom Error Pages
1. Check if `server.error_pages` is configured
2. Try to load `{error_pages}/{code}.html` (e.g., `404.html`)
3. Fall back to built-in HTML response if not found

### HTTP Status Codes

| Code    | Condition             |
| ------- | --------------------- |
| 200     | Success               |
| 201     | Upload created        |
| 204     | DELETE success        |
| 301/302 | Redirect              |
| 400     | Malformed request     |
| 403     | Permission denied     |
| 404     | Not found             |
| 405     | Method not allowed    |
| 408     | Request timeout       |
| 409     | Upload file exists    |
| 411     | Length required       |
| 413     | Payload too large     |
| 500     | Internal server error |
| 501     | Not implemented       |
| 502     | CGI error             |
| 504     | CGI timeout           |

---

## 11. Timeout Management

```
TimeoutConfig:
  request_timeout: 30s   # Time to complete HTTP request
  idle_timeout:    60s   # Idle connection timeout
  cgi_timeout:    300s   # CGI execution timeout
  drain_timeout:    5s   # Graceful close drain
```

Each `epoll_wait` iteration:
1. Update monotonic clock
2. For each active connection:
   - Calculate elapsed = now - last_activity
   - If elapsed > timeout for current state → close

---

## 12. Shutdown Flow

```
Signal handler (SIGINT/SIGTERM)
    │
    └─► event_source_->shutdown()
        └─► Sets shutdown_requested_ = true

EventSource::run() loop exit
    │
    └─► main() continues

main() cleanup:
    │
    ├─► delete srv (Server destructor)
    │   └─► Closes all listen sockets
    │
    ├─► ConnectionPool destructor
    │   └─► Closes all active connections
    │
    └─► EventSource destructor
        └─► Closes epoll fd
```

---

## 13. Design Principles

### Non-Blocking I/O
- All sockets set to `O_NONBLOCK`
- Single `epoll` instance for all I/O
- Edge-triggered mode (`EPOLLET`) for efficiency
- Never call `read()`/`write()` without epoll readiness

### Memory Safety
- Fixed-size buffers prevent reallocations
- StringView references stable memory
- Connection pool pre-allocates all slots
- No dynamic allocation during request handling

### Graceful Degradation
- Partial parse results allow incremental parsing
- Timeouts prevent resource exhaustion
- Custom error pages with fallback defaults
- Signal handling for clean shutdown

### Separation of Concerns
- Parser layer: protocol-agnostic tokenization
- HTTP layer: protocol-specific parsing
- Handler layer: request-specific logic
- Server layer: I/O and lifecycle management

---

## 14. Subject Compliance

| Requirement        | Implementation                   |
| ------------------ | -------------------------------- |
| Non-blocking       | All I/O via epoll, O_NONBLOCK    |
| Single epoll       | EventSource manages one epoll fd |
| No errno after I/O | Parse return codes, not errno    |
| CGI via fork       | CGIHandler uses fork()/execve()  |
| Static website     | StaticFileHandler                |
| File upload        | UploadHandler                    |
| GET/POST/DELETE    | Supported via route.methods      |
| Multiple ports     | Server iterates listen addresses |
| Custom error pages | Router::generate_error()         |
| Body size limit    | route.max_body_size              |
| Request timeout    | TimeoutConfig in Connection      |
| Directory listing  | StaticFileHandler                |
| Default index      | route.index                      |
