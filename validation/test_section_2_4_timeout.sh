#!/bin/bash

# Request Timeout Tests
# Tests Section 2.4 of subject_v23_validation_checklist.md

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
    rm -f www/cgi-bin/hang_*.sh 2>/dev/null || true
    rm -f /tmp/server_timeout.log /tmp/slow_response.txt /tmp/read_timeout.txt /tmp/slowloris.txt
}

trap cleanup EXIT

start_server() {
    local config=$1
    cleanup
    # Create web root
    mkdir -p www
    
    ./build/webserv "$config" > /tmp/server_timeout.log 2>&1 &
    SERVER_PID=$!
    disown $SERVER_PID
    sleep 0.5
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        return 1
    fi
    return 0
}

# Helper: Checks if any connection is actually established on the port
check_connection_exists() {
    if command -v ss &> /dev/null; then
        ss -tan | grep ":$TEST_PORT " | grep -q "ESTAB"
    else
        netstat -tan | grep ":$TEST_PORT " | grep -q "ESTABLISHED"
    fi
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
echo "  Section 2.4: Request Timeout Tests"
echo "=================================================="
echo

# Create timeout config (2 second timeout)
cat > /tmp/test_timeout.toml << 'EOF'
max_connections = 100

[[server]]
listen = ["127.0.0.1:8080"]
root = "www"
index = "index.html"
timeout = 2
max_body_size = 1048576

[[server.routes]]
path = "/"
methods = ["GET", "POST"]
root = "www"

[[server.routes]]
path = "/cgi-bin"
methods = ["GET", "POST"]
root = "www"
cgi_enabled = true
cgi_extensions = [".sh"]
EOF

if ! start_server "/tmp/test_timeout.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: Normal request completes
echo -n "  Testing normal request (no timeout)... "
RESPONSE=$(timeout 1 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 1 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_passed "Normal request completes"
else
    test_failed "Normal request failed"
fi

# Test 2: Slow client (partial headers)
echo -n "  Testing slow client timeout... "
# Client sleeps for 4s. Server timeout is 2s.
(printf "GET / HTTP/1.0\r\n"; sleep 4; printf "Host: localhost\r\n\r\n") | nc 127.0.0.1 $TEST_PORT > /tmp/slow_response.txt 2>&1 &
CLIENT_PID=$!
disown $CLIENT_PID

# Wait 3s. Server SHOULD have closed connection by now.
sleep 3

if ! check_connection_exists; then
    test_passed "Slow client connection closed by server"
else
    test_failed "Slow client connection stayed open (Timeout failed)"
fi
kill -9 $CLIENT_PID 2>/dev/null || true

# Test 3: No data after connection (read timeout)
echo -n "  Testing read timeout... "
# Keep connection open but send nothing
(sleep 5 | nc 127.0.0.1 $TEST_PORT > /tmp/read_timeout.txt 2>&1) &
CLIENT_PID=$!
disown $CLIENT_PID

sleep 3

if ! check_connection_exists; then
    test_passed "Read timeout works (connection closed)"
else
    test_failed "Read timeout failed (Idle connection kept open)"
fi
kill -9 $CLIENT_PID 2>/dev/null || true

# Test 4: Create CGI script that hangs
mkdir -p www/cgi-bin
cat > www/cgi-bin/hang_test.sh << 'EOFCGI'
#!/bin/bash
sleep 10
echo "Content-Type: text/plain"
echo ""
echo "Should not see this"
EOFCGI
chmod +x www/cgi-bin/hang_test.sh

echo -n "  Testing CGI timeout... "
START_TIME=$(date +%s)
# Server should kill this after 2s
RESPONSE=$(timeout 5 printf "GET /cgi-bin/hang_test.sh HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 5 127.0.0.1 $TEST_PORT 2>/dev/null || true)
END_TIME=$(date +%s)
DURATION=$((END_TIME - START_TIME))

if [ $DURATION -lt 2 ]; then
    test_failed "CGI finished too fast ($DURATION s). Likely error (404/500) or crash."
    echo "    -> Response: $(echo "$RESPONSE" | grep "HTTP/")"
elif [ $DURATION -ge 5 ]; then
    test_failed "CGI took too long ($DURATION s). Server waited for script (Timeout failed)."
else
    # Duration is between 2 and 5 seconds
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] [45][0-9][0-9]"; then
        test_passed "CGI timeout works (Killed after $DURATION s with error page)"
    else
        test_passed "CGI timeout works (Killed after $DURATION s)"
    fi
fi

# Test 5: Slowloris attack (byte-by-byte headers)
echo -n "  Testing Slowloris defense... "
{
    for char in G E T " " / " " H T T P / 1 . 0 "\r" "\n"; do
        printf "%s" "$char"
        sleep 0.3
    done
    printf "Host: localhost\r\n\r\n"
} | nc 127.0.0.1 $TEST_PORT > /tmp/slowloris.txt 2>&1 &
CLIENT_PID=$!
disown $CLIENT_PID

sleep 3

if ! check_connection_exists; then
    test_passed "Slowloris defense works (connection closed)"
else
    test_failed "Slowloris defense failed (Connection kept open)"
fi
kill -9 $CLIENT_PID 2>/dev/null || true

# Test 6: Server remains operational after timeouts
echo -n "  Testing server stability after timeouts... "
sleep 0.5
RESPONSE=$(timeout 1 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 1 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_passed "Server operational after timeouts"
else
    test_failed "Server not responding after timeouts"
fi

echo

# ==================================================
# Issue tracking
# ==================================================
if [ $FAIL -gt 0 ]; then
    echo "CRITICAL: $FAIL test(s) failed in Section 2.4" >> note/discussion/validation_issues.txt
    echo "  - Check timeout handling implementation" >> note/discussion/validation_issues.txt
    echo "  - Date: $(date)" >> note/discussion/validation_issues.txt
    echo "" >> note/discussion/validation_issues.txt
fi

cleanup

# ==================================================
# Summary
# ==================================================
echo "=================================================="
echo "  Section 2.4 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.4 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.4 has failures${NC}"
    exit 1
fi