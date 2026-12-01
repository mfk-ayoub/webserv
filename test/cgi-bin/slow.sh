#!/bin/bash
# CGI script that takes time (for timeout testing)

echo "Content-Type: text/plain"
echo ""

echo "Starting slow process..."
sleep 2
echo "Done!"
