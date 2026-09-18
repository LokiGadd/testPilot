# testPilot

testPilot is a small, native Windows API client for sending HTTP requests and
inspecting responses. It is designed to be distributed as one executable, so
the end user does not need Node.js, npm, Electron, Axios, curl, or any other
runtime dependency installed.

## Current MVP

- GET, POST, PUT, PATCH, DELETE, HEAD, and OPTIONS requests
- HTTPS through Windows Schannel and WinHTTP
- Custom request headers and UTF-8 request bodies
- Response status, headers, and body
- Non-blocking requests so the window remains responsive
- Resizable native Windows interface

## Build and Run on Windows

### Prerequisites

The development machine needs:

- Windows 10 or newer
- MSYS2 MinGW-w64 UCRT64
- `g++` and `windres` available in the terminal

The application itself does not need Node.js, npm, Electron, MSYS2, or a C++
compiler after it has been built.

### Build

Open an MSYS2 UCRT64 terminal and move to the project folder:

```bash
cd /c/Users/lokes/BuildYourOwn/testPilot
```

Compile the icon resource and native application:

```bash
windres testPilot.rc -O coff -o testPilot-res.o
g++ -std=c++17 -O2 -municode -mwindows testPilot.cpp testPilot-res.o -lwinhttp -o testPilot.exe
```

### Run

From the same terminal, start the application:

```bash
./testPilot.exe
```

You can also double-click `testPilot.exe` in File Explorer. Enter a URL, choose
an HTTP method, optionally add headers or a request body, and select **Send**.
The response status, headers, and body appear in the response panel.

### Distribute

Copy `testPilot.exe` to another supported Windows machine and run it directly.
The executable includes the application icon and uses WinHTTP, which is built
into Windows. No project files or development tools need to be installed on
the target machine.

## Project direction

The original Electron files are kept as development history, but they are not
required by the native application. The implementation entry point is
`testPilot.cpp`. Collections, saved history, environments, authentication
helpers, and import/export are the next product layers to add on top of this
working request surface.
