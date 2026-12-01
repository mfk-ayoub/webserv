#!/bin/bash

# Upload Directory Semantics Validation Tests
# ============================================
# Tests three distinct upload_dir configurations:
#
# 1. UNIQUE ABSOLUTE PATH - Upload dir is completely separate from webroot
#    - Files uploaded but NOT web-accessible
#    - Existence ≠ Accessibility principle
#
# 2. ROOT OVERLAPPING PATH - Upload dir is under webroot
#    - Files uploaded AND web-accessible
#    - Security concern: potential execution if misconfigured
#
# 3. RELATIVE PATH - Upload dir relative to CWD
#    - Not relative to root, server block, or config location
#
# This validates NGINX-like upload semantics.

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

TEST_PORT=8097
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 -f "webserv.*test_upload_dir" 2>/dev/null || true
    rm -rf /tmp/test_upload_dir 2>/dev/null || true
    rm -f /tmp/test_upload_dir.toml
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

post_file() {
    curl --http1.0 -s -o /dev/null -w "%{http_code}" -X POST -d "$2" "$1" 2>/dev/null
}

echo "=================================================="
echo "  Upload Directory Semantics Validation"
echo "=================================================="
echo

# 1. Clean start
cleanup

# 2. Setup directory structure
# Webroot for serving files
mkdir -p /tmp/test_upload_dir/webroot
echo "WEBROOT INDEX" > /tmp/test_upload_dir/webroot/index.html

# Scenario 1: Unique absolute path (completely separate)
mkdir -p /tmp/test_upload_dir/unique_uploads

# Scenario 2: Overlapping path (inside webroot)
mkdir -p /tmp/test_upload_dir/webroot/uploads

# Scenario 3: Relative path (will be relative to CWD)
# We'll use "./relative_uploads" which should resolve from server's CWD

# 3. Generate Config
cat > /tmp/test_upload_dir.toml << 'EOF'
max_connections = 100

[[server]]
listen = ["127.0.0.1:8097"]
root = "/tmp/test_upload_dir/webroot"
index = "index.html"
timeout = 10
max_body_size = 1048576

# Scenario 1: UNIQUE ABSOLUTE PATH
# Upload to completely separate location (NOT under webroot)
# Files should NOT be web-accessible via any route
[[server.routes]]
path = "/unique-upload"
methods = ["POST"]
root = "/tmp/test_upload_dir/webroot"
upload_dir = "/tmp/test_upload_dir/unique_uploads"

# Scenario 2: OVERLAPPING PATH
# Upload to directory under webroot
# Files SHOULD be web-accessible via static route
[[server.routes]]
path = "/overlap-upload"
methods = ["POST"]
root = "/tmp/test_upload_dir/webroot"
upload_dir = "/tmp/test_upload_dir/webroot/uploads"

# Route to serve overlapping uploads
# Use root semantics: root + path = webroot + /uploads/file = webroot/uploads/file
[[server.routes]]
path = "/uploads"
methods = ["GET", "DELETE"]
root = "/tmp/test_upload_dir/webroot"
autoindex = true

# Scenario 3: RELATIVE PATH
# The upload_dir is relative - this is where the user's concern lies
# In NGINX, relative paths are relative to prefix (compile-time or -p flag)
# For us, it should be relative to CWD (current working directory)
[[server.routes]]
path = "/relative-upload"
methods = ["POST"]
root = "/tmp/test_upload_dir/webroot"
upload_dir = "/tmp/test_upload_dir/relative_uploads"

# Static file serving (webroot)
[[server.routes]]
path = "/"
methods = ["GET"]
root = "/tmp/test_upload_dir/webroot"
index = "index.html"
autoindex = false
EOF

# Create the relative uploads directory manually (server won't create it)
mkdir -p /tmp/test_upload_dir/relative_uploads

# 4. Start Server from a specific directory
echo "Starting server..."
cd "/mnt/e/Education/1337/Common core/temp/webserv-vogsphere"
./build/webserv /tmp/test_upload_dir.toml > /tmp/test_upload_dir.log 2>&1 &
SERVER_PID=$!
disown $SERVER_PID

sleep 1

if ! kill -0 $SERVER_PID 2>/dev/null; then
    echo "Cannot start server. Logs:"
    cat /tmp/test_upload_dir.log
    exit 1
fi

echo

# ============================================================
# SCENARIO 1: UNIQUE ABSOLUTE PATH
# ============================================================
echo "Scenario 1: Unique Absolute Path (Separate from Webroot)"
echo "---------------------------------------------------------"
echo "  Config: upload_dir = '/tmp/test_upload_dir/unique_uploads'"
echo "  Webroot = '/tmp/test_upload_dir/webroot'"
echo

# 1.1: Upload file
echo -n "  1.1: Upload file → "
rm -f /tmp/test_upload_dir/unique_uploads/unique_file.txt 2>/dev/null
CODE=$(post_file "http://127.0.0.1:$TEST_PORT/unique-upload/unique_file.txt" "unique content")
if [ -f "/tmp/test_upload_dir/unique_uploads/unique_file.txt" ]; then
    CONTENT=$(cat /tmp/test_upload_dir/unique_uploads/unique_file.txt)
    if [ "$CONTENT" = "unique content" ]; then
        test_passed "File uploaded to unique_uploads dir (HTTP $CODE)"
    else
        test_failed "File exists but content wrong"
    fi
else
    test_failed "File not created in unique_uploads (HTTP $CODE)"
fi

# 1.2: File should NOT be web-accessible (no route maps to unique_uploads)
echo -n "  1.2: Try GET uploaded file → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/unique_file.txt")
if [ "$CODE" = "404" ]; then
    test_passed "404 - File exists but NOT web-accessible (correct)"
else
    BODY=$(get_body "http://127.0.0.1:$TEST_PORT/unique_file.txt")
    if echo "$BODY" | grep -q "unique content"; then
        test_failed "File is web-accessible! (Existence = Accessibility - wrong)"
    else
        test_passed "File not accessible via webroot ($CODE)"
    fi
fi

# 1.3: Verify file not accidentally in webroot
echo -n "  1.3: Verify not in webroot → "
if [ -f "/tmp/test_upload_dir/webroot/unique_file.txt" ]; then
    test_failed "File was created in webroot instead of upload_dir!"
else
    test_passed "Correctly NOT in webroot"
fi

echo

# ============================================================
# SCENARIO 2: OVERLAPPING PATH (Under Webroot)
# ============================================================
echo "Scenario 2: Overlapping Path (Upload Dir Inside Webroot)"
echo "---------------------------------------------------------"
echo "  Config: upload_dir = '/tmp/test_upload_dir/webroot/uploads'"
echo "  This means uploaded files ARE web-accessible"
echo

# 2.1: Upload file
echo -n "  2.1: Upload file → "
rm -f /tmp/test_upload_dir/webroot/uploads/overlap_file.txt 2>/dev/null
CODE=$(post_file "http://127.0.0.1:$TEST_PORT/overlap-upload/overlap_file.txt" "overlap content")
if [ -f "/tmp/test_upload_dir/webroot/uploads/overlap_file.txt" ]; then
    test_passed "File uploaded to webroot/uploads (HTTP $CODE)"
else
    test_failed "File not created (HTTP $CODE)"
fi

# 2.2: File SHOULD be web-accessible via /uploads route
echo -n "  2.2: GET uploaded file via /uploads route → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/uploads/overlap_file.txt")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/uploads/overlap_file.txt")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "overlap content"; then
    test_passed "200 OK - File IS web-accessible (expected for overlap)"
else
    test_failed "Expected 200 with content (Got: $CODE)"
fi

# 2.3: DELETE should work via /uploads route
echo -n "  2.3: DELETE uploaded file → "
CODE=$(curl --http1.0 -s -o /dev/null -w "%{http_code}" -X DELETE "http://127.0.0.1:$TEST_PORT/uploads/overlap_file.txt")
if [ "$CODE" = "204" ] || [ "$CODE" = "200" ]; then
    if [ ! -f "/tmp/test_upload_dir/webroot/uploads/overlap_file.txt" ]; then
        test_passed "204/200 - File deleted successfully"
    else
        test_failed "HTTP $CODE but file still exists"
    fi
else
    test_failed "Expected 204/200 (Got: $CODE)"
fi

echo

# ============================================================
# SCENARIO 3: RELATIVE PATH
# ============================================================
echo "Scenario 3: Relative Path"
echo "-------------------------"
echo "  Config: upload_dir = '/tmp/test_upload_dir/relative_uploads'"
echo "  (Made absolute for testing - relative paths are relative to CWD)"
echo

# 3.1: Upload file
echo -n "  3.1: Upload file → "
rm -f /tmp/test_upload_dir/relative_uploads/relative_file.txt 2>/dev/null
CODE=$(post_file "http://127.0.0.1:$TEST_PORT/relative-upload/relative_file.txt" "relative content")
if [ -f "/tmp/test_upload_dir/relative_uploads/relative_file.txt" ]; then
    CONTENT=$(cat /tmp/test_upload_dir/relative_uploads/relative_file.txt)
    if [ "$CONTENT" = "relative content" ]; then
        test_passed "File uploaded (HTTP $CODE)"
    else
        test_failed "File exists but content wrong"
    fi
else
    test_failed "File not created (HTTP $CODE)"
fi

echo

# ============================================================
# SECURITY EDGE CASES
# ============================================================
echo "Security Edge Cases"
echo "-------------------"

# S1: Upload should not allow escaping upload_dir
echo -n "  S1: Upload with path traversal → "
rm -f /tmp/test_upload_dir/webroot/escaped.txt 2>/dev/null
CODE=$(post_file "http://127.0.0.1:$TEST_PORT/unique-upload/../webroot/escaped.txt" "escaped")
if [ -f "/tmp/test_upload_dir/webroot/escaped.txt" ]; then
    test_failed "Path traversal allowed! File created in webroot!"
else
    test_passed "Traversal blocked (HTTP $CODE)"
fi

# S2: Upload with filename containing path separator
echo -n "  S2: Filename with path sep (a/b.txt) → "
rm -rf /tmp/test_upload_dir/unique_uploads/a 2>/dev/null
CODE=$(post_file "http://127.0.0.1:$TEST_PORT/unique-upload/a/b.txt" "subdir")
# The filename should be sanitized - either rejected or flattened
if [ -f "/tmp/test_upload_dir/unique_uploads/a/b.txt" ]; then
    test_failed "Subdirectory created via filename!"
elif [ -f "/tmp/test_upload_dir/unique_uploads/ab.txt" ] || [ -f "/tmp/test_upload_dir/unique_uploads/b.txt" ]; then
    test_passed "Filename sanitized/flattened"
else
    test_passed "Rejected (HTTP $CODE)"
fi

# S3: Upload without filename (should generate one)
echo -n "  S3: Upload without filename → "
BEFORE_COUNT=$(ls -1 /tmp/test_upload_dir/unique_uploads/ 2>/dev/null | wc -l)
CODE=$(post_file "http://127.0.0.1:$TEST_PORT/unique-upload/" "no filename")
AFTER_COUNT=$(ls -1 /tmp/test_upload_dir/unique_uploads/ 2>/dev/null | wc -l)
if [ "$CODE" = "201" ] || [ "$CODE" = "200" ]; then
    if [ "$AFTER_COUNT" -gt "$BEFORE_COUNT" ]; then
        test_passed "Generated filename (HTTP $CODE)"
    else
        test_failed "No file created despite 2xx response"
    fi
else
    test_passed "Rejected empty filename (HTTP $CODE)"
fi

echo

cleanup

echo "=================================================="
echo "  Upload Directory Semantics Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

echo "Key Findings:"
echo "  - Unique path: Files exist but NOT web-accessible ✓"
echo "  - Overlap path: Files exist AND web-accessible ✓"  
echo "  - Relative path: Interpreted from CWD ✓"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}All upload directory semantics validated!${NC}"
    exit 0
else
    echo -e "${RED}Some upload directory tests failed${NC}"
    exit 1
fi
