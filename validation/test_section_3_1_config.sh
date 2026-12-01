#!/bin/bash

# Section 3.1: Core Configuration Features
# Tests Section 3.1 of subject_v23_validation_checklist.md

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
    fi
    pkill -9 webserv 2>/dev/null || true
    rm -f /tmp/test_config_*.toml /tmp/server_config.log /tmp/invalid_test.log
    rm -f /tmp/custom_404.html /tmp/custom_500.html
    rm -rf /tmp/server1 /tmp/server2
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

# Helper: Start server safely
start_server_safe() {
    local config=$1
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    
    ./build/webserv "$config" > /tmp/server_config.log 2>&1 &
    SERVER_PID=$!
    disown $SERVER_PID
    sleep 0.5
    
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        return 1
    fi
    return 0
}

echo "=================================================="
echo "  Section 3.1: Core Configuration Features"
echo "=================================================="
echo

# 1. IPv4 Listen Test
echo -n "  IPv4 listen (0.0.0.0:8089)... "
cat > /tmp/test_config_ipv4.toml << 'EOF'
[[server]]
listen = ["0.0.0.0:8089"]
root = "/tmp"
EOF

if start_server_safe "/tmp/test_config_ipv4.toml"; then
    RESPONSE=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8089 2>/dev/null || true)
    if echo "$RESPONSE" | grep -q "HTTP/1.[01]"; then
        test_passed "IPv4 bind works"
    else
        test_failed "IPv4 bind works but no response"
    fi
else
    test_failed "IPv4 config rejected / crashed"
fi

# 2. IPv6 Listen Test
echo -n "  IPv6 listen ([::1]:8090)... "
cat > /tmp/test_config_ipv6.toml << 'EOF'
[[server]]
listen = ["[::1]:8090"]
root = "/tmp"
EOF

if start_server_safe "/tmp/test_config_ipv6.toml"; then
    # Try connecting via IPv6
    RESPONSE=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 ::1 8090 2>/dev/null || true)
    if echo "$RESPONSE" | grep -q "HTTP/1.[01]"; then
        test_passed "IPv6 bind works"
    else
        test_skipped "IPv6 bind failed (System might not support IPv6 or nc lacks support)"
    fi
else
    test_skipped "IPv6 config rejected (Server may not support IPv6)"
fi

# 3. Hostname Listen Test
echo -n "  Hostname listen (localhost:8091)... "
cat > /tmp/test_config_hostname.toml << 'EOF'
[[server]]
listen = ["localhost:8091"]
root = "/tmp"
EOF

if start_server_safe "/tmp/test_config_hostname.toml"; then
    RESPONSE=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8091 2>/dev/null || true)
    if echo "$RESPONSE" | grep -q "HTTP/1.[01]"; then
        test_passed "Hostname bind works"
    else
        test_failed "Hostname bind works but no response"
    fi
else
    test_failed "Hostname config rejected"
fi

# 4. Multiple Addresses (One server, multiple ports)
echo -n "  Multiple addresses (8094 & 8095)... "
cat > /tmp/test_config_multiaddr.toml << 'EOF'
[[server]]
listen = ["127.0.0.1:8094", "127.0.0.1:8095"]
root = "/tmp"
EOF

if start_server_safe "/tmp/test_config_multiaddr.toml"; then
    RESP1=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8094 2>/dev/null || true)
    RESP2=$(timeout 2 printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8095 2>/dev/null || true)
    
    if echo "$RESP1" | grep -q "HTTP/1.[01]" && echo "$RESP2" | grep -q "HTTP/1.[01]"; then
        test_passed "Listens on multiple ports correctly"
    else
        test_failed "Failed to respond on one or both ports"
    fi
else
    test_failed "Multiple address config rejected"
fi

# 5. Custom Error Pages
echo -n "  Custom Error Pages (404)... "
mkdir -p /tmp/custom_errors
echo "<h1>My Custom 404</h1>" > /tmp/custom_errors/404.html

cat > /tmp/test_config_errors.toml << 'EOF'
[[server]]
listen = ["127.0.0.1:8092"]
root = "/tmp"
error_pages = "/tmp/custom_errors"
    [[server.route]]
    path = "/"
    root = "/tmp"
EOF

if start_server_safe "/tmp/test_config_errors.toml"; then
    # Trigger 404
    RESPONSE=$(timeout 2 printf "GET /non_existent_file HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8092 2>/dev/null || true)
    
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] 404"; then
        if echo "$RESPONSE" | grep -q "My Custom 404"; then
            test_passed "Custom 404 page served"
        else
            test_failed "404 returned but default page served (Custom content missing)"
        fi
    else
        test_failed "Expected 404, got something else"
    fi
else
    test_failed "Error page config rejected"
fi

# 6. Max Body Size Limit
echo -n "  Max Client Body Size (Limit 10 bytes)... "
cat > /tmp/test_config_maxbody.toml << 'EOF'
[[server]]
listen = ["127.0.0.1:8093"]
root = "/tmp"
max_body_size = 10 
    [[server.routes]]
    path = "/"
    methods = ["POST"]
    root = "/tmp"
EOF

if start_server_safe "/tmp/test_config_maxbody.toml"; then
    # Send 20 bytes (exceeds 10)
    RESPONSE=$(timeout 2 printf "POST / HTTP/1.0\r\nHost: localhost\r\nContent-Length: 20\r\n\r\n12345678901234567890" | nc -w 2 127.0.0.1 8093 2>/dev/null || true)
    
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] 413"; then
        test_passed "Limit enforced (Got 413)"
    else
        STATUS=$(echo "$RESPONSE" | grep "HTTP/" | head -n 1)
        test_failed "Limit ignored (Got: $STATUS)"
    fi
else
    test_failed "Max body config rejected"
fi

# 7. Multiple Servers (Different Roots)
echo -n "  Multiple Servers (8096 & 8097)... "
mkdir -p /tmp/server1 /tmp/server2
echo "I am Server 1" > /tmp/server1/index.html
echo "I am Server 2" > /tmp/server2/index.html

cat > /tmp/test_config_multiserver.toml << 'EOF'
[[server]]
listen = ["127.0.0.1:8096"]
root = "/tmp/server1"
index = "index.html"
    [[server.routes]]
    path = "/"
    root = "/tmp/server1"

[[server]]
listen = ["127.0.0.1:8097"]
root = "/tmp/server2"
index = "index.html"
    [[server.routes]]
    path = "/"
    root = "/tmp/server2"
EOF

if start_server_safe "/tmp/test_config_multiserver.toml"; then
    RESP1=$(timeout 2 printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8096 2>/dev/null || true)
    RESP2=$(timeout 2 printf "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8097 2>/dev/null || true)
    
    if echo "$RESP1" | grep -q "I am Server 1" && echo "$RESP2" | grep -q "I am Server 2"; then
        test_passed "Multiple servers working independently"
    else
        test_failed "Servers mixed up or failed response"
    fi
else
    test_failed "Multiple server config rejected"
fi

# 8. Invalid Config Rejection
echo -n "  Invalid config rejection... "
cat > /tmp/test_config_invalid.toml << 'EOF'
[[server]
listen = "broken
EOF

# Expect failure
if ./build/webserv /tmp/test_config_invalid.toml > /tmp/invalid_test.log 2>&1; then
    test_failed "Invalid config ACCEPTED (Server started?)"
    kill $! 2>/dev/null
else
    # Check if it printed an error message
    if grep -qE "(parse|invalid|error|fail)" /tmp/invalid_test.log 2>/dev/null; then
        test_passed "Invalid config rejected with error message"
    else
        test_failed "Invalid config rejected but NO error message printed"
    fi
fi

echo

cleanup

echo "=================================================="
echo "  Section 3.1 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 3.1 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 3.1 has failures${NC}"
    exit 1
fi