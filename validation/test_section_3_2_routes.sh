#!/bin/bash

# Section 3.2: Route Configuration
# Tests Section 3.2 of subject_v23_validation_checklist.md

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
    rm -f /tmp/test_route_*.toml /tmp/server_route.log
    rm -rf /tmp/webserv_route_test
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
    
    ./build/webserv "$config" > /tmp/server_route.log 2>&1 &
    SERVER_PID=$!
    disown $SERVER_PID
    sleep 0.5
    
    if ! kill -0 $SERVER_PID 2>/dev/null; then
        return 1
    fi
    return 0
}

# Helper to extract status line safely
get_status() {
    echo "$1" | grep "HTTP/" | head -n 1 | tr -d '\r'
}

echo "=================================================="
echo "  Section 3.2: Route Configuration "
echo "=================================================="
echo

# Setup common test directories
mkdir -p /tmp/webserv_route_test/files
mkdir -p /tmp/webserv_route_test/files/alias
echo "I am in the root" > /tmp/webserv_route_test/root_file.txt
echo "I am special" > /tmp/webserv_route_test/files/alias/special.txt
echo "Listing item 1" > /tmp/webserv_route_test/files/item1.txt
echo "<h1>Index Page</h1>" > /tmp/webserv_route_test/files/index.html

# 1. Method Restriction Test
echo -n "  Method restriction (Allow GET, Block DELETE)... "
cat > /tmp/test_route_methods.toml << EOF
[[server]]
listen = ["127.0.0.1:8090"]
root = "/tmp/webserv_route_test"
    [[server.routes]]
    path = "/"
    methods = ["GET", "POST"] # DELETE is missing
    root = "/tmp/webserv_route_test"
EOF

if start_server_safe "/tmp/test_route_methods.toml"; then
    # Test Allowed Method
    RESP_GET=$(timeout 2 curl -s -o /dev/null -w "%{http_code}" http://127.0.0.1:8090/root_file.txt)
    # Test Forbidden Method
    RESP_DEL=$(timeout 2 curl -s -X DELETE -o /dev/null -w "%{http_code}" http://127.0.0.1:8090/root_file.txt)
    
    if [ "$RESP_GET" == "200" ] && [ "$RESP_DEL" == "405" ]; then
        test_passed "Methods enforced (GET:200, DELETE:405)"
    else
        test_failed "Method check failed (GET:$RESP_GET, DELETE:$RESP_DEL - Expected 200/405)"
    fi
else
    test_failed "Method config rejected"
fi

# 2. HTTP Redirection (301)
echo -n "  301 Redirect... "
cat > /tmp/test_route_redirect301.toml << EOF
[[server]]
listen = ["127.0.0.1:8091"]
root = "/tmp/webserv_route_test"
    [[server.routes]]
    path = "/old"
    return = "301 /new-location"
EOF

if start_server_safe "/tmp/test_route_redirect301.toml"; then
    # -I fetches headers
    RESPONSE=$(timeout 2 curl -s -I http://127.0.0.1:8091/old)
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] 301"; then
        if echo "$RESPONSE" | grep -qi "Location:.*new-location"; then
            test_passed "301 Redirect works"
        else
            test_failed "301 Status correct but Location header missing"
        fi
    else
        test_failed "301 Redirect failed (Got: $(get_status "$RESPONSE"))"
    fi
else
    test_failed "301 Config rejected"
fi

# 3. HTTP Redirection (302)
echo -n "  302 Redirect... "
cat > /tmp/test_route_redirect302.toml << EOF
[[server]]
listen = ["127.0.0.1:8092"]
root = "/tmp/webserv_route_test"
    [[server.routes]]
    path = "/temp"
    return = "302 /temp-location"
EOF

if start_server_safe "/tmp/test_route_redirect302.toml"; then
    RESPONSE=$(timeout 2 curl -s -I http://127.0.0.1:8092/temp)
    if echo "$RESPONSE" | grep -q "HTTP/1.[01] 302"; then
        test_passed "302 Redirect works"
    else
        test_failed "302 Redirect failed (Got: $(get_status "$RESPONSE"))"
    fi
else
    test_failed "302 Config rejected"
fi

# 4. Root Directory per Route
echo -n "  Root directory per route... "
cat > /tmp/test_route_root.toml << EOF
[[server]]
listen = ["127.0.0.1:8093"]
    [[server.routes]]
    path = "/alias"
    root = "/tmp/webserv_route_test/files"
EOF

if start_server_safe "/tmp/test_route_root.toml"; then
    # NGINX root semantics: /alias/special.txt maps to root + /alias/special.txt
    # = /tmp/webserv_route_test/files/alias/special.txt
    RESPONSE=$(timeout 2 curl -s http://127.0.0.1:8093/alias/special.txt)
    if [ "$RESPONSE" == "I am special" ]; then
        test_passed "Route root remapping works"
    else
        test_failed "Route root failed (Content mismatch or 404)"
    fi
else
    test_failed "Root config rejected"
fi

# 5. Directory Listing (Autoindex)
echo -n "  Autoindex (Directory Listing)... "
cat > /tmp/test_route_autoindex.toml << EOF
[[server]]
listen = ["127.0.0.1:8094"]
    [[server.routes]]
    path = "/"
    root = "/tmp/webserv_route_test/files"
    autoindex = true
    index = "non_existent_index.html" # Ensure index doesn't hide listing
EOF

if start_server_safe "/tmp/test_route_autoindex.toml"; then
    RESPONSE=$(timeout 2 curl -s http://127.0.0.1:8094/)
    if echo "$RESPONSE" | grep -q "item1.txt"; then
        test_passed "Autoindex lists files"
    else
        test_failed "Autoindex failed (File list missing)"
    fi
else
    test_failed "Autoindex config rejected"
fi

# 6. Default Index File
echo -n "  Default Index File... "
cat > /tmp/test_route_index.toml << EOF
[[server]]
listen = ["127.0.0.1:8095"]
    [[server.routes]]
    path = "/"
    root = "/tmp/webserv_route_test/files"
    index = "index.html"
EOF

if start_server_safe "/tmp/test_route_index.toml"; then
    RESPONSE=$(timeout 2 curl -s http://127.0.0.1:8095/)
    if echo "$RESPONSE" | grep -q "Index Page"; then
        test_passed "Index file served automatically"
    else
        test_failed "Index file not served"
    fi
else
    test_failed "Index config rejected"
fi

# 7. File Upload Location
echo -n "  Upload Location... "
mkdir -p /tmp/webserv_route_test/custom_upload_dir
cat > /tmp/test_route_upload.toml << EOF
[[server]]
listen = ["127.0.0.1:8096"]
    [[server.routes]]
    path = "/upload"
    methods = ["POST"]
    root = "/tmp/webserv_route_test"
    upload_path = "/tmp/webserv_route_test/custom_upload_dir"
EOF

if start_server_safe "/tmp/test_route_upload.toml"; then
    RESPONSE=$(timeout 2 curl -s -X POST -d "data" http://127.0.0.1:8096/upload/test.txt)
    if [ -f "/tmp/webserv_route_test/custom_upload_dir/test.txt" ]; then
        test_passed "Upload saved to configured location"
    else
        test_failed "Upload failed (File not found in custom dir)"
    fi
else
    test_failed "Upload config rejected"
fi

echo

cleanup

echo "=================================================="
echo "  Section 3.2 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 3.2 validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 3.2 has failures${NC}"
    exit 1
fi