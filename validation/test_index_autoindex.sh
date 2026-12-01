#!/bin/bash

# Index/Autoindex Semantic Validation Test
# =========================================
# Purpose: Validate NGINX-like index file and directory listing behavior
# 
# Test Matrix (NGINX behavior):
# +-------+----------+------------+----------------------+
# | index | autoindex| has index? | Expected result      |
# +-------+----------+------------+----------------------+
# | set   | off      | yes        | Serve index.html     |
# | set   | off      | no         | 403 Forbidden        |
# | set   | on       | yes        | Serve index.html     |
# | set   | on       | no         | Directory listing    |
# | empty | on       | any        | Directory listing    |
# | empty | off      | any        | 403 Forbidden        |
# +-------+----------+------------+----------------------+

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

TEST_PORT=8095
SERVER_PID=""
TEST_ROOT="/tmp/test_index_autoindex_$$"

cleanup() {
    [ -n "$SERVER_PID" ] && kill -9 $SERVER_PID 2>/dev/null
    pkill -9 webserv 2>/dev/null || true
    rm -rf "$TEST_ROOT"
    rm -f /tmp/test_index_autoindex.toml
}

trap cleanup EXIT

test_passed() {
    echo -e "  ${GREEN}✓${NC} $1"
    ((PASS++))
}

test_failed() {
    echo -e "  ${RED}✗${NC} $1"
    ((FAIL++))
}

get_status_code() {
    curl --http1.0 -s -o /dev/null -w "%{http_code}" "$1" 2>/dev/null
}

get_body() {
    curl --http1.0 -s "$1" 2>/dev/null
}

echo "=================================================="
echo "  Index/Autoindex Semantic Validation"
echo "=================================================="
echo

# 1. Clean start
cleanup 2>/dev/null

# 2. Setup test directories with NGINX root semantics
# With root semantics: file_path = root + request_path
mkdir -p "$TEST_ROOT"

# Create directory structure matching URL paths
# Route /a will match files at $TEST_ROOT/a/...
mkdir -p "$TEST_ROOT/a"
echo "<html><body>INDEX A</body></html>" > "$TEST_ROOT/a/index.html"

mkdir -p "$TEST_ROOT/b"
echo "no index here" > "$TEST_ROOT/b/file.txt"

mkdir -p "$TEST_ROOT/c"
echo "<html><body>INDEX C</body></html>" > "$TEST_ROOT/c/index.html"

mkdir -p "$TEST_ROOT/d"
echo "listing content" > "$TEST_ROOT/d/content.txt"

mkdir -p "$TEST_ROOT/e"
echo "<html><body>INDEX E</body></html>" > "$TEST_ROOT/e/index.html"

mkdir -p "$TEST_ROOT/f"
echo "no listing" > "$TEST_ROOT/f/secret.txt"

# Root index
mkdir -p "$TEST_ROOT/edge"
echo "standalone file" > "$TEST_ROOT/edge/file.txt"
echo "<html><body>ROOT INDEX</body></html>" > "$TEST_ROOT/index.html"

# 3. Generate Config
cat > /tmp/test_index_autoindex.toml << EOF
max_connections = 100

[[server]]
listen = ["127.0.0.1:$TEST_PORT"]
root = "$TEST_ROOT"
index = "index.html"
timeout = 10
max_body_size = 1048576

# A: index set, autoindex OFF, HAS index
[[server.routes]]
path = "/a"
methods = ["GET"]
root = "$TEST_ROOT"
index = "index.html"
autoindex = false

# B: index set, autoindex OFF, NO index
[[server.routes]]
path = "/b"
methods = ["GET"]
root = "$TEST_ROOT"
index = "index.html"
autoindex = false

# C: index set, autoindex ON, HAS index
[[server.routes]]
path = "/c"
methods = ["GET"]
root = "$TEST_ROOT"
index = "index.html"
autoindex = true

# D: index set, autoindex ON, NO index
[[server.routes]]
path = "/d"
methods = ["GET"]
root = "$TEST_ROOT"
index = "index.html"
autoindex = true

# E: index empty, autoindex ON
[[server.routes]]
path = "/e"
methods = ["GET"]
root = "$TEST_ROOT"
index = ""
autoindex = true

# F: index empty, autoindex OFF
[[server.routes]]
path = "/f"
methods = ["GET"]
root = "$TEST_ROOT"
index = ""
autoindex = false

# Edge cases route
[[server.routes]]
path = "/edge"
methods = ["GET"]
root = "$TEST_ROOT"
index = "index.html"
autoindex = false

# Default fallback
[[server.routes]]
path = "/"
methods = ["GET"]
root = "$TEST_ROOT"
index = "index.html"
autoindex = false
EOF

# 4. Start Server
echo "Starting server..."
./build/webserv /tmp/test_index_autoindex.toml > /tmp/test_index_autoindex.log 2>&1 &
SERVER_PID=$!
disown $SERVER_PID

sleep 0.5

if ! kill -0 $SERVER_PID 2>/dev/null; then
    echo "Cannot start server. Logs:"
    cat /tmp/test_index_autoindex.log
    exit 1
fi

echo

# ============================================================
# TEST A: index set, autoindex OFF, HAS index → serve index
# ============================================================
echo "A: index=set, autoindex=OFF, has index.html"
echo -n "   → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/a/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/a/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "INDEX A"; then
    test_passed "200 OK, index served"
else
    test_failed "Expected 200 with index (Got: $CODE)"
fi

# ============================================================
# TEST B: index set, autoindex OFF, NO index → 403/404
# ============================================================
echo "B: index=set, autoindex=OFF, no index.html"
echo -n "   → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/b/")
if [ "$CODE" = "403" ] || [ "$CODE" = "404" ]; then
    test_passed "$CODE (no index, listing disabled)"
else
    test_failed "Expected 403/404 (Got: $CODE)"
fi

# ============================================================
# TEST C: index set, autoindex ON, HAS index → serve index
# ============================================================
echo "C: index=set, autoindex=ON, has index.html"
echo -n "   → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/c/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/c/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "INDEX C"; then
    test_passed "200 OK, index served (index priority)"
else
    test_failed "Expected 200 with index (Got: $CODE)"
fi

# ============================================================
# TEST D: index set, autoindex ON, NO index → listing
# ============================================================
echo "D: index=set, autoindex=ON, no index.html"
echo -n "   → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/d/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/d/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "content.txt"; then
    test_passed "200 OK, directory listing"
else
    test_failed "Expected 200 with listing (Got: $CODE)"
fi

# ============================================================
# TEST E: index empty, autoindex ON → always listing
# ============================================================
echo "E: index=empty, autoindex=ON (always listing)"
echo -n "   → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/e/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/e/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "index.html"; then
    test_passed "200 OK, listing shown (ignores index)"
else
    test_failed "Expected 200 with listing (Got: $CODE)"
fi

# ============================================================
# TEST F: index empty, autoindex OFF → 403/404
# ============================================================
echo "F: index=empty, autoindex=OFF"
echo -n "   → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/f/")
if [ "$CODE" = "403" ] || [ "$CODE" = "404" ]; then
    test_passed "$CODE (no index, no listing)"
else
    test_failed "Expected 403/404 (Got: $CODE)"
fi

echo

# ============================================================
# EDGE CASES
# ============================================================
echo "Edge Cases"
echo "----------"

# Edge 1: Direct file access
echo -n "G1: Direct file access → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/edge/file.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/edge/file.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "standalone"; then
    test_passed "200 OK, file served"
else
    test_failed "Expected 200 with content (Got: $CODE)"
fi

# Edge 2: Root path with index
echo -n "G2: Root / with index.html → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "ROOT INDEX"; then
    test_passed "200 OK, root index served"
else
    test_failed "Expected 200 with root index (Got: $CODE)"
fi

echo

# ============================================================
# Summary
# ============================================================
echo "=================================================="
echo "  Index/Autoindex Validation Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}All index/autoindex tests validated!${NC}"
    exit 0
else
    echo -e "${RED}Some tests failed${NC}"
    exit 1
fi
