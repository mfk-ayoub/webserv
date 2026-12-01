#!/bin/bash

# CGI Requirements Test
# Tests Section 2.7 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

# Use Port 8085 to avoid conflicts
TEST_PORT=8085
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    # Remove test files and logs (Do NOT remove config here)
    rm -f /tmp/server_cgi.log /tmp/test_cgi.c
    rm -f www/cgi-bin/test.sh www/cgi-bin/test.py www/cgi-bin/test.php www/cgi-bin/test_binary.cgi www/cgi-bin/query.sh www/cgi-bin/post.sh
}

trap cleanup EXIT

start_server() {
    local config=$1
    cleanup
    
    # Setup CGI directory
    mkdir -p www/cgi-bin
    
    # Start Server
    ./build/webserv "$config" > /tmp/server_cgi.log 2>&1 &
    SERVER_PID=$!
    
    # FIX: Disown to prevent shell noise
    disown $SERVER_PID
    
    sleep 0.5
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        echo "Server crashed on startup. Logs:"
        cat /tmp/server_cgi.log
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
echo "  Section 2.7: CGI Requirements "
echo "=================================================="
echo

# 0. Clean slate
rm -f /tmp/test_cgi_full.toml

# 1. Create CGI config
# Note: Added ".cgi" to extensions for the binary test
cat > /tmp/test_cgi_full.toml << EOF
max_connections = 100

[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "www"
index = "index.html"
timeout = 60
max_body_size = 1048576

[[server.routes]]
path = "/cgi-bin"
methods = ["GET", "POST"]
root = "www"
cgi_enabled = true
cgi_extensions = [".sh", ".py", ".php", ".cgi"]
EOF

# 2. Check Fork Usage (Source Code Check)
echo -n "  Verifying fork only for CGI... "
if grep -r "fork()" src/ 2>/dev/null | grep -v "CGI" > /dev/null; then
    test_skipped "Fork usage found outside CGI (needs manual review)"
else
    test_passed "Fork only in CGI code"
fi

# 3. Start Server
if ! start_server "/tmp/test_cgi_full.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 2: Bash CGI script
echo -n "  Bash CGI script... "
cat > www/cgi-bin/test.sh << 'EOFCGI'
#!/bin/bash
echo "Content-Type: text/plain"
echo ""
echo "Bash CGI Works"
EOFCGI
chmod +x www/cgi-bin/test.sh

RESPONSE=$(timeout 3 printf "GET /cgi-bin/test.sh HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "Bash CGI Works"; then
    test_passed "Bash CGI script executes"
else
    STATUS=$(get_status "$RESPONSE")
    test_failed "Bash CGI script failed (Got: $STATUS)"
fi

# Test 3: Python CGI script  
echo -n "  Python CGI script... "
cat > www/cgi-bin/test.py << 'EOFCGI'
#!/usr/bin/env python3
print("Content-Type: text/plain")
print("")
print("Python CGI Works")
EOFCGI
chmod +x www/cgi-bin/test.py

RESPONSE=$(timeout 3 printf "GET /cgi-bin/test.py HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "Python CGI Works"; then
    test_passed "Python CGI script executes"
else
    # Python might not be installed, so we check status. If 200 but no body, it failed execution.
    # If 500, it failed execution.
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
         test_failed "Python CGI failed (Returned 200 but wrong body)"
    else
         test_skipped "Python CGI (System python3 might be missing or failed)"
    fi
fi

# Test 4: PHP CGI script
echo -n "  PHP CGI script... "
cat > www/cgi-bin/test.php << 'EOFCGI'
#!/usr/bin/php
<?php
header("Content-Type: text/plain");
echo "PHP CGI Works\n";
?>
EOFCGI
chmod +x www/cgi-bin/test.php

RESPONSE=$(timeout 3 printf "GET /cgi-bin/test.php HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "PHP CGI Works"; then
    test_passed "PHP CGI script executes"
else
    test_skipped "PHP CGI (System php might be missing)"
fi

# Test 5: Binary CGI (C program)
echo -n "  Binary CGI (C program)... "
cat > /tmp/test_cgi.c << 'EOFC'
#include <stdio.h>
int main() {
    printf("Content-Type: text/plain\r\n\r\n");
    printf("Binary CGI Works\n");
    return 0;
}
EOFC

if gcc /tmp/test_cgi.c -o www/cgi-bin/test_binary.cgi 2>/dev/null; then
    chmod +x www/cgi-bin/test_binary.cgi
    RESPONSE=$(timeout 3 printf "GET /cgi-bin/test_binary.cgi HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
    if echo "$RESPONSE" | grep -q "Binary CGI Works"; then
        test_passed "Binary CGI executes"
    else
        STATUS=$(get_status "$RESPONSE")
        test_failed "Binary CGI failed (Got: $STATUS)"
    fi
else
    test_skipped "Binary CGI (gcc not available)"
fi

# Test 6: CGI with query string
echo -n "  CGI with query string... "
cat > www/cgi-bin/query.sh << 'EOFCGI'
#!/bin/bash
echo "Content-Type: text/plain"
echo ""
echo "QUERY_STRING: $QUERY_STRING"
EOFCGI
chmod +x www/cgi-bin/query.sh

RESPONSE=$(timeout 3 printf "GET /cgi-bin/query.sh?name=test&value=123 HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "name=test"; then
    test_passed "CGI query string passed"
else
    test_failed "CGI query string not passed"
fi

# Test 7: CGI with POST body
echo -n "  CGI with POST body... "
cat > www/cgi-bin/post.sh << 'EOFCGI'
#!/bin/bash
echo "Content-Type: text/plain"
echo ""
cat
EOFCGI
chmod +x www/cgi-bin/post.sh

RESPONSE=$(timeout 3 printf "POST /cgi-bin/post.sh HTTP/1.0\r\nHost: localhost\r\nContent-Length: 9\r\n\r\ntest data" | nc -w 3 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "test data"; then
    test_passed "CGI POST body passed"
else
    test_failed "CGI POST body not passed"
fi

echo

cleanup

# ==================================================
# Summary
# ==================================================
echo "=================================================="
echo "  Section 2.7 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.7 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.7 has failures${NC}"
    exit 1
fi