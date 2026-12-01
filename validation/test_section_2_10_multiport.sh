#!/bin/bash

# Section 2.10: Multi-Port Support
# Tests Section 2.10 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
        wait $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 webserv 2>/dev/null || true
    rm -f /tmp/multiport_config.toml 2>/dev/null || true
}

trap cleanup EXIT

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
echo "  Section 2.10: Multi-Port Support"
echo "=================================================="
echo

# Create multi-port config
cat > /tmp/multiport_config.toml << 'EOF'
[[server]]
listen = "127.0.0.1:8080"
root = "/tmp"

[[server]]
listen = "127.0.0.1:8081"
root = "/var/tmp"
EOF

# Test 1: Config parsing
echo -n "  Parse multi-port config... "
if ./build/webserv /tmp/multiport_config.toml > /dev/null 2>&1 & SERVER_PID=$!; then
    sleep 1
    if kill -0 $SERVER_PID 2>/dev/null; then
        test_passed "Multi-port config parsed"
    else
        test_failed "Server died after multi-port config"
        SERVER_PID=""
    fi
else
    test_failed "Multi-port config rejected"
    SERVER_PID=""
fi

if [ -z "$SERVER_PID" ]; then
    echo
    echo "=================================================="
    echo "  Section 2.10 Test Summary"
    echo "=================================================="
    echo -e "${GREEN}PASS:${NC} $PASS"
    echo -e "${RED}FAIL:${NC} $FAIL"
    echo -e "${YELLOW}SKIP:${NC} $SKIP"
    echo "TOTAL: $((PASS + FAIL + SKIP))"
    echo
    echo -e "${RED}Cannot continue - server not running${NC}"
    exit 1
fi

# Test 2: Port 8080 responds
echo -n "  Port 8080 responds... "
RESPONSE=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8080 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01]"; then
    test_passed "Port 8080 active"
else
    test_failed "Port 8080 not responding"
fi

# Test 3: Port 8081 responds
echo -n "  Port 8081 responds... "
RESPONSE=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8081 2>/dev/null || true)
if echo "$RESPONSE" | grep -q "HTTP/1.[01]"; then
    test_passed "Port 8081 active"
else
    test_failed "Port 8081 not responding"
fi

# Test 4: Different content per port (requires proper setup)
echo -n "  Different content per port... "
test_skipped "Different content (requires directory setup)"

echo

cleanup

echo "=================================================="
echo "  Section 2.10 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 2.10 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 2.10 has failures${NC}"
    exit 1
fi
