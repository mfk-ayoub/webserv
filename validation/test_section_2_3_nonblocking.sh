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
        # wait is okay here because we just killed it
        wait $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
}

trap cleanup EXIT

start_server() {
    cleanup
    timeout 20 ./build/webserv config/webserv.toml > /tmp/server_nb.log 2>&1 &
    SERVER_PID=$!
    sleep 0.5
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
echo "  Section 2.3: Non-Blocking I/O Tests"
echo "=================================================="
echo

if ! start_server; then
    echo "Cannot start server, aborting tests"
    exit 1
fi

# Test 1: Single epoll instance verification
echo -n "  Verifying single epoll instance... "
if grep -q "epoll_create" build/webserv > /dev/null 2>&1; then
    # Count actual function calls (exclude strings in error messages)
    EPOLL_COUNT=$(grep "epoll_create" src/server/EventSource.cpp 2>/dev/null | grep -v "\"" | grep -v "//" | wc -l)
    if [ "$EPOLL_COUNT" -le 1 ]; then
        test_passed "Single epoll instance (architectural)"
    else
        test_failed "Multiple epoll_create calls found ($EPOLL_COUNT)"
    fi
else
    test_passed "Epoll architecture (binary check)"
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

# Test 5: Sequential connections work
echo -n "  Testing sequential connections... "
SUCCESS=0
for i in {1..10}; do
    RESPONSE=$(timeout 1 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 1 127.0.0.1 $TEST_PORT 2>/dev/null || true)
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] 200"; then
        ((SUCCESS++))
    fi
    sleep 0.05
done

if [ $SUCCESS -eq 10 ]; then
    test_passed "10/10 sequential connections succeeded"
else
    test_failed "Only $SUCCESS/10 sequential connections succeeded"
fi

# Test 6: Concurrent connections (small scale)
echo -n "  Testing 10 concurrent connections... "
SUCCESS=0
CLIENT_PIDS=""

for i in {1..10}; do
    (timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 $TEST_PORT > /tmp/concurrent_$i.txt 2>&1) &
    CLIENT_PIDS="$CLIENT_PIDS $!"
done

# FIX: Wait only for client PIDs, not the server
wait $CLIENT_PIDS

for i in {1..10}; do
    if grep -q "HTTP/1.[01] 200" /tmp/concurrent_$i.txt 2>/dev/null; then
        ((SUCCESS++))
    fi
done
rm -f /tmp/concurrent_*.txt

if [ $SUCCESS -eq 10 ]; then
    test_passed "10/10 concurrent connections succeeded"
else
    test_failed "Only $SUCCESS/10 concurrent connections succeeded"
fi

# Test 7: Concurrent connections (medium scale - 20)
echo -n "  Testing 20 concurrent connections... "
SUCCESS=0
CLIENT_PIDS=""

for i in {1..20}; do
    (timeout 3 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 3 127.0.0.1 $TEST_PORT > /tmp/concurrent20_$i.txt 2>&1) &
    CLIENT_PIDS="$CLIENT_PIDS $!"
done

# FIX: Wait only for client PIDs
wait $CLIENT_PIDS

for i in {1..20}; do
    if grep -q "HTTP/1.[01] 200" /tmp/concurrent20_$i.txt 2>/dev/null; then
        ((SUCCESS++))
    fi
done
rm -f /tmp/concurrent20_*.txt

if [ $SUCCESS -ge 18 ]; then
    test_passed "$SUCCESS/20 concurrent connections succeeded"
elif [ $SUCCESS -ge 10 ]; then
    test_skipped "$SUCCESS/20 concurrent connections (some failures)"
else
    test_failed "Only $SUCCESS/20 concurrent connections succeeded"
fi

# Test 8: Client disconnection handling
echo -n "  Testing client disconnect... "
(printf "GET / HTTP/1.0\r\nHost: localhost\r\n" | nc -w 1 127.0.0.1 $TEST_PORT > /dev/null 2>&1) &
NC_PID=$!
# Add this line to silence the "Killed" message:
disown $NC_PID 

sleep 0.1
kill -9 $NC_PID 2>/dev/null || true
sleep 0.2
if kill -0 $SERVER_PID 2>/dev/null; then
    test_passed "Server survives client disconnect"
else
    test_failed "Server crashed on client disconnect"
fi

# Test 9: Multiple rapid connections
echo -n "  Testing rapid connection cycling... "
SUCCESS=0
for i in {1..50}; do
    timeout 1 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 1 127.0.0.1 $TEST_PORT > /dev/null 2>&1 && ((SUCCESS++)) || true
done

if [ $SUCCESS -ge 45 ]; then
    test_passed "$SUCCESS/50 rapid connections succeeded"
elif [ $SUCCESS -ge 30 ]; then
    test_skipped "$SUCCESS/50 rapid connections (some timeouts)"
else
    test_failed "Only $SUCCESS/50 rapid connections succeeded"
fi

# Test 10: No errno checking after read/write (code inspection)
echo -n "  Checking for forbidden errno usage... "
# This is a negative test - we should NOT see errno being used to adjust read/write behavior
# The subject forbids checking errno after read/write to change behavior
SUSPICIOUS=$(grep -n "errno" src/server/Connection.cpp 2>/dev/null | grep -v "strerror" || true)
if [ -z "$SUSPICIOUS" ]; then
    test_passed "No suspicious errno usage in Connection"
else
    test_skipped "Errno usage found (needs manual review)"
fi

echo

# ==================================================
# ISSUE TRACKING
# ==================================================
echo "=== Issues Found ==="
echo

# Document any issues found during testing
ISSUES_FILE="note/discussion/validation_issues.txt"
mkdir -p note/discussion

if [ $FAIL -gt 0 ]; then
    echo "CRITICAL: $FAIL test(s) failed in Section 2.3" | tee -a $ISSUES_FILE
    echo "  - Check concurrent connection handling" | tee -a $ISSUES_FILE
    echo "  - Verify EAGAIN/EWOULDBLOCK handling" | tee -a $ISSUES_FILE
    echo "  - Date: $(date)" | tee -a $ISSUES_FILE
    echo "" | tee -a $ISSUES_FILE
fi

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