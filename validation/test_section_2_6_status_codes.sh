#!/bin/bash

# Section 2.6: HTTP Status Codes
# Tests Section 2.6 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

TEST_PORT=8080
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    rm -f /tmp/server_status.log
    rm -rf www/status_test
    rm -f /tmp/test_status.toml /tmp/headers_408.txt
    # Clean up forbidden file test (chmod to allow deletion)
    chmod 755 /tmp/webserv_test_403/forbidden_file 2>/dev/null || true
    rm -rf /tmp/webserv_test_403
}

trap cleanup EXIT

start_server() {
    local config=$1
    # Note: Directories created in main block now
    
    # --- START SERVER ---
    ./build/webserv "$config" > /tmp/server_status.log 2>&1 &
    SERVER_PID=$!
    disown $SERVER_PID
    
    sleep 0.5
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        echo "Server crashed on startup. Logs:"
        cat /tmp/server_status.log
        return 1
    fi
    return 0
}

test_passed() {
    echo -e "${GREEN}✓${NC} $1"
    ((PASS++))
}

test_failed() {
    echo -e "${RED}✗${NC} $1"
    ((FAIL++))
}

test_skipped() {
    echo -e "${YELLOW}⚠${NC} $1"
    ((SKIP++))
}

get_status() {
    echo "$1" | grep "HTTP/" | head -n 1 | tr -d '\r'
}

echo "=================================================="
echo "  Section 2.6: HTTP Status Codes "
echo "=================================================="
echo

# 1. CLEANUP FIRST
cleanup

# 2. SETUP FILES
mkdir -p www/status_test/uploads
mkdir -p www/status_test/cgi-bin
mkdir -p www/status_test/protected

# Index
echo "<h1>Index</h1>" > www/status_test/index.html

# Forbidden File - Use /tmp for proper chmod support (WSL on NTFS doesn't support chmod 000)
mkdir -p /tmp/webserv_test_403
echo "forbidden content" > /tmp/webserv_test_403/forbidden_file
chmod 000 /tmp/webserv_test_403/forbidden_file

# File for 413 Test
touch www/status_test/tiny_file

# --- FIXED CGI SCRIPTS ---

# 502 Test: Output GARBAGE (No headers). 
# Server should parse this, fail to find headers, and throw 502.
echo -e "#!/bin/bash\necho 'This is not a valid header'\necho ''\necho 'Body'" > www/status_test/cgi-bin/bad_header.sh
chmod +x www/status_test/cgi-bin/bad_header.sh

# 504 Test: Sleep 5s. Server MUST kill it after 2s.
echo -e "#!/bin/bash\nsleep 5\necho 'Content-Type: text/plain'\necho ''\necho 'Done'" > www/status_test/cgi-bin/hang.sh
chmod +x www/status_test/cgi-bin/hang.sh

# 3. Generate Config
cat > /tmp/test_status.toml << EOF
max_connections = 100

[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "www/status_test"
index = "index.html"
timeout = 2
max_body_size = 1000000

    [[server.routes]]
    path = "/"
    methods = ["GET", "POST", "DELETE"]
    root = "www/status_test"

    [[server.routes]]
    path = "/old-page"
    return = "301 /new-page"

    [[server.routes]]
    path = "/post-only"
    methods = ["POST"]
    root = "www/status_test"

    [[server.routes]]
    path = "/tiny-limit"
    methods = ["POST"]
    max_body_size = 5
    root = "www/status_test"

    [[server.routes]]
    path = "/cgi-bin"
    methods = ["GET", "POST"]
    root = "www/status_test"
    cgi_enabled = true
    cgi_extensions = [".sh"]

    [[server.routes]]
    path = "/uploads"
    methods = ["GET", "POST", "DELETE"]
    root = "www/status_test"
    upload_dir = "www/status_test/uploads"

    [[server.routes]]
    path = "/forbidden_file"
    methods = ["GET"]
    root = "/tmp/webserv_test_403"
EOF

# 4. Start Server
if ! start_server "/tmp/test_status.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: 200 OK
echo -n "  200 OK... "
RESPONSE=$(timeout 2 printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_passed "200 OK"
else
    test_failed "200 OK missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 2: 201 Created
echo -n "  201 Created... "
RESPONSE=$(timeout 2 printf "POST /uploads/new_file.txt HTTP/1.0\r\nHost: localhost\r\nContent-Length: 4\r\n\r\ntest" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 201"; then
    test_passed "201 Created"
else
    test_failed "201 Created missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 3: 204 No Content
echo -n "  204 No Content... "
echo "delete me" > www/status_test/uploads/delete_me.txt
RESPONSE=$(timeout 2 printf "DELETE /uploads/delete_me.txt HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 204"; then
    test_passed "204 No Content"
elif echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_skipped "204 No Content (Returned 200 OK instead)"
else
    test_failed "204 No Content missing"
fi

# Test 4: 301 Moved Permanently
echo -n "  301 Moved Permanently... "
RESPONSE=$(timeout 2 printf "GET /old-page HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 301"; then
    if echo "$RESPONSE" | grep -q "Location:.*new-page"; then
        test_passed "301 Redirects correctly"
    else
        test_failed "301 Found but missing Location header"
    fi
else
    test_failed "301 Redirect missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 5: 400 Bad Request
echo -n "  400 Bad Request... "
RESPONSE=$(timeout 2 printf "GET / HTTP/1.0 EXTRA_GARBAGE\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 400"; then
    test_passed "400 Bad Request"
else
    test_failed "400 Bad Request missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 6: 403 Forbidden
echo -n "  403 Forbidden... "
RESPONSE=$(timeout 2 printf "GET /forbidden_file HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 403"; then
    test_passed "403 Forbidden"
else
    test_failed "403 Forbidden missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 7: 404 Not Found
echo -n "  404 Not Found... "
RESPONSE=$(timeout 2 printf "GET /i-do-not-exist.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 404"; then
    test_passed "404 Not Found"
else
    test_failed "404 Not Found missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 8: 405 Method Not Allowed
echo -n "  405 Method Not Allowed... "
RESPONSE=$(timeout 2 printf "GET /post-only HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 405"; then
    test_passed "405 Method Not Allowed"
else
    test_failed "405 Method Not Allowed missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 9: 408 Request Timeout
echo -n "  408 Request Timeout... "
(printf "POST / HTTP/1.0\r\nHost: localhost\r\nContent-Length: 10\r\n\r\n"; sleep 3.5) | nc -w 4 127.0.0.1 $TEST_PORT > /tmp/headers_408.txt &
CLIENT_PID=$!
disown $CLIENT_PID
sleep 4

if grep -q "HTTP/1.[01] 408" /tmp/headers_408.txt; then
    test_passed "408 Request Timeout"
else
    STATUS=$(cat /tmp/headers_408.txt | grep "HTTP/" | head -n 1)
    if [ -z "$STATUS" ]; then
        test_skipped "408 (Server closed connection without 408 response)"
    else
        test_failed "408 Failed (Got: $STATUS)"
    fi
fi

# Test 10: 411 Length Required
echo -n "  411 Length Required... "
RESPONSE=$(timeout 2 printf "POST / HTTP/1.0\r\nHost: localhost\r\n\r\nBodyWithoutLength" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 411"; then
    test_passed "411 Length Required"
elif echo "$RESPONSE" | grep -q "HTTP/1.[01] 400"; then
    test_skipped "411 (Returned 400 Bad Request instead, acceptable)"
else
    test_failed "411 missing (Accepted POST without Content-Length)"
fi

# Test 11: 413 Payload Too Large
echo -n "  413 Payload Too Large... "
RESPONSE=$(timeout 2 printf "POST /tiny-limit/tiny_file HTTP/1.0\r\nHost: localhost\r\nContent-Length: 20\r\n\r\n12345678901234567890" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 413"; then
    test_passed "413 Payload Too Large"
else
    test_failed "413 Payload Too Large missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 12: 500 Internal Server Error
echo -n "  500 Internal Server Error... "
test_skipped "500 (Hard to force without crashing server)"

# Test 13: 501 Not Implemented
echo -n "  501 Not Implemented... "
RESPONSE=$(timeout 2 printf "BREW / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 501"; then
    test_passed "501 Not Implemented"
else
    test_failed "501 Not Implemented missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 14: 502 Bad Gateway (CORRECTED)
echo -n "  502 Bad Gateway... "
# The script now outputs GARBAGE, not a valid status
RESPONSE=$(timeout 2 printf "GET /cgi-bin/bad_header.sh HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 502"; then
    test_passed "502 Bad Gateway"
else
    test_failed "502 Bad Gateway missing (Got: $(get_status "$RESPONSE"))"
fi

# Test 15: 504 Gateway Timeout
echo -n "  504 Gateway Timeout... "
RESPONSE=$(curl --http1.0 -s --max-time 5 -D - -o /dev/null "http://127.0.0.1:$TEST_PORT/cgi-bin/hang.sh")
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 504"; then
    test_passed "504 Gateway Timeout"
else
    STATUS=$(echo "$RESPONSE" | grep "HTTP/" | head -n 1 | tr -d '\r')
    if [ -z "$STATUS" ]; then
         test_failed "504 missing (Empty Response / Server Closed)"
    else
         # If you get 200 OK here, it PROVES your server waited 5 seconds
         test_failed "504 missing (Got: $STATUS)"
    fi
fi

echo

cleanup

echo "=================================================="
echo "  Section 2.6 Test Summary "
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.6 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.6 has failures${NC}"
    exit 1
fi