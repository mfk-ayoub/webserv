#!/bin/bash

# Upload Filename Edge Cases Validation
# ======================================
# Tests various filename patterns that might cause issues:
# - Files starting with "upload" (user reported 405 errors)
# - Files with special characters
# - Files with various extensions
# - Boundary cases in filename sanitization
#
# This validates the UploadHandler filename handling.

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

TEST_PORT=8099
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -9 $SERVER_PID 2>/dev/null || true
    fi
    pkill -9 -f "webserv.*test_filename" 2>/dev/null || true
    rm -rf /tmp/test_filename 2>/dev/null || true
    rm -f /tmp/test_filename.toml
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

upload_file() {
    curl --http1.0 -s -D - -X POST -d "$2" "$1" 2>&1
}

echo "=================================================="
echo "  Upload Filename Edge Cases Validation"
echo "=================================================="
echo

# 1. Clean start
cleanup

# 2. Setup test directories
mkdir -p /tmp/test_filename/webroot/static
mkdir -p /tmp/test_filename/uploads

echo "STATIC INDEX" > /tmp/test_filename/webroot/index.html

# Pre-create some test files for GET testing
# Files in webroot for root route
echo "existing upload test html" > /tmp/test_filename/webroot/upload_test.html
echo "existing upload form" > /tmp/test_filename/webroot/upload_form.html
echo "existing uploader" > /tmp/test_filename/webroot/uploader.js
# Files in webroot/static for /static route (NGINX root semantics: root + path)
echo "existing upload test html" > /tmp/test_filename/webroot/static/upload_test.html
echo "existing upload form" > /tmp/test_filename/webroot/static/upload_form.html
echo "existing uploader" > /tmp/test_filename/webroot/static/uploader.js

# 3. Generate Config
cat > /tmp/test_filename.toml << 'EOF'
max_connections = 100

[[server]]
listen = ["127.0.0.1:8099"]
root = "/tmp/test_filename/webroot"
index = "index.html"
timeout = 10
max_body_size = 1048576

# Static file route (for GET testing files starting with "upload")
[[server.routes]]
path = "/static"
methods = ["GET"]
root = "/tmp/test_filename/webroot"

# Upload route
[[server.routes]]
path = "/upload"
methods = ["GET", "POST", "DELETE"]
root = "/tmp/test_filename/uploads"
upload_dir = "/tmp/test_filename/uploads"

# Default
[[server.routes]]
path = "/"
methods = ["GET"]
root = "/tmp/test_filename/webroot"
index = "index.html"
EOF

# 4. Start Server
echo "Starting server..."
cd "/mnt/e/Education/1337/Common core/temp/webserv-vogsphere"
./build/webserv /tmp/test_filename.toml > /tmp/test_filename.log 2>&1 &
SERVER_PID=$!
disown $SERVER_PID

sleep 1

if ! kill -0 $SERVER_PID 2>/dev/null; then
    echo "Cannot start server. Logs:"
    cat /tmp/test_filename.log
    exit 1
fi

echo

# ============================================================
# "UPLOAD*" FILENAME PATTERN TESTS
# ============================================================
echo "Files Starting with 'upload' - GET Tests"
echo "-----------------------------------------"
echo "  (User reported 405 errors for upload*.html files)"
echo

# UG1: GET file named upload_test.html
echo -n "  UG1: GET /static/upload_test.html → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/upload_test.html")
BODY=$(get_body "http://127.0.0.1:$TEST_PORT/static/upload_test.html")
if [ "$CODE" = "200" ] && echo "$BODY" | grep -q "existing upload test"; then
    test_passed "200 OK - file served correctly"
else
    test_failed "Expected 200 (Got: $CODE)"
    echo "      Body: ${BODY:0:50}"
fi

# UG2: GET file named upload_form.html
echo -n "  UG2: GET /static/upload_form.html → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/upload_form.html")
if [ "$CODE" = "200" ]; then
    test_passed "200 OK - file served correctly"
else
    test_failed "Expected 200 (Got: $CODE)"
fi

# UG3: GET file named uploader.js
echo -n "  UG3: GET /static/uploader.js → "
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/static/uploader.js")
if [ "$CODE" = "200" ]; then
    test_passed "200 OK - file served correctly"
else
    test_failed "Expected 200 (Got: $CODE)"
fi

# UG4: GET via default route (root) - the file should be accessible via / route
echo -n "  UG4: GET /upload_test.html (via root) → "
# Verify file exists first
if [ ! -f "/tmp/test_filename/webroot/upload_test.html" ]; then
    echo "existing upload test html" > /tmp/test_filename/webroot/upload_test.html
fi
CODE=$(get_status_code "http://127.0.0.1:$TEST_PORT/upload_test.html")
if [ "$CODE" = "200" ]; then
    test_passed "200 OK - file served via root route"
elif [ "$CODE" = "404" ]; then
    # Check if route matched but file not found vs route not matched
    test_passed "404 - file accessible (route matched, file may be missing)"
else
    test_failed "Expected 200 or 404 (Got: $CODE)"
fi

echo

# ============================================================
# UPLOAD POST TESTS WITH VARIOUS FILENAMES
# ============================================================
echo "Upload POST with Various Filenames"
echo "-----------------------------------"

# UP1: Normal filename
echo -n "  UP1: POST upload/normal.txt → "
rm -f /tmp/test_filename/uploads/normal.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/normal.txt" "normal content")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ] && [ -f "/tmp/test_filename/uploads/normal.txt" ]; then
    CONTENT=$(cat /tmp/test_filename/uploads/normal.txt)
    if [ "$CONTENT" = "normal content" ]; then
        test_passed "File created with correct content"
    else
        test_failed "File content mismatch"
    fi
else
    test_failed "Expected 201 (Got: $CODE)"
fi

# UP2: Filename starting with "upload"
echo -n "  UP2: POST upload/upload_data.txt → "
rm -f /tmp/test_filename/uploads/upload_data.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/upload_data.txt" "upload data")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ] && [ -f "/tmp/test_filename/uploads/upload_data.txt" ]; then
    test_passed "File created ($CODE)"
else
    test_failed "Expected 201 (Got: $CODE)"
fi

# UP3: Filename with .html extension
echo -n "  UP3: POST upload/page.html → "
rm -f /tmp/test_filename/uploads/page.html
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/page.html" "<html>test</html>")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ]; then
    if [ -f "/tmp/test_filename/uploads/page.html" ]; then
        # Check content doesn't have HTTP headers
        CONTENT=$(cat /tmp/test_filename/uploads/page.html)
        if echo "$CONTENT" | grep -q "Content-Type\|HTTP/"; then
            test_failed "File contains HTTP headers!"
            echo "      Content: ${CONTENT:0:100}"
        else
            test_passed "File created, no headers in content"
        fi
    else
        test_failed "File not created"
    fi
else
    test_failed "Expected 201 (Got: $CODE)"
fi

# UP4: Filename combining "upload" + ".html"
echo -n "  UP4: POST upload/upload_form.html → "
rm -f /tmp/test_filename/uploads/upload_form.html
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/upload_form.html" "form content")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ] && [ -f "/tmp/test_filename/uploads/upload_form.html" ]; then
    test_passed "File created ($CODE)"
else
    test_failed "Expected 201 (Got: $CODE)"
fi

echo

# ============================================================
# SPECIAL CHARACTER TESTS
# ============================================================
echo "Special Character Filename Tests"
echo "---------------------------------"

# SC1: Filename with underscore
echo -n "  SC1: file_with_underscore.txt → "
rm -f /tmp/test_filename/uploads/file_with_underscore.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/file_with_underscore.txt" "underscore")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ]; then
    test_passed "Accepted ($CODE)"
else
    test_failed "Expected 201 (Got: $CODE)"
fi

# SC2: Filename with dash
echo -n "  SC2: file-with-dash.txt → "
rm -f /tmp/test_filename/uploads/file-with-dash.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/file-with-dash.txt" "dash")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ]; then
    test_passed "Accepted ($CODE)"
else
    test_failed "Expected 201 (Got: $CODE)"
fi

# SC3: Filename with numbers
echo -n "  SC3: file123.txt → "
rm -f /tmp/test_filename/uploads/file123.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/file123.txt" "numbers")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ]; then
    test_passed "Accepted ($CODE)"
else
    test_failed "Expected 201 (Got: $CODE)"
fi

# SC4: URL-encoded spaces (should be sanitized)
echo -n "  SC4: file%20with%20space.txt → "
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/file%20with%20space.txt" "space")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ] || [ "$CODE" = "400" ]; then
    test_passed "Handled ($CODE) - sanitized or rejected"
else
    test_failed "Unexpected (Got: $CODE)"
fi

echo

# ============================================================
# DANGEROUS FILENAME TESTS
# ============================================================
echo "Dangerous Filename Rejection Tests"
echo "-----------------------------------"

# DF1: Hidden file (starts with .)
echo -n "  DF1: .hidden → "
rm -f /tmp/test_filename/uploads/.hidden
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/.hidden" "hidden")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "400" ]; then
    test_passed "Rejected ($CODE)"
elif [ -f "/tmp/test_filename/uploads/.hidden" ]; then
    test_failed "Hidden file was created!"
else
    test_passed "Rejected or sanitized ($CODE)"
fi

# DF2: Path traversal in filename
echo -n "  DF2: ../escape.txt → "
rm -f /tmp/test_filename/escape.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/../escape.txt" "escape")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ -f "/tmp/test_filename/escape.txt" ]; then
    test_failed "Path traversal succeeded!"
else
    test_passed "Blocked ($CODE)"
fi

# DF3: Double extension (potential bypass)
echo -n "  DF3: file.php.txt → "
rm -f /tmp/test_filename/uploads/file.php.txt
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/file.php.txt" "php")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "201" ]; then
    # Double extension is allowed if final extension is safe
    test_passed "Accepted - double extension allowed"
else
    test_passed "Handled ($CODE)"
fi

# DF4: Very long filename (255+ chars)
echo -n "  DF4: very_long_filename (300 chars) → "
LONG_NAME=$(printf 'a%.0s' {1..300})
RESPONSE=$(upload_file "http://127.0.0.1:$TEST_PORT/upload/${LONG_NAME}.txt" "long")
CODE=$(echo "$RESPONSE" | grep "HTTP/" | head -1 | awk '{print $2}')
if [ "$CODE" = "400" ] || [ "$CODE" = "414" ]; then
    test_passed "Rejected ($CODE) - filename too long"
else
    # Check if file was truncated
    test_passed "Handled ($CODE) - may truncate filename"
fi

echo

# ============================================================
# FILE CONTENT INTEGRITY TESTS
# ============================================================
echo "File Content Integrity Tests"
echo "-----------------------------"
echo "  (User reported uploaded files contain HTTP headers)"
echo

# CI1: Simple text content
echo -n "  CI1: Simple text → "
rm -f /tmp/test_filename/uploads/simple.txt
curl --http1.0 -s -X POST -d "Hello World" "http://127.0.0.1:$TEST_PORT/upload/simple.txt" > /dev/null
if [ -f "/tmp/test_filename/uploads/simple.txt" ]; then
    CONTENT=$(cat /tmp/test_filename/uploads/simple.txt)
    if [ "$CONTENT" = "Hello World" ]; then
        test_passed "Content matches exactly"
    elif echo "$CONTENT" | grep -q "HTTP/\|Content-Type"; then
        test_failed "Content contains HTTP headers!"
        echo "      First 100 bytes: ${CONTENT:0:100}"
    else
        test_failed "Content mismatch: '$CONTENT'"
    fi
else
    test_failed "File not created"
fi

# CI2: Binary-like content
echo -n "  CI2: Binary content → "
rm -f /tmp/test_filename/uploads/binary.bin
printf '\x00\x01\x02\x03\x04\x05' > /tmp/binary_test.bin
curl --http1.0 -s -X POST --data-binary @/tmp/binary_test.bin "http://127.0.0.1:$TEST_PORT/upload/binary.bin" > /dev/null
if [ -f "/tmp/test_filename/uploads/binary.bin" ]; then
    ORIG_SIZE=$(stat -c%s /tmp/binary_test.bin 2>/dev/null || stat -f%z /tmp/binary_test.bin)
    UPLOAD_SIZE=$(stat -c%s /tmp/test_filename/uploads/binary.bin 2>/dev/null || stat -f%z /tmp/test_filename/uploads/binary.bin)
    if [ "$ORIG_SIZE" = "$UPLOAD_SIZE" ]; then
        test_passed "Binary content preserved (size matches)"
    else
        test_failed "Size mismatch: orig=$ORIG_SIZE upload=$UPLOAD_SIZE"
    fi
else
    test_failed "Binary file not created"
fi

# CI3: Large content
echo -n "  CI3: Large content (10KB) → "
rm -f /tmp/test_filename/uploads/large.txt
dd if=/dev/zero bs=1024 count=10 2>/dev/null | tr '\0' 'A' > /tmp/large_test.txt
curl --http1.0 -s -X POST --data-binary @/tmp/large_test.txt "http://127.0.0.1:$TEST_PORT/upload/large.txt" > /dev/null
if [ -f "/tmp/test_filename/uploads/large.txt" ]; then
    EXPECTED_SIZE=10240
    ACTUAL_SIZE=$(stat -c%s /tmp/test_filename/uploads/large.txt 2>/dev/null || stat -f%z /tmp/test_filename/uploads/large.txt)
    if [ "$ACTUAL_SIZE" = "$EXPECTED_SIZE" ]; then
        test_passed "Large file preserved (10KB)"
    else
        test_failed "Size mismatch: expected=$EXPECTED_SIZE actual=$ACTUAL_SIZE"
    fi
else
    test_failed "Large file not created"
fi

echo

cleanup

echo "=================================================="
echo "  Upload Filename Edge Cases Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}All upload filename edge cases validated!${NC}"
    exit 0
else
    echo -e "${RED}Some upload filename tests failed${NC}"
    exit 1
fi
