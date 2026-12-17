# Project Rules & Constraints

## Tech Stack
- Pure C++17 using the system `libcpp-httplib-dev` package (`#include <httplib.h>`).
- Keep all application logic inside `main.cpp` unless explicitly asked to split files.

## Build & Verification Rules
- **Compile ONLY with:** `g++ -std=c++17 -g -O2 main.cpp -pthread -lcpp-httplib -o rpi_monitor`
- **NEVER use Python**, Node.js, or external scripts to test, parse, or run anything.
- **NEVER start or run** `./rpi_monitor` in the background or foreground—only compile it. I will run and test the server manually.
- If you need to verify syntax or types, only run the `g++` compile command above.
