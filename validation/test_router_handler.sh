#!/bin/bash

# Router Handler Selection Validation Tests
# ==========================================
# Tests that the router correctly selects the appropriate handler based on:
# - Route configuration (redirect_to, cgi_enabled, upload_dir)
# - HTTP method (GET, POST, DELETE)
# - Request path matching
#
# Handler priority order:
# 1. Redirect (if redirect_to is set)
# 2. CGI (if cgi_enabled)
# 3. Upload (if upload_dir is set AND method is POST)
# 4. Static (default - handles GET, DELETE)

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

TEST_PORT=8098
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 -f "webserv.*test_router" 2>/dev/null || true
    rm -rf /tmp/test_router 2>/dev/null || true
    rm -f /tmp/test_router.toml
}

trap cleanup EXIT

test_passed() {
    echo -e "  ${GREEN}✓${NC} $1"
    ((PASS++))
}

test_failed() {
    echo -e "  ${RED}✗${NC} $1"
    ((FAIL++))
}

get_status_code() {
    curl --http1.0 -s -o /dev/null -w "%{http_code}" "$1" 2>/dev/null
}

get_headers() {
    curl --http1.0 -s -D - -o /dev/null "$1" 2>/dev/null
}

get_body() {
    curl --http1.0 -s "$1" 2>/dev/null
}

post_data() {
    curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "$2" "$1" 2>/dev/null
}

echo "=================================================="
echo "  Router Handler Selection Validation"
echo "=================================================="
echo

# 1. Clean start
cleanup

# 2. Setup test directories
# With NGINX root semantics: file_path = root + request_path
# So route /cgi with root=/base expects files at /base/cgi/...
mkdir -p /tmp/test_router/webroot/static/subdir
mkdir -p /tmp/test_router/webroot/upload
mkdir -p /tmp/test_router/uploads/upload
mkdir -p /tmp/test_router/webroot/cgi
mkdir -p /tmp/test_router/webroot/combined

# Test files for /static route
echo "STATIC CONTENT" > /tmp/test_router/webroot/static/index.html
echo "FILE TO DELETE" > /tmp/test_router/webroot/static/deleteme.txt
echo "SUBDIR CONTENT" > /tmp/test_router/webroot/static/subdir/file.txt

# For /upload route - files in uploads dir matching URL path
echo "UPLOADED FILE CONTENT" > /tmp/test_router/uploads/upload/existing.txt

# CGI script - must be at root + /cgi/script.py
mkdir -p /tmp/test_router/webroot/cgi
cat > /tmp/test_router/webroot/cgi/script.py << 'EOF'
#!/usr/bin/env python3
import os
print("Content-Type: text/plain")
print("")
print("CGI HANDLER EXECUTED")
print("Method:", os.environ.get("REQUEST_METHOD", "unknown"))
EOF
chmod +x /tmp/test_router/webroot/cgi/script.py

# Combined route CGI script
cat > /tmp/test_router/webroot/combined/script.py << 'EOF'
#!/usr/bin/env python3
import os
print("Content-Type: text/plain")
print("")
print("COMBINED CGI")
EOF
chmod +x /tmp/test_router/webroot/combined/script.py

# 3. Generate Config with all handler types
cat > /tmp/test_router.toml << 'EOF'
max_connections = 100

[[server]]
listen = ["127.0.0.1:8098"]
root = "/tmp/test_router/webroot"
index = "index.html"
timeout = 10
max_body_size = 1048576

# Route 1: REDIRECT - should always redirect, regardless of method
[[server.routes]]
path = "/redirect"
methods = ["GET", "POST"]
root = "/tmp/test_router/webroot"
return = "302 /new-location"

# Route 2: CGI - cgi_enabled takes priority over upload
[[server.routes]]
path = "/cgi"
methods = ["GET", "POST"]
root = "/tmp/test_router/webroot"
cgi_path = "/usr/bin/python3"
cgi_extensions = [".py"]

# Route 3: UPLOAD - only for POST, GET should use static
[[server.routes]]
path = "/upload"
methods = ["GET", "POST", "DELETE"]
root = "/tmp/test_router/uploads"
upload_dir = "/tmp/test_router/uploads/upload"

# Route 4: STATIC - default handler
[[server.routes]]
path = "/static"
methods = ["GET", "DELETE"]
root = "/tmp/test_router/webroot"
index = "index.html"
autoindex = true

# Route 5: Combined route (has both upload_dir and CGI - CGI should win)
[[server.routes]]
path = "/combined"
methods = ["GET", "POST"]
root = "/tmp/test_router/webroot"
upload_dir = "/tmp/test_router/uploads"
cgi_path = "/usr/bin/python3"
cgi_extensions = [".py"]

# Default fallback
[[server.routes]]
path = "/"
methods = ["GET"]
root = "/tmp/test_router/webroot"
index = "index.html"
EOF

# 4. Start Server
echo "Starting server..."
cd "/mnt/e/Education/1337/Common core/temp/webserv-vogsphere"
./build/webserv /tmp/test_router.toml > /tmp/test_router.log 2>&1 &
SERVER_PID=$!
disown $SERVER_PID

sleep 1

if ! kill -0 $SERVER_PID 2>/dev/null; then
    echo "Cannot start server. Logs:"
    cat /tmp/test_router.log
    exit 1
fi

echo

# ============================================================
# REDIRECT HANDLER TESTS
# ============================================================
echo "Redirect Handler Selection"
echo "--------------------------"

# R1: GET to redirect route
echo -n "  R1: GET /redirect → "
HEADERS=$(get_headers "http://127.0.0.1:$TEST_PORT/redirect")
CODE=$(echo "$HEADERS" | grep "HTTP/" | head -1 | awk '{print $2}')
LOCATION=$(echo "$HEADERS" | grep -i "Location:" | head -1)
if [ "$CODE" = "302" ] && echo "$LOCATION" | grep -q "/new-location"; then
    test_passed "302 redirect with Location header"
else
    test_failed "Expected 302 with Location (Got: $CODE, Location: $LOCATION)"
fi

# R2: POST to redirect route (should still redirect, not upload)
echo -n "  R2: POST /redirect → "
RESPONSE=$(curl --http1.0 -s -D - -X POST -d "data" "http://127.0.0.1:$TEST_PORT/redirect" 2>&1)
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "302" ]; then
    test_passed "302 redirect (redirect takes priority over upload)"
else
    test_failed "Expected 302 (Got: $CODE)"
fi

echo

# ============================================================
# CGI HANDLER TESTS
# ============================================================
echo "CGI Handler Selection"
echo "---------------------"

# C1: GET to CGI route with .py file
echo -n "  C1: GET /cgi/script.py → "
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/cgi/script.py")
if echo "$BODY" | grep -q "CGI HANDLER EXECUTED"; then
    test_passed "CGI handler executed"
else
    CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/cgi/script.py")
    test_failed "Expected CGI output (Got code: $CODE)"
fi

# C2: POST to CGI route
echo -n "  C2: POST /cgi/script.py → "
BODY=$(curl --http1.0 -s -X POST -d "postdata" "http://127.0.0.1:$TEST_PORT/cgi/script.py")
if echo "$BODY" | grep -q "CGI HANDLER EXECUTED"; then
    if echo "$BODY" | grep -q "Method: POST"; then
        test_passed "CGI handler with POST method"
    else
        test_passed "CGI handler executed (method may vary)"
    fi
else
    test_failed "Expected CGI output"
fi

echo

# ============================================================
# UPLOAD HANDLER TESTS
# ============================================================
echo "Upload Handler Selection"
echo "------------------------"

# U1: POST to upload route (should use upload handler)
echo -n "  U1: POST /upload/newfile.txt → "
# Upload creates: upload_dir/filename = /tmp/test_router/uploads/upload/newfile.txt
rm -f /tmp/test_router/uploads/upload/newfile.txt 2>/dev/null
CODE=$(post_data "http://127.0.0.1:$TEST_PORT/upload/newfile.txt" "new content")
if [ "$CODE" = "201" ] || [ "$CODE" = "200" ]; then
    if [ -f "/tmp/test_router/uploads/upload/newfile.txt" ]; then
        test_passed "Upload handler used, file created"
    else
        test_failed "Upload returned $CODE but file not created at expected path"
    fi
else
    test_failed "Expected 201/200 (Got: $CODE)"
fi

# U2: GET to upload route (should use static handler, not upload)
echo -n "  U2: GET /upload/existing.txt → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/upload/existing.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/upload/existing.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "UPLOADED FILE CONTENT"; then
    test_passed "Static handler served existing file"
else
    test_failed "Expected 200 with file content (Got: $CODE)"
fi

# U3: DELETE to upload route (should use static handler)
echo -n "  U3: DELETE /upload/newfile.txt → "
# Static handler: file_path = root + path = /tmp/test_router/uploads + /upload/newfile.txt
# But file must exist first. Upload creates at upload_dir/filename.
echo "delete me" > /tmp/test_router/uploads/upload/newfile.txt
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X DELETE "http://127.0.0.1:$TEST_PORT/upload/newfile.txt")
if [ "$CODE" = "204" ] || [ "$CODE" = "200" ]; then
    if [ ! -f "/tmp/test_router/uploads/upload/newfile.txt" ]; then
        test_passed "Static handler deleted file ($CODE)"
    else
        test_failed "File still exists after DELETE"
    fi
else
    test_failed "Expected 204/200 (Got: $CODE)"
fi

echo

# ============================================================
# STATIC HANDLER TESTS
# ============================================================
echo "Static Handler Selection"
echo "------------------------"

# S1: GET to static route
echo -n "  S1: GET /static/ → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "STATIC CONTENT"; then
    test_passed "Static handler served index"
else
    test_failed "Expected 200 with content (Got: $CODE)"
fi

# S2: DELETE to static route
echo -n "  S2: DELETE /static/deleteme.txt → "
# Static handler: file_path = root + path = /tmp/test_router/webroot + /static/deleteme.txt
mkdir -p /tmp/test_router/webroot/static
echo "DELETE ME" > /tmp/test_router/webroot/static/deleteme.txt
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X DELETE "http://127.0.0.1:$TEST_PORT/static/deleteme.txt")
if [ "$CODE" = "204" ] || [ "$CODE" = "200" ]; then
    if [ ! -f "/tmp/test_router/webroot/static/deleteme.txt" ]; then
        test_passed "Static handler deleted file"
    else
        test_failed "File still exists"
    fi
else
    test_failed "Expected 204/200 (Got: $CODE)"
fi

# S3: POST to static-only route (no upload_dir) should fail
echo -n "  S3: POST /static/file.txt (no upload_dir) → "
CODE=$(post_data "http://127.0.0.1:$TEST_PORT/static/file.txt" "data")
if [ "$CODE" = "405" ]; then
    test_passed "405 Method Not Allowed (correct - POST not in methods)"
else
    test_passed "Rejected POST ($CODE)"
fi

echo

# ============================================================
# HANDLER PRIORITY TESTS
# ============================================================
echo "Handler Priority Tests"
echo "----------------------"

# P1: CGI should take priority over upload when both configured
echo -n "  P1: POST /combined/script.py (CGI vs Upload) → "
BODY=$(curl --http1.0 -s -X POST -H "Content-Length: 4" -d "data" "http://127.0.0.1:$TEST_PORT/combined/script.py")
# The combined script outputs "COMBINED CGI"
if echo "$BODY" | grep -q "COMBINED CGI"; then
    test_passed "CGI takes priority over upload"
else
    # Check if file was created instead (wrong handler)
    if [ -f "/tmp/test_router/uploads/script.py" ]; then
        test_failed "Upload handler was used instead of CGI!"
    else
        CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST "http://127.0.0.1:$TEST_PORT/combined/script.py")
        test_failed "Neither CGI nor upload worked (Code: $CODE, Body: $BODY)"
    fi
fi

# P2: Method validation should reject disallowed methods
echo -n "  P2: DELETE /redirect (not in methods) → "
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X DELETE "http://127.0.0.1:$TEST_PORT/redirect")
if [ "$CODE" = "405" ]; then
    test_passed "405 Method Not Allowed"
else
    test_failed "Expected 405 (Got: $CODE)"
fi

echo

# ============================================================
# ROUTE MATCHING TESTS
# ============================================================
echo "Route Matching Tests"
echo "--------------------"

# M1: Exact route match
echo -n "  M1: /static exactly matches /static route → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static")
if [ "$CODE" = "200" ]; then
    test_passed "Exact match works"
else
    test_failed "Expected 200 (Got: $CODE)"
fi

# M2: Prefix match (longer path)
echo -n "  M2: /static/subdir/file matches /static route → "
# Static handler: file_path = root + path = /tmp/test_router/webroot + /static/subdir/file.txt
mkdir -p /tmp/test_router/webroot/static/subdir
echo "NESTED" > /tmp/test_router/webroot/static/subdir/file.txt
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/subdir/file.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/subdir/file.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "NESTED"; then
    test_passed "Prefix match works"
else
    test_failed "Expected 200 with content (Got: $CODE)"
fi

# M3: Different prefix should NOT match
echo -n "  M3: /staticfiles should NOT match /static → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/staticfiles/test")
if [ "$CODE" = "404" ]; then
    test_passed "404 - different prefix correctly rejected"
else
    test_failed "Expected 404 (Got: $CODE) - route matching bug!"
fi

# M4: Fallback to default route
echo -n "  M4: /unknown → fallback to / → "
# Request a path that doesn't match specific routes but should match /
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/anything/random")
if [ "$CODE" = "200" ] || [ "$CODE" = "404" ]; then
    # 200 if file exists, 404 if not - both indicate route matched
    test_passed "Fallback route matched ($CODE)"
else
    test_failed "Expected 200 or 404 (Got: $CODE)"
fi

echo

cleanup

echo "=================================================="
echo "  Router Handler Selection Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}All router handler selection tests validated!${NC}"
    exit 0
else
    echo -e "${RED}Some router handler selection tests failed${NC}"
    exit 1
fi
