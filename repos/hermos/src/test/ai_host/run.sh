#!/bin/sh
# run.sh [online]: needs libcurl for the host
cd "$(dirname "$0")" && g++ -std=c++20 -w -Istub -I../../../include -I../../app/mykee_router/vendor test.cc -o /tmp/ai_host -lcurl && /tmp/ai_host $1
