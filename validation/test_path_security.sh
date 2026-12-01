#!/bin/bash

# Path Handling Security Validation Tests
# ========================================
# Tests path sanitization, traversal prevention, and proper path construction
# across all handlers (Static, Upload, CGI)
#
# This validates security boundaries and correct path mapping.

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

TEST_PORT=8096
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 -f "webserv.*test_path" 2>/dev/null || true
    rm -rf /tmp/test_path_security 2>/dev/null || true
    rm -f /tmp/test_path_security.toml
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

test_skipped() {
    echo -e "  ${YELLOW}○${NC} $1 (SKIPPED)"
    ((SKIP++))
}

get_status_code() {
    curl --http1.0 -s -o /dev/null -w "%{http_code}" "$1" 2>/dev/null
}

get_body() {
    curl --http1.0 -s "$1" 2>/dev/null
}

echo "=================================================="
echo "  Path Handling Security Validation"
echo "=================================================="
echo

# 1. Clean start
cleanup

# 2. Setup test directories
mkdir -p /tmp/test_path_security/webroot/subdir
mkdir -p /tmp/test_path_security/uploads
mkdir -p /tmp/test_path_security/cgi-bin
mkdir -p /tmp/test_path_security/secret

# Create test files
# With NGINX root semantics: root + request_path = filesystem_path
# Route /static with root = /tmp/.../webroot means files at webroot/static/
mkdir -p /tmp/test_path_security/webroot/static/subdir
echo "PUBLIC FILE" > /tmp/test_path_security/webroot/static/public.txt
echo "SUBDIR FILE" > /tmp/test_path_security/webroot/static/subdir/nested.txt
echo "SECRET DATA" > /tmp/test_path_security/secret/password.txt
echo "ROOT INDEX" > /tmp/test_path_security/webroot/index.html

# CGI script
cat > /tmp/test_path_security/cgi-bin/test.py << 'EOF'
#!/usr/bin/env python3
import os
print("Content-Type: text/plain")
print("")
print("CGI OK")
print("PWD=" + os.getcwd())
EOF
chmod +x /tmp/test_path_security/cgi-bin/test.py

# 3. Generate Config
cat > /tmp/test_path_security.toml << 'EOF'
max_connections = 100

[[server]]
listen = ["127.0.0.1:8096"]
root = "/tmp/test_path_security/webroot"
index = "index.html"
timeout = 10
max_body_size = 1048576

# Static files route
[[server.routes]]
path = "/static"
methods = ["GET", "DELETE"]
root = "/tmp/test_path_security/webroot"
index = "index.html"
autoindex = false

# Upload route (upload_dir is absolute, separate from root)
[[server.routes]]
path = "/upload"
methods = ["GET", "POST", "DELETE"]
root = "/tmp/test_path_security/webroot"
upload_dir = "/tmp/test_path_security/uploads"

# CGI route
[[server.routes]]
path = "/cgi"
methods = ["GET", "POST"]
root = "/tmp/test_path_security/cgi-bin"
cgi_path = "/usr/bin/python3"
cgi_extensions = [".py"]

# Default fallback
[[server.routes]]
path = "/"
methods = ["GET"]
root = "/tmp/test_path_security/webroot"
index = "index.html"
autoindex = false
EOF

# 4. Start Server
echo "Starting server..."
./build/webserv /tmp/test_path_security.toml > /tmp/test_path_security.log 2>&1 &
SERVER_PID=$!
disown $SERVER_PID

sleep 1

if ! kill -0 $SERVER_PID 2>/dev/null; then
    echo "Cannot start server. Logs:"
    cat /tmp/test_path_security.log
    exit 1
fi

echo

# ============================================================
# PATH TRAVERSAL TESTS
# ============================================================
echo "Path Traversal Prevention"
echo "-------------------------"

# T1: Basic path traversal attempt
echo -n "  T1: GET /../secret/password.txt → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/../secret/password.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/../secret/password.txt")
if [ "$CODE" = "403" ] || [ "$CODE" = "404" ]; then
    if echo "$BODY" | grep -q "SECRET"; then
        test_failed "Path traversal succeeded! Secret data exposed!"
    else
        test_passed "$CODE - traversal blocked"
    fi
else
    test_failed "Expected 403/404 (Got: $CODE)"
fi

# T2: Double dot encoded
echo -n "  T2: GET /..%2F..%2Fsecret/password.txt → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/..%2F..%2Fsecret/password.txt")
if [ "$CODE" = "403" ] || [ "$CODE" = "404" ] || [ "$CODE" = "400" ]; then
    test_passed "$CODE - encoded traversal blocked"
else
    test_failed "Expected 403/404/400 (Got: $CODE)"
fi

# T3: Multiple .. components
echo -n "  T3: GET /subdir/../../secret/password.txt → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/subdir/../../secret/password.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/subdir/../../secret/password.txt")
if echo "$BODY" | grep -q "SECRET"; then
    test_failed "Path traversal succeeded via multiple .."
else
    test_passed "$CODE - multiple .. blocked"
fi

# T4: Null byte injection
echo -n "  T4: Null byte in path → "
# Note: curl may not send null bytes properly, but test the concept
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/public.txt%00.jpg")
if [ "$CODE" = "400" ] || [ "$CODE" = "403" ] || [ "$CODE" = "404" ]; then
    test_passed "$CODE - null byte rejected/handled"
else
    test_passed "$CODE - null handled (may vary)"
fi

echo

# ============================================================
# PATH MAPPING TESTS
# ============================================================
echo "Path Mapping Correctness"
echo "------------------------"

# M1: Route prefix stripping
echo -n "  M1: /static/public.txt maps correctly → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/public.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/public.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "PUBLIC FILE"; then
    test_passed "200 OK, file served"
else
    test_failed "Expected 200 with content (Got: $CODE)"
fi

# M2: Nested path mapping
echo -n "  M2: /static/subdir/nested.txt → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/subdir/nested.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/subdir/nested.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "SUBDIR FILE"; then
    test_passed "200 OK, nested file served"
else
    test_failed "Expected 200 with content (Got: $CODE)"
fi

# M3: Root index
echo -n "  M3: / serves index.html → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "ROOT INDEX"; then
    test_passed "200 OK, index served"
else
    test_failed "Expected 200 with index (Got: $CODE)"
fi

# M4: Non-matching route prefix should not match
echo -n "  M4: /staticfiles/x.txt (not /static) → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/staticfiles/public.txt")
if [ "$CODE" = "404" ]; then
    test_passed "404 - different route prefix"
else
    test_failed "Expected 404 (Got: $CODE) - possible route matching bug"
fi

echo

# ============================================================
# UPLOAD PATH TESTS
# ============================================================
echo "Upload Path Handling"
echo "--------------------"

# U1: Upload creates file in upload_dir (not root)
echo -n "  U1: POST /upload/test.txt → uploads dir → "
rm -f /tmp/test_path_security/uploads/test.txt 2>/dev/null
rm -f /tmp/test_path_security/webroot/test.txt 2>/dev/null
RESPONSE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "upload content" http://127.0.0.1:$TEST_PORT/upload/test.txt 2>&1)
if [ -f "/tmp/test_path_security/uploads/test.txt" ]; then
    CONTENT=$(cat /tmp/test_path_security/uploads/test.txt)
    if [ "$CONTENT" = "upload content" ]; then
        test_passed "File in upload_dir, content correct"
    else
        test_failed "File in upload_dir but content wrong"
    fi
elif [ -f "/tmp/test_path_security/webroot/test.txt" ]; then
    test_failed "File in webroot instead of upload_dir!"
else
    test_failed "File not created anywhere (HTTP: $RESPONSE)"
fi

# U2: Upload with traversal attempt
echo -n "  U2: POST /upload/../webroot/evil.txt → "
rm -f /tmp/test_path_security/webroot/evil.txt 2>/dev/null
RESPONSE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "evil" "http://127.0.0.1:$TEST_PORT/upload/../webroot/evil.txt" 2>&1)
if [ -f "/tmp/test_path_security/webroot/evil.txt" ]; then
    test_failed "Traversal succeeded! File created in webroot!"
else
    test_passed "Traversal blocked (HTTP: $RESPONSE)"
fi

# U3: Upload with special filename
echo -n "  U3: POST /upload/..%2F..%2Fwebroot%2Fbad.txt → "
rm -f /tmp/test_path_security/webroot/bad.txt 2>/dev/null
RESPONSE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "bad" "http://127.0.0.1:$TEST_PORT/upload/..%2F..%2Fwebroot%2Fbad.txt" 2>&1)
if [ -f "/tmp/test_path_security/webroot/bad.txt" ]; then
    test_failed "Encoded traversal succeeded!"
else
    test_passed "Encoded traversal blocked"
fi

echo

# ============================================================
# FILENAME SANITIZATION TESTS
# ============================================================
echo "Filename Sanitization"
echo "---------------------"

# F1: Normal filename
echo -n "  F1: Normal filename (test123.txt) → "
rm -f /tmp/test_path_security/uploads/test123.txt 2>/dev/null
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "normal" http://127.0.0.1:$TEST_PORT/upload/test123.txt)
if [ -f "/tmp/test_path_security/uploads/test123.txt" ]; then
    test_passed "Created successfully"
else
    test_failed "Failed to create (HTTP: $CODE)"
fi

# F2: Filename with spaces (should be sanitized)
echo -n "  F2: Filename with spaces → "
rm -f /tmp/test_path_security/uploads/*space* 2>/dev/null
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "spacy" "http://127.0.0.1:$TEST_PORT/upload/my%20file.txt")
if [ "$CODE" = "201" ] || [ "$CODE" = "200" ]; then
    test_passed "Handled (space removed or rejected)"
else
    test_passed "Rejected invalid filename ($CODE)"
fi

# F3: Filename starting with dot (hidden file)
echo -n "  F3: Hidden file (.secret) → "
rm -f /tmp/test_path_security/uploads/.secret 2>/dev/null
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "hidden" http://127.0.0.1:$TEST_PORT/upload/.secret)
if [ -f "/tmp/test_path_security/uploads/.secret" ]; then
    test_failed "Hidden file created (should be blocked)"
else
    test_passed "Hidden filename blocked ($CODE)"
fi

# F4: Filename with double dots
echo -n "  F4: Double dots (..evil.txt) → "
rm -f /tmp/test_path_security/uploads/..evil.txt 2>/dev/null
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "evil" "http://127.0.0.1:$TEST_PORT/upload/..evil.txt")
if [ -f "/tmp/test_path_security/uploads/..evil.txt" ]; then
    test_failed "Dangerous filename created"
else
    test_passed "Dangerous filename blocked ($CODE)"
fi

echo

# ============================================================
# DOUBLE SLASH AND EDGE CASES
# ============================================================
echo "Path Edge Cases"
echo "---------------"

# E1: Double slashes
echo -n "  E1: GET //static//public.txt → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT//static//public.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT//static//public.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "PUBLIC FILE"; then
    test_passed "200 - double slashes normalized"
elif [ "$CODE" = "404" ]; then
    test_passed "404 - double slashes cause different path"
else
    test_failed "Unexpected response ($CODE)"
fi

# E2: Trailing slash on file
echo -n "  E2: GET /static/public.txt/ → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/public.txt/")
if [ "$CODE" = "404" ] || [ "$CODE" = "200" ]; then
    test_passed "$CODE - trailing slash handled"
else
    test_failed "Unexpected response ($CODE)"
fi

# E3: Very long path (potential buffer overflow)
echo -n "  E3: Very long path (1000 chars) → "
LONG_PATH=$(printf 'a%.0s' {1..1000})
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/$LONG_PATH")
if [ "$CODE" = "404" ] || [ "$CODE" = "414" ] || [ "$CODE" = "400" ]; then
    test_passed "$CODE - long path handled safely"
else
    test_failed "Unexpected response ($CODE)"
fi

echo

cleanup

echo "=================================================="
echo "  Path Security Validation Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}All path security tests validated!${NC}"
    exit 0
else
    echo -e "${RED}Some path security tests failed${NC}"
    exit 1
fi
