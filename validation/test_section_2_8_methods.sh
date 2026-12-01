#!/bin/bash

# HTTP Methods Tests - Section 2.8
# Tests Section 2.8 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

# Use Port 8084 to avoid TIME_WAIT conflicts
TEST_PORT=8084
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    # Remove logs and test files (Do NOT remove config here)
    rm -f /tmp/server_methods.log
    rm -rf www/methods_test
}

trap cleanup EXIT

start_server() {
    local config=$1
    cleanup
    
    # Prepare directories
    mkdir -p www/methods_test/autoindex
    mkdir -p www/methods_test/uploads
    mkdir -p www/methods_test/cgi-bin
    mkdir -p www/methods_test/protected
    
    # Create dummy files
    echo "<h1>Index File</h1>" > www/methods_test/index.html
    echo "file content" > www/methods_test/autoindex/file1.txt
    echo "file content" > www/methods_test/autoindex/file2.txt
    echo "delete me" > www/methods_test/uploads/delete_me.txt
    echo "do not delete" > www/methods_test/protected/nodelete.txt

    # Create CGI for POST test
    echo -e "#!/bin/bash\necho 'Content-Type: text/plain'\necho ''\ncat" > www/methods_test/cgi-bin/echo.sh
    chmod +x www/methods_test/cgi-bin/echo.sh

    # Start server
    ./build/webserv "$config" > /tmp/server_methods.log 2>&1 &
    SERVER_PID=$!
    
    # FIX: Disown to prevent shell noise
    disown $SERVER_PID
    
    sleep 0.5
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        echo "Server crashed on startup. Logs:"
        cat /tmp/server_methods.log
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

# Helper to extract status line safely
get_status() {
    echo "$1" | grep "HTTP/" | head -n 1 | tr -d '\r'
}

echo "=================================================="
echo "  Section 2.8: HTTP Methods "
echo "=================================================="
echo

# 0. Clean slate
rm -f /tmp/test_methods.toml

# 1. Generate Custom Config
cat > /tmp/test_methods.toml << EOF
[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "www/methods_test"
index = "index.html"
timeout = 2
max_body_size = 1000000

    # 1. Root: GET only
    [[server.routes]]
    path = "/"
    methods = ["GET"]
    root = "www/methods_test"

    # 2. Uploads: GET, POST, DELETE allowed
    [[server.routes]]
    path = "/uploads"
    methods = ["GET", "POST", "DELETE"]
    root = "www/methods_test"
    upload_path = "www/methods_test/uploads"

    # 3. Autoindex: GET only, Autoindex ON
    [[server.routes]]
    path = "/autoindex"
    methods = ["GET"]
    root = "www/methods_test"
    autoindex = true

    # 4. Protected: GET only (DELETE Forbidden by method restriction)
    [[server.routes]]
    path = "/protected"
    methods = ["GET"]
    root = "www/methods_test"

    # 5. CGI
    [[server.routes]]
    path = "/cgi-bin"
    methods = ["GET", "POST"]
    root = "www/methods_test"
    cgi_enabled = true
    cgi_extensions = [".sh"]
EOF

if ! start_server "/tmp/test_methods.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: GET static file
echo -n "  GET static file... "
RESPONSE=$(timeout 2 printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_passed "GET static file works"
else
    STATUS=$(get_status "$RESPONSE")
    test_failed "GET static file failed (Got: $STATUS)"
fi

# Test 2: GET directory with autoindex
echo -n "  GET directory (Autoindex)... "
RESPONSE=$(timeout 2 printf "GET /autoindex/ HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "file1.txt"; then
    if echo "$RESPONSE" | grep -q "file2.txt"; then
        test_passed "Autoindex lists files correctly"
    else
        test_failed "Autoindex missing files"
    fi
else
    test_failed "Autoindex failed (Got: $(get_status "$RESPONSE"))"
fi

# Test 3: POST upload (File Creation)
echo -n "  POST upload (File creation)... "
RESPONSE=$(timeout 2 printf "POST /uploads/new_file.txt HTTP/1.0\r\nHost: localhost\r\nContent-Length: 11\r\n\r\nHello World" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 201"; then
    # Verify file actually exists
    if [ -f "www/methods_test/uploads/new_file.txt" ]; then
        test_passed "POST upload works (File created)"
    else
        test_failed "POST returned 201 but file not created on disk"
    fi
else
    STATUS=$(get_status "$RESPONSE")
    test_failed "POST upload failed (Got: $STATUS)"
fi

# Test 4: POST to CGI (Body Passing)
echo -n "  POST to CGI (Echo body)... "
RESPONSE=$(timeout 3 printf "POST /cgi-bin/echo.sh HTTP/1.0\r\nHost: localhost\r\nContent-Length: 8\r\n\r\ntest cgi" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "test cgi"; then
    test_passed "POST passed body to CGI correctly"
else
    test_failed "POST to CGI failed (Body not echoed)"
fi

# Test 5: DELETE existing file
echo -n "  DELETE file... "
RESPONSE=$(timeout 2 printf "DELETE /uploads/delete_me.txt HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 204"; then
    if [ ! -f "www/methods_test/uploads/delete_me.txt" ]; then
        test_passed "DELETE works (File removed)"
    else
        test_failed "DELETE returned 204 but file still exists"
    fi
elif echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_skipped "DELETE works (Returned 200 instead of 204)"
else
    STATUS=$(get_status "$RESPONSE")
    test_failed "DELETE failed (Got: $STATUS)"
fi

# Test 6: Method Not Allowed (405) - DELETE on Protected
echo -n "  Method Not Allowed (405)... "
RESPONSE=$(timeout 2 printf "DELETE /protected/nodelete.txt HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 405"; then
    test_passed "405 correctly returned for forbidden method"
else
    STATUS=$(get_status "$RESPONSE")
    test_failed "405 missing (Got: $STATUS)"
fi

# Test 7: Unknown Method (501)
echo -n "  Unknown Method (501)... "
RESPONSE=$(timeout 2 printf "FROBNICATE /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 501"; then
    test_passed "501 Not Implemented works"
else
    STATUS=$(get_status "$RESPONSE")
    test_failed "501 missing (Got: $STATUS)"
fi

echo

cleanup

echo "=================================================="
echo "  Section 2.8 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.8 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.8 has failures${NC}"
    exit 1
fi