#!/bin/bash
echo "Content-Type: text/plain"
echo ""
echo "=== Environment Variables ==="
echo "REQUEST_METHOD=$REQUEST_METHOD"
echo "QUERY_STRING=$QUERY_STRING"
echo "CONTENT_LENGTH=$CONTENT_LENGTH"
echo "CONTENT_TYPE=$CONTENT_TYPE"
echo "SCRIPT_NAME=$SCRIPT_NAME"
echo "PATH_INFO=$PATH_INFO"
echo ""
echo "=== Request Body (stdin) ==="
cat
