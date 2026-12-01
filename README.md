# Webserv - HTTP/1.0 Web Server

A single-threaded, concurrent, non-blocking epoll-based web server implementation in C++98.

## Features

- **HTTP/1.0 Protocol** - Full compliance with HTTP/1.0 specification
- **Non-blocking I/O** - Single epoll instance for all waitable I/O operations
- **Static File Serving** - Efficient static content delivery
- **File Uploads** - Multipart form-data handling
- **CGI Support** - Execute dynamic scripts (Python, etc.)
- **Directory Listing** - Autoindex capability
- **HTTP Methods** - GET, POST, DELETE support
- **Security** - Path traversal prevention, header injection protection
- **Graceful Degradation** - Bounded resources, exception handling

## Building

```bash
make                 # Build server
make test           # Run unit tests (119+ tests)
make clean          # Clean object files
make fclean         # Clean everything
make re             # Rebuild
```

## Usage

```bash
./build/webserv <configuration_file>
```

Example:
```bash
./build/webserv config/example_minimal.toml
```

## Configuration

Configuration uses TOML format. See examples in `config/`:

- `example_minimal.toml` - Minimal working configuration
- `example_full.toml` - Complete feature showcase
- `example_cgi.toml` - CGI-focused configuration
- `webserv.toml` - Default configuration

### Configuration Options

**Global:**
- `max_connections` - Maximum concurrent connections

**Server Block (`[[server]]`):**
- `listen` - Array of interface:port pairs (e.g., `["0.0.0.0:8080", "[::]:8080"]`)
- `root` - Document root directory
- `index` - Default index file
- `timeout` - Request timeout in seconds
- `max_body_size` - Maximum request body size in bytes

**Route Block (`[[server.routes]]`):**
- `path` - URL path prefix
- `methods` - Allowed HTTP methods (`["GET", "POST", "DELETE"]`)
- `root` - Override document root for this route
- `index` - Override index file
- `directory_listing` - Enable/disable autoindex
- `redirect_to` - Redirect target
- `redirect_code` - Redirect status code (301/302)
- `upload_dir` - Directory for file uploads
- `max_body_size` - Override body size limit
- `cgi_enabled` - Enable CGI execution
- `cgi_extensions` - File extensions to execute as CGI (e.g., `[".py"]`)

### Path Resolution Semantics

This server uses **NGINX root semantics** for file resolution:

```
file_path = route.root + request_path
```

| Request            | Route      | Root    | Resolved Path           |
| ------------------ | ---------- | ------- | ----------------------- |
| `/index.html`      | `/`        | `www`   | `www/index.html`        |
| `/css/style.css`   | `/`        | `www`   | `www/css/style.css`     |
| `/cgi-bin/test.py` | `/cgi-bin` | `www`   | `www/cgi-bin/test.py`   |
| `/upload/file.txt` | `/upload`  | `/data` | `/data/upload/file.txt` |

**Key points:**
- The full request path (including route prefix) is appended to root
- Files must be placed at `root/route_path/filename`
- CGI scripts at `/cgi-bin/test.py` with `root=www` → file at `www/cgi-bin/test.py`
- Uploads to `/upload/` with `upload_dir=/data` → stored in `/data/`

### Route Semantic Types

Routes have implicit semantic types that determine allowed operations:

| Route Type   | Inferred From                     | Purpose              | Directory Access                        |
| ------------ | --------------------------------- | -------------------- | --------------------------------------- |
| **STATIC**   | No `upload_dir`, no `cgi_enabled` | Document serving     | Index file → Autoindex if enabled → 403 |
| **UPLOAD**   | `upload_dir` set                  | Write endpoint       | **Always 403**                          |
| **CGI**      | `cgi_enabled = true`              | Executable namespace | **Always 403**                          |
| **REDIRECT** | `redirect_to` set                 | URL redirection      | N/A                                     |

**Key rule:** Directory listing is a **server-synthesized representation** for static document routes only. Upload and CGI routes are not browseable—even with `autoindex = true`.

```toml
# Static route - listings allowed
[[server.routes]]
path = "/static"
autoindex = true  # ✓ Works - directory listing enabled

# Upload route - listings NEVER allowed  
[[server.routes]]
path = "/uploads"
upload_dir = "/data/uploads"
autoindex = true  # ✗ Ignored - returns 403 for directories

# CGI route - listings NEVER allowed
[[server.routes]]
path = "/cgi-bin"
cgi_enabled = true
autoindex = true  # ✗ Ignored - returns 403 for directories
```

**Why 403 Forbidden (not 404)?**
- 404 = resource does not exist
- 403 = resource exists but representation is denied

Directories exist, but their representation is disallowed for non-static routes.

## Testing

### Unit Tests (119+ tests)

```bash
make test
```

Test coverage:
- Parser foundations (StringView, Lexer, InputStream)
- HTTP/1.0 parser (incremental parsing, edge cases)
- TOML config parser (positive + negative cases)
- Server initialization (IPv4/IPv6, socket options)
- Connection pool (acquire/release, exhaustion)
- Epoll lifecycle (add/mod/del, error cases)
- Request handling (incremental, concurrent)
- Static files (path security, content-type)
- Upload handler (multipart, boundary parsing)
- CGI execution (fork/exec, pipes, timeouts)
- DELETE method
- Directory listing
- Security (header injection, path traversal)

### Integration Tests

```bash
# Start server
./build/webserv config/test_integration.toml

# In another terminal
./build/test/test_integration
```

Validates:
- Multiple simultaneous connections
- Non-blocking isolation (slow clients don't block fast clients)
- Edge-triggered incremental parsing

## Architecture

### Core Components

- **EventSource** - Single epoll instance managing all waitable I/O
- **TimeSource** - Monotonic time from `/proc/uptime`
- **ConnectionPool** - Pre-allocated fixed-size connection pool (1024 connections)
- **Server** - Listen socket management and accept handling
- **Connection** - State machine for request/response lifecycle
- **Parser** - Unified parsing framework for HTTP and TOML
- **Router** - Longest-prefix route matching
- **Handlers** - Static files, uploads, CGI, redirects

### State Machine

```
READING_REQUEST → PROCESSING → WRITING_RESPONSE → DRAINING → CLOSED
                      ↓
                  CGI_WRITING → CGI_READING
```

### Concurrency Model

- **Single-threaded** - No threading, pure event-driven
- **Non-blocking** - All waitable I/O goes through epoll
- **Edge-triggered** - EPOLLET mode with exhaustion loops
- **Fixed resources** - Pre-allocated buffers, bounded pools
- **No blocking** - Regular disk files use synchronous I/O (exempt from epoll)

## Security

- **Path traversal prevention** - `../` sequences blocked
- **Header injection protection** - CRLF, null bytes rejected
- **Request smuggling prevention** - Strict HTTP/1.0 compliance
- **Body size limits** - Configurable per route
- **Timeout enforcement** - Request, idle, CGI, drain timeouts
- **FD_CLOEXEC** - Atomic at creation + defense loop
- **Exception handling** - No crashes on OOM or exceptions

## Performance

- **Zero-copy parsing** - StringView for HTTP/TOML
- **Incremental processing** - Stream parsing, no buffering entire requests
- **Connection pooling** - Pre-allocated, no malloc in hot path
- **Edge-triggered epoll** - Minimal syscalls
- **Efficient routing** - Longest-prefix matching with early termination

## Compliance

- **C++98 Standard** - Strict compliance, no C++11/14/17 features
- **HTTP/1.0** - Always `Connection: close`, no keep-alive
- **No chunked encoding** - Content-Length mandatory for requests
- **Proper status codes** - 200, 201, 301, 302, 400, 403, 404, 405, 413, 431, 500, 503, 504, 507

## Known Limitations

- **HTTP/1.0 only** - No HTTP/1.1 features (keep-alive, chunked, pipelining)
- **No SSL/TLS** - Plain HTTP only
- **Single-threaded** - CPU-bound on single core
- **Linux-specific** - Uses `/proc/uptime`, epoll
