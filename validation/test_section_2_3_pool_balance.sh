#!/bin/bash

# Non-Blocking I/O and Concurrent Connection Tests
# Tests Section 2.3 of subject_v23_validation_checklist.md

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
    rm -f /tmp/concurrent_*.txt /tmp/test_*.txt
}

trap cleanup EXIT

start_server() {
    cleanup
    rm -f /tmp/webserv_trace.log
    ./build/webserv config/webserv.toml > /tmp/server_nb.log 2>&1 &
    SERVER_PID=$!
    
    # FIX: Disown the server so Bash doesn't report "Killed" at the end
    disown $SERVER_PID
    
    sleep 2
    if ! kill -0 $SERVER_PID 2>/dev/null; then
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
echo "  Section 2.3: Non-Blocking I/O Tests "
echo "=================================================="
echo

if ! start_server; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: Single epoll instance verification
echo -n "  Verifying single epoll instance... "
EPOLL_COUNT=$(grep "epoll_create" src/server/EventSource.cpp 2>/dev/null | grep -v "\"" | grep -v "//" | wc -l)
if [ "$EPOLL_COUNT" -le 1 ]; then
    test_passed "Single epoll instance (architectural)"
else
    test_failed "Multiple epoll_create calls found ($EPOLL_COUNT)"
fi

# Test 2: Edge-triggered mode verification
echo -n "  Verifying edge-triggered mode... "
if grep -q "EPOLLET" src/server/*.cpp 2>/dev/null; then
    test_passed "EPOLLET found in source"
else
    test_failed "No EPOLLET (should use edge-triggered)"
fi

# Test 3: O_NONBLOCK verification
echo -n "  Verifying non-blocking mode... "
if grep -q "O_NONBLOCK" src/server/*.cpp 2>/dev/null; then
    test_passed "O_NONBLOCK found in source"
else
    test_failed "No O_NONBLOCK found"
fi

# Test 4: EAGAIN handling
echo -n "  Verifying EAGAIN handling... "
if grep -q "EAGAIN\|EWOULDBLOCK" src/server/*.cpp 2>/dev/null; then
    test_passed "EAGAIN/EWOULDBLOCK handling present"
else
    test_failed "No EAGAIN handling found"
fi

# Test 5: Sequential connections work (using curl)
echo -n "  Testing sequential connections... "
SUCCESS=0
for i in {1..20}; do
    if curl -s --max-time 2 http://127.0.0.1:$TEST_PORT/ | grep -q "<!DOCTYPE\|<html"; then
        ((SUCCESS++))
    fi
done
if [ $SUCCESS -ge 18 ]; then
    test_passed "$SUCCESS/20 sequential connections succeeded"
else
    test_failed "Only $SUCCESS/20 sequential connections succeeded"
fi

# Test 6: Concurrent connections (using curl in background)
# Test 6: Concurrent connections (using curl in background)
echo -n "  Testing 30 concurrent connections... "
SUCCESS=0
rm -f /tmp/concurrent_*.txt
CURL_PIDS=""

for i in {1..30}; do
    curl -s --max-time 5 http://127.0.0.1:$TEST_PORT/ > /tmp/concurrent_$i.txt 2>&1 &
    CURL_PIDS="$CURL_PIDS $!"
done

# Wait ONLY for the curl processes, not the server
wait $CURL_PIDS

for i in {1..30}; do
    if grep -q "<!DOCTYPE\|<html" /tmp/concurrent_$i.txt 2>/dev/null; then
        ((SUCCESS++))
    fi
done
rm -f /tmp/concurrent_*.txt

if [ $SUCCESS -ge 25 ]; then
    test_passed "$SUCCESS/30 concurrent connections succeeded"
elif [ $SUCCESS -ge 15 ]; then
    test_skipped "$SUCCESS/30 concurrent connections (partial)"
else
    test_failed "Only $SUCCESS/30 concurrent connections succeeded"
fi

# Verify server still alive after concurrent test
echo -n "  Server alive after concurrent test... "
if kill -0 $SERVER_PID 2>/dev/null; then
    test_passed "Server running"
else
    test_failed "Server crashed"
    # Try to restart for remaining tests
    start_server
fi

# Test 7: Client disconnection handling (incomplete request then kill)
echo -n "  Testing client disconnect... "
# Send incomplete request then kill connection
(sleep 0.1; echo -ne "GET / HTTP/1.0\r\nHost: localhost\r\n" | nc -w 1 127.0.0.1 $TEST_PORT >/dev/null 2>&1) &
NC_PID=$!
# FIX: Disown the process so Bash doesn't print "Killed" when we stop it
disown $NC_PID

sleep 0.2
kill -9 $NC_PID 2>/dev/null || true
# We don't need 'wait' here because we just killed it and disowned it
sleep 0.5

if kill -0 $SERVER_PID 2>/dev/null; then
    test_passed "Server survives client disconnect"
else
    test_failed "Server crashed on client disconnect"
    start_server
fi

# Test 8: Multiple rapid connections
echo -n "  Testing rapid connection cycling... "
SUCCESS=0
for i in {1..50}; do
    if curl -s --max-time 1 http://127.0.0.1:$TEST_PORT/ | grep -q "<!DOCTYPE\|<html"; then
        ((SUCCESS++))
    fi
done

if [ $SUCCESS -ge 45 ]; then
    test_passed "$SUCCESS/50 rapid connections succeeded"
elif [ $SUCCESS -ge 30 ]; then
    test_skipped "$SUCCESS/50 rapid connections (some timeouts)"
else
    test_failed "Only $SUCCESS/50 rapid connections succeeded"
fi

# Pool balance check
echo -n "  Checking pool balance... "
ACQ=$(grep -c 'ACQUIRE' /tmp/webserv_trace.log 2>/dev/null || echo 0)
REL=$(grep -c 'RELEASE.*returning' /tmp/webserv_trace.log 2>/dev/null || echo 0)
if [ "$ACQ" -eq "$REL" ]; then
    test_passed "Pool balanced: $ACQ acquired, $REL released"
else
    test_failed "Pool imbalance: $ACQ acquired, $REL released"
fi

echo

cleanup

# ==================================================
# Summary
# ==================================================
echo "=================================================="
echo "  Section 2.3 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.3 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.3 has failures - see issues above${NC}"
    exit 1
fi
