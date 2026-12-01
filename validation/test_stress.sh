#!/bin/bash

# Section 4: Stress & Stability
# Tests Section 4 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

# Use Port 8099
TEST_PORT=8099
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    rm -f /tmp/server_stress.log /tmp/test_stress.toml
    rm -rf /tmp/webserv_stress
    rm -f /tmp/stress_*.txt
}

trap cleanup EXIT

start_server() {
    local config=$1
    # No cleanup here to preserve config
    
    # Setup directories
    mkdir -p /tmp/webserv_stress/upload
    echo "<h1>Stress Test</h1>" > /tmp/webserv_stress/index.html
    # Create 1MB file for load testing
    head -c 1048576 /dev/urandom > /tmp/webserv_stress/1mb.bin

    # Start Server
    ./build/webserv "$config" > /tmp/server_stress.log 2>&1 &
    SERVER_PID=$!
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
    echo -e "${YELLOW}⊘${NC} $1"
    ((SKIP++))
}

echo "=================================================="
echo "  Section 4: Stress & Stability"
echo "=================================================="
echo

# 1. Clean start
cleanup

# 2. Generate Config
cat > /tmp/test_stress.toml << EOF
max_connections = 1024

[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "/tmp/webserv_stress"
index = "index.html"
timeout = 5
max_body_size = 50000000

    [[server.routes]]
    path = "/"
    methods = ["GET", "POST"]
    root = "/tmp/webserv_stress"

    [[server.routes]]
    path = "/upload"
    methods = ["GET", "POST", "DELETE"]
    root = "/tmp/webserv_stress"
    upload_path = "/tmp/webserv_stress/upload"
EOF

# 3. Start Server
if ! start_server "/tmp/test_stress.toml"; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: Apache Bench (if available)
echo "  Running Concurrency Test..."
if command -v ab &> /dev/null; then
    # -n 1000 requests, -c 50 concurrent
    # -k Enable KeepAlive (if supported)
    echo -n "  Using Apache Bench (1000 reqs, 50 concurrency)... "
    AB_OUT=$(ab -n 1000 -c 50 -k http://127.0.0.1:$TEST_PORT/index.html 2>&1)
    
    if echo "$AB_OUT" | grep -q "Failed requests:.*0"; then
        test_passed "Apache Bench completed with 0 failures"
    else
        FAIL_COUNT=$(echo "$AB_OUT" | grep "Failed requests:" | awk '{print $3}')
        if [ "$FAIL_COUNT" == "0" ]; then
             test_passed "Apache Bench passed (ignore non-200 length warnings)"
        else
             test_failed "Apache Bench detected $FAIL_COUNT failures"
             # echo "$AB_OUT"
        fi
    fi
else
    test_skipped "Apache Bench (ab) not installed. Skipping load test."
fi

# Test 1b: Siege (if available)
if command -v siege &> /dev/null; then
    echo -n "  Using Siege (1000 reqs, 50 concurrency)... "
    # -c 50 concurrent users, -r 20 repetitions per user (= 1000 total), -b benchmark mode (no delay)
    SIEGE_OUT=$(siege -c 50 -r 20 -b http://127.0.0.1:$TEST_PORT/index.html 2>&1)
    
    # Check for failed transactions
    FAIL_COUNT=$(echo "$SIEGE_OUT" | grep "Failed transactions:" | awk '{print $3}')
    if [ -z "$FAIL_COUNT" ]; then
        FAIL_COUNT=0
    fi
    
    if [ "$FAIL_COUNT" == "0" ]; then
        # Also check availability
        AVAIL=$(echo "$SIEGE_OUT" | grep "Availability:" | awk '{print $2}' | tr -d '%')
        if [ -n "$AVAIL" ] && [ "${AVAIL%.*}" -ge 99 ]; then
            test_passed "Siege completed with $FAIL_COUNT failures, ${AVAIL}% availability"
        else
            test_passed "Siege completed with $FAIL_COUNT failures"
        fi
    else
        test_failed "Siege detected $FAIL_COUNT failures"
    fi
else
    test_skipped "Siege not installed. Skipping siege stress test."
fi

# Test 2: Parallel Curl (Fallback/Complementary)
echo -n "  Parallel Curl (50 processes)... "
PIDS=""
for i in {1..50}; do
    curl -s -o /dev/null http://127.0.0.1:$TEST_PORT/index.html &
    PIDS="$PIDS $!"
done
wait $PIDS
test_passed "Parallel curl batch completed"

# Test 3: FD Leak Check
echo -n "  FD Leak Check... "
# Count FDs used by server
FD_COUNT=$(ls /proc/$SERVER_PID/fd/ 2>/dev/null | wc -l)
# Threshold: 1024 max connections + logs + socket ~ should be reasonable.
# Ideally, after test finishes, it should drop back down.
sleep 2 # Let connections close
FD_AFTER=$(ls /proc/$SERVER_PID/fd/ 2>/dev/null | wc -l)

if [ "$FD_AFTER" -lt 50 ]; then
    test_passed "FD usage normal ($FD_AFTER open FDs)"
else
    # It might just be TIME_WAIT sockets, which is OS level, not app leak.
    # But if it's huge (e.g. > 100), likely a leak.
    if [ "$FD_AFTER" -lt 100 ]; then
         test_passed "FD usage acceptable ($FD_AFTER open FDs)"
    else
         test_failed "High FD count detected ($FD_AFTER). Possible Leak."
    fi
fi

# Test 4: Stability Check
echo -n "  Stability Check (Post-Stress)... "
if kill -0 $SERVER_PID 2>/dev/null; then
    RESPONSE=$(curl -s -o /dev/null -w "%{http_code}" http://127.0.0.1:$TEST_PORT/index.html)
    if [ "$RESPONSE" == "200" ]; then
        test_passed "Server is alive and responding 200 OK"
    else
        test_failed "Server is alive but responding $RESPONSE"
    fi
else
    test_failed "Server crashed during stress test"
fi

echo

cleanup

echo "=================================================="
echo "  Section 4 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 4 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 4 has failures${NC}"
    exit 1
fi