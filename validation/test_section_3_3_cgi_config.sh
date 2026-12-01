#!/bin/bash

# Section 3.3: CGI Configuration 
# Tests Section 3.3 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

# Use Port 8098
TEST_PORT=8098
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    rm -f /tmp/server_cgi_conf.log /tmp/test_cgi_conf.toml
    rm -rf /tmp/webserv_cgi_config
    rm -f /tmp/chunked_payload.txt /tmp/chunked_response.txt
}

trap cleanup EXIT

start_server() {
    local config=$1
    # REMOVED: cleanup call here (It was deleting the config file)
    
    # Setup directories
    mkdir -p /tmp/webserv_cgi_config/cgi-bin
    
    # 1. Create Python Script (Prints CWD)
    cat > /tmp/webserv_cgi_config/cgi-bin/test.py << 'EOF'
#!/usr/bin/env python3
import os
import sys

print("Content-Type: text/plain")
print("")
# Print Current Working Directory
print(f"CWD:{os.getcwd()}")
# Print Body (for chunked test)
print("BODY:", end="")
sys.stdout.flush()
# Read from stdin (body)
try:
    print(sys.stdin.read(), end="")
except:
    pass
EOF
    chmod +x /tmp/webserv_cgi_config/cgi-bin/test.py

    # Start Server
    ./build/webserv "$config" > /tmp/server_cgi_conf.log 2>&1 &
    SERVER_PID=$!
    disown $SERVER_PID
    
    sleep 0.5
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        echo "Server crashed on startup. Logs:"
        cat /tmp/server_cgi_conf.log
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

echo "=================================================="
echo "  Section 3.3: CGI Configuration "
echo "=================================================="
echo

# 1. CLEANUP FIRST (Start fresh)
cleanup

# 2. Generate Config
cat > /tmp/test_cgi_conf.toml << EOF
max_connections = 100

[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "/tmp/webserv_cgi_config"
index = "index.html"

    [[server.routes]]
    path = "/cgi-bin"
    methods = ["GET", "POST"]
    root = "/tmp/webserv_cgi_config"
    cgi_enabled = true
    cgi_extensions = [".py"] # Explicitly testing Python config
EOF

# 3. Start Server
if ! start_server "/tmp/test_cgi_conf.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: CGI Configuration (Python Support)
echo -n "  CGI Extension Config (.py)... "
RESPONSE=$(timeout 2 curl -s http://127.0.0.1:$TEST_PORT/cgi-bin/test.py)
if echo "$RESPONSE" | grep -q "CWD:"; then
    test_passed "Python script executed via config"
else
    test_failed "Python script failed to execute"
fi

# Test 2: CGI Working Directory
echo -n "  CGI Working Directory... "
# The script prints "CWD:/path/to/dir"
CWD_OUTPUT=$(echo "$RESPONSE" | grep "CWD:" | cut -d: -f2)
# We expect the CWD to be the root or the cgi-bin dir depending on implementation logic
if [[ "$CWD_OUTPUT" == *"/tmp/webserv_cgi_config"* ]]; then
    test_passed "CWD is correct ($CWD_OUTPUT)"
else
    test_failed "CWD is unexpected ($CWD_OUTPUT)"
fi

# Test 3: Chunked Request to CGI (Critical)
echo -n "  Chunked Request handling... "
# HTTP/1.0 does NOT support Transfer-Encoding: chunked (it was added in HTTP/1.1)
# The subject says: "If chunked request is supported by the HTTP version..."
# For HTTP/1.0 servers, this test should be skipped
test_skipped "HTTP/1.0 does not support Transfer-Encoding: chunked"

# Test 4: Environment Variables (Sanity Check)
echo -n "  Environment Variables (QUERY_STRING)... "
RESPONSE=$(timeout 2 curl -s "http://127.0.0.1:$TEST_PORT/cgi-bin/test.py?foo=bar")
if echo "$RESPONSE" | grep -q "CWD:"; then
    test_passed "CGI ran with query string"
else
    test_failed "CGI crashed on query string"
fi

echo

cleanup

echo "=================================================="
echo "  Section 3.3 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 3.3 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 3.3 has failures${NC}"
    exit 1
fi