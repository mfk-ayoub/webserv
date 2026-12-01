#!/bin/bash
#
# CGI Cookie Demo (Bash version)
# Demonstrates cookie handling in a shell script CGI
#
# Test with:
#   curl http://localhost:8080/cgi-bin/cookie.sh
#   curl -b "user=test; session=123" http://localhost:8080/cgi-bin/cookie.sh
#

echo "Content-Type: text/html"
echo "Set-Cookie: visited=yes; Path=/; Max-Age=86400"
echo ""

cat << 'HTML'
<!DOCTYPE html>
<html>
<head><title>Bash Cookie Demo</title></head>
<body>
<h1>Bash CGI Cookie Demo</h1>

<h2>Received Cookies</h2>
<pre>
HTML

if [ -n "$HTTP_COOKIE" ]; then
    echo "HTTP_COOKIE=$HTTP_COOKIE"
    echo ""
    echo "Parsed cookies:"
    echo "$HTTP_COOKIE" | tr '; ' '\n' | while read cookie; do
        if [ -n "$cookie" ]; then
            echo "  $cookie"
        fi
    done
else
    echo "(no cookies received)"
fi

cat << 'HTML'
</pre>

<h2>Set-Cookie Header Sent</h2>
<code>Set-Cookie: visited=yes; Path=/; Max-Age=86400</code>

<h2>CGI Environment</h2>
<pre>
HTML

echo "REQUEST_METHOD=$REQUEST_METHOD"
echo "QUERY_STRING=$QUERY_STRING"
echo "CONTENT_TYPE=$CONTENT_TYPE"
echo "CONTENT_LENGTH=$CONTENT_LENGTH"
echo "SCRIPT_NAME=$SCRIPT_NAME"
echo "PATH_INFO=$PATH_INFO"
echo "SERVER_NAME=$SERVER_NAME"
echo "SERVER_PORT=$SERVER_PORT"
echo "REMOTE_ADDR=$REMOTE_ADDR"

cat << 'HTML'
</pre>
</body>
</html>
HTML
