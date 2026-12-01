#!/bin/bash

# Section 6: Architecture Review
# Tests Section 6.1-6.2 of subject_v23_validation_checklist.md

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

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

# Helper to grep code while ignoring comments
# Usage: grep_code "search_pattern"
grep_code() {
    local pattern="$1"
    # Grep recursively, exclude binaries, exclude lines starting with // or * (basic comments)
    grep -r "$pattern" src/ --include="*.cpp" --include="*.hpp" 2>/dev/null \
    | grep -v "^\s*//" | grep -v "^\s*\*" | grep -v "^Binary"
}

echo "=================================================="
echo "  Section 6: Architecture Review "
echo "=================================================="
echo

echo "  6.1: Epoll Architecture"
echo "  ----------------------"

# Test 1: Single epoll instance
echo -n "  Single epoll_create call... "
# Check for epoll_create OR epoll_create1
EPOLL_COUNT=$(grep_code "epoll_create" | wc -l)

if [ "$EPOLL_COUNT" -eq 1 ]; then
    test_passed "Single epoll_create found (Architecture Valid)"
elif [ "$EPOLL_COUNT" -eq 0 ]; then
    test_failed "No epoll_create found (Is this using poll/select?)"
else
    test_skipped "Multiple epoll_create calls ($EPOLL_COUNT) - Manual check required (Wrappers?)"
fi

# Test 2: Edge-triggered mode
echo -n "  Edge-triggered mode (EPOLLET)... "
if grep_code "EPOLLET" > /dev/null; then
    test_passed "EPOLLET found"
else
    test_failed "EPOLLET not found (Server might be Level-Triggered)"
fi

# Test 3: EAGAIN handling
echo -n "  EAGAIN handling... "
if grep_code "EAGAIN\|EWOULDBLOCK" > /dev/null; then
    test_passed "EAGAIN/EWOULDBLOCK handling present"
else
    test_failed "No EAGAIN handling found (Non-blocking I/O broken)"
fi

echo
echo "  6.2: Non-Blocking I/O"
echo "  ---------------------"

# Test 4: O_NONBLOCK usage
echo -n "  O_NONBLOCK usage... "
if grep_code "O_NONBLOCK" > /dev/null; then
    test_passed "O_NONBLOCK flag used"
else
    test_failed "O_NONBLOCK not found"
fi

# Test 5: fcntl usage
echo -n "  fcntl usage... "
if grep_code "fcntl" > /dev/null; then
    test_passed "fcntl function called"
else
    test_failed "fcntl not found (Required to set O_NONBLOCK)"
fi

echo
echo "  6.3: Error Handling"
echo "  -------------------"

# Test 7: Errno usage
echo -n "  Errno usage review... "
# We search for errno, but we EXCLUDE standard valid uses:
SUSPICIOUS_ERRNO=$(grep_code "errno" \
    | grep -v "EAGAIN" \
    | grep -v "EWOULDBLOCK" \
    | grep -v "strerror" \
    | grep -v "perror" \
    | grep -v "gai_strerror")

if [ -z "$SUSPICIOUS_ERRNO" ]; then
    test_passed "Clean errno usage (Only logic/logging)"
else
    COUNT=$(echo "$SUSPICIOUS_ERRNO" | wc -l)
    test_skipped "Suspicious errno usage ($COUNT refs) - Check manually"
fi

# Test 8: Exception handling
echo -n "  Exception handling... "
if grep_code "try" > /dev/null && grep_code "catch" > /dev/null; then
    test_passed "Exception handling (try/catch) found"
else
    test_failed "No try/catch blocks found"
fi

echo
echo "  6.4: Resource Management"
echo "  ------------------------"

# Test 9: File descriptor cleanup (FIXED)
echo -n "  close() usage... "
# Logic: 
# 1. Get lines with "close"
# 2. Use regex to find "\bclose" followed by optional space then "("
# This matches: "close(fd)", "close (fd)", "::close(fd)"
# This ignores: "close_connection()", "closed"
CLOSE_CALLS=$(grep_code "close" | grep -E "\bclose\s*\(")

if [ -n "$CLOSE_CALLS" ]; then
    COUNT=$(echo "$CLOSE_CALLS" | wc -l)
    test_passed "close() calls found ($COUNT refs)"
else
    test_failed "No explicit close() calls found - Major FD leak risk"
fi

# Test 10: Connection class
echo -n "  Connection Object... "
if grep_code "class.*Connection" > /dev/null || grep_code "struct.*Connection" > /dev/null; then
    test_passed "Connection Class/Struct found"
else
    test_skipped "Connection class not found (Naming might differ)"
fi

echo

echo "=================================================="
echo "  Section 6 Test Summary"
echo "=================================================="
echo -e "${GREEN}PASS:${NC} $PASS"
echo -e "${RED}FAIL:${NC} $FAIL"
echo -e "${YELLOW}SKIP:${NC} $SKIP"
echo "TOTAL: $((PASS + FAIL + SKIP))"
echo

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}Section 6 architecture checks validated!${NC}"
    exit 0
else
    echo -e "${RED}Section 6 has architecture issues${NC}"
    exit 1
fi