# CGI Example Scripts

This directory contains CGI scripts demonstrating different languages and features.

## Available Scripts

| Script | Language | Purpose |
|--------|----------|---------|
| `cookie_demo.py` | Python | Cookie handling (HTTP_COOKIE, Set-Cookie) |
| `form_handler.py` | Python | Form processing (URL-encoded and multipart) |
| `cookie.sh` | Bash | Simple cookie demo |
| `echo.sh` | Bash | Echo POST body back |
| `env.sh` | Bash | Display CGI environment variables |
| `hello.cgi` | C | Compiled C CGI with query string parsing |
| `hello.c` | C (source) | Source code for hello.cgi |

## Testing

```bash
# Cookie demo (Python)
curl http://localhost:8080/cgi-bin/cookie_demo.py
curl -b "user=alice; session=xyz" http://localhost:8080/cgi-bin/cookie_demo.py

# Form handling (Python)
curl -X POST -d "name=Alice&email=alice@test.com" http://localhost:8080/cgi-bin/form_handler.py
curl -X POST -F "name=Bob" -F "file=@test.txt" http://localhost:8080/cgi-bin/form_handler.py

# Cookie demo (Bash)
curl http://localhost:8080/cgi-bin/cookie.sh
curl -b "user=test" http://localhost:8080/cgi-bin/cookie.sh

# POST echo (Bash)
curl -X POST -d "Hello World" http://localhost:8080/cgi-bin/echo.sh

# Environment dump (Bash)
curl http://localhost:8080/cgi-bin/env.sh
curl -X POST -d "body data" http://localhost:8080/cgi-bin/env.sh

# C CGI
curl http://localhost:8080/cgi-bin/hello.cgi
curl "http://localhost:8080/cgi-bin/hello.cgi?name=World"
```

## CGI Environment Variables

The server provides these standard CGI/1.1 environment variables:

| Variable | Description |
|----------|-------------|
| `REQUEST_METHOD` | HTTP method (GET, POST, etc.) |
| `QUERY_STRING` | URL query string (after ?) |
| `CONTENT_TYPE` | Body content type |
| `CONTENT_LENGTH` | Body length in bytes |
| `SCRIPT_NAME` | Script path |
| `PATH_INFO` | Extra path after script |
| `SERVER_NAME` | Host header value |
| `SERVER_PORT` | Server listening port |
| `SERVER_PROTOCOL` | Protocol version (HTTP/1.0) |
| `REMOTE_ADDR` | Client IP address |
| `HTTP_*` | HTTP headers (e.g., HTTP_COOKIE, HTTP_USER_AGENT) |

## Creating New CGI Scripts

### Bash
```bash
#!/bin/bash
echo "Content-Type: text/html"
echo ""
echo "<h1>Hello from Bash</h1>"
```

### Python
```python
#!/usr/bin/env python3
print("Content-Type: text/html")
print()
print("<h1>Hello from Python</h1>")
```

### C (compile with: `cc -o script.cgi script.c`)
```c
#include <stdio.h>
int main() {
    printf("Content-Type: text/html\r\n\r\n");
    printf("<h1>Hello from C</h1>\n");
    return 0;
}
```

## Requirements

- Python 3 (for .py scripts)
- Bash (for .sh scripts)
- GCC/Clang (for compiling .c scripts)
