#!/bin/bash
echo "Content-Type: text/plain"
echo ""
echo "CGI POST Test"
echo "REQUEST_METHOD=${REQUEST_METHOD}"
echo "CONTENT_LENGTH=${CONTENT_LENGTH}"
echo "Body:"
cat
