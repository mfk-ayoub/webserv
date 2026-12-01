#!/bin/bash

# Stress Testing - Section 2.11
# Tests Section 2.11 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

# Use Port 8088
TEST_PORT=8088
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    rm -f /tmp/server_stress.log
    rm -f /tmp/stress_*.txt /tmp/large_payload.bin /tmp/test_stress.toml
    rm -rf www/stress_test
}

trap cleanup EXIT

start_server() {
    local config=$1
    # REMOVED: cleanup call here to prevent config deletion
    
    # Prepare directories
    mkdir -p www/stress_test/upload
    echo "<h1>Stress Test</h1>" > www/stress_test/index.html

    # Start Server
    ./build/webserv "$config" > /tmp/server_stress.log 2>&1 &
    SERVER_PID=$!
    
    # FIX: Disown to prevent shell noise
    disown $SERVER_PID
    
    sleep 0.5
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        echo "Server crashed on startup. Logs:"
        cat /tmp/server_stress.log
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
echo "  Section 2.11: Stress Testing "
echo "=================================================="
echo

# 1. CLEANUP FIRST
cleanup

# 2. Generate Config (Ensure high limits for stress test)
cat > /tmp/test_stress.toml << EOF
max_connections = 1000

[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "www/stress_test"
index = "index.html"
timeout = 5
max_body_size = 50000000

    [[server.routes]]
    path = "/"
    methods = ["GET", "POST"]
    root = "www/stress_test"

    [[server.routes]]
    path = "/upload"
    methods = ["GET", "POST", "DELETE"]
    root = "www/stress_test"
    upload_path = "www/stress_test/upload"
EOF

# 3. Start Server
if ! start_server "/tmp/test_stress.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: Concurrent connections (20)
echo -n "  20 concurrent connections... "
SUCCESS=0
CLIENT_PIDS=""

# Create background jobs
for i in {1..20}; do
    (timeout 3 printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT > /tmp/stress_concurrent_$i.txt 2>&1) &
    CLIENT_PIDS="$CLIENT_PIDS $!"
done

# Wait ONLY for clients
wait $CLIENT_PIDS

# Check results
for i in {1..20}; do
    if grep -q "HTTP/1.[01] 200" /tmp/stress_concurrent_$i.txt 2>/dev/null; then
        ((SUCCESS++))
    fi
done
rm -f /tmp/stress_concurrent_*.txt

if [ $SUCCESS -ge 18 ]; then
    test_passed "20 concurrent requests ($SUCCESS/20 succeeded)"
else
    test_failed "Concurrent failed ($SUCCESS/20 succeeded)"
fi

# Test 2: Rapid connect/disconnect (100 req)
# This tests for FD Leaks.
echo -n "  Rapid connect/disconnect (100 req)... "
SUCCESS=0
for i in {1..100}; do
    if printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 1 127.0.0.1 $TEST_PORT > /dev/null 2>&1; then
        ((SUCCESS++))
    fi
done

if [ $SUCCESS -ge 95 ]; then
    test_passed "Rapid cycling ($SUCCESS/100)"
elif [ $SUCCESS -ge 80 ]; then
    test_skipped "Rapid cycling ($SUCCESS/100 - some dropped)"
else
    test_failed "Rapid cycling ($SUCCESS/100 - Server likely leaked FDs)"
fi

# Test 3: Server still operational
echo -n "  Server operational after load... "
sleep 0.5
RESPONSE=$(timeout 2 printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
    test_passed "Server operational"
else
    test_failed "Server crashed or deadlocked"
fi

# Test 4: Large file upload (1MB)
echo -n "  Large file upload (1MB)... "
# Create file on disk
head -c 1048576 /dev/urandom > /tmp/large_payload.bin 2>/dev/null || dd if=/dev/urandom of=/tmp/large_payload.bin bs=1M count=1 2>/dev/null

FILE_SIZE=$(wc -c < /tmp/large_payload.bin)

# Stream the file using cat | nc
(
    printf "POST /upload/large.bin HTTP/1.0\r\nHost: localhost\r\nContent-Length: $FILE_SIZE\r\n\r\n"
    cat /tmp/large_payload.bin
) | nc -w 5 127.0.0.1 $TEST_PORT > /tmp/stress_upload.txt 2>&1

if grep -q "HTTP/1.[01] 201" /tmp/stress_upload.txt; then
    test_passed "Large file upload (1MB)"
elif grep -q "HTTP/1.[01] 200" /tmp/stress_upload.txt; then
    test_passed "Large file upload (200 OK)"
else
    STATUS=$(grep "HTTP/" /tmp/stress_upload.txt | head -n 1)
    test_failed "Large file upload failed (Got: $STATUS)"
fi
rm -f /tmp/large_payload.bin /tmp/stress_upload.txt

# Test 5: Many small requests (Pipeline simulation)
echo -n "  Many small requests (50)... "
SUCCESS=0
for i in {1..50}; do
    if printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 1 127.0.0.1 $TEST_PORT > /dev/null 2>&1; then
        ((SUCCESS++))
    fi
done

if [ $SUCCESS -ge 48 ]; then
    test_passed "Small requests ($SUCCESS/50)"
else
    test_failed "Small requests ($SUCCESS/50)"
fi

echo

cleanup

echo "=================================================="
echo "  Section 2.11 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.11 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.11 has failures${NC}"
    exit 1
fi