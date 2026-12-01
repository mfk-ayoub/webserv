#!/bin/bash
#
# CGI POST Echo (Bash version)
# Reads request body from stdin and echoes it back
#
# Test with:
#   curl -X POST -d "Hello World" http://localhost:8080/cgi-bin/echo.sh
#   curl -X POST -H "Content-Type: application/json" -d '{"key":"value"}' http://localhost:8080/cgi-bin/echo.sh
#

echo "Content-Type: text/html"
echo ""

cat << 'HTML'
<!DOCTYPE html>
<html>
<head><title>POST Echo</title></head>
<body>
<h1>Bash CGI POST Echo</h1>

<h2>Request Details</h2>
<table border="1">
<tr><td>Method</td><td>
HTML
echo "$REQUEST_METHOD"
echo "</td></tr>"
echo "<tr><td>Content-Type</td><td>$CONTENT_TYPE</td></tr>"
echo "<tr><td>Content-Length</td><td>$CONTENT_LENGTH</td></tr>"
cat << 'HTML'
</table>

<h2>Request Body (stdin)</h2>
<pre style="background:#f0f0f0; padding:10px;">
HTML

# Read body from stdin (respecting Content-Length if set)
if [ -n "$CONTENT_LENGTH" ] && [ "$CONTENT_LENGTH" -gt 0 ] 2>/dev/null; then
    head -c "$CONTENT_LENGTH"
else
    cat
fi

cat << 'HTML'
</pre>

<h2>Test Commands</h2>
<pre>
# URL-encoded form:
curl -X POST -d "name=Alice&amp;age=30" http://localhost:8080/cgi-bin/echo.sh

# JSON data:
curl -X POST -H "Content-Type: application/json" -d '{"key":"value"}' http://localhost:8080/cgi-bin/echo.sh

# Plain text:
curl -X POST -d "Hello World" http://localhost:8080/cgi-bin/echo.sh
</pre>
</body>
</html>
HTML
