# Tests

End-to-end tests for TcpSocketPlugin. This folder is on GitHub only; it isn't part of the Fab package.

- `test_server.py`: a TCP server on `127.0.0.1` for the tests: echo (127.0.0.1 and ::1, port 47001), burst of glued messages plus 4 MB then close (47002), 8 MB sink (47003), length-prefixed Cyrillic string (47004).
- `TcpSocketTestCommandlet.h/.cpp`: the `TcpSocketTest` commandlet. It connects to the server and checks connect (IPv4, IPv6, host names), send, receive, disconnect, refused and invalid addresses, `Disconnect` while connecting, the `Message_Read*` functions and UTF-8 (Cyrillic) strings.

## Running

1. Put both commandlet files in a game module (copy or symlink them) and add `"TcpSocketPlugin"` to that module's dependencies in its `.Build.cs`. Build the editor.
2. Start the server: `python3 test_server.py`
3. Run the commandlet:
   ```
   UnrealEditor <Project>.uproject -run=TcpSocketTest -unattended -nullrhi -nosplash -stdout
   ```
   Every check prints a `TCPTEST PASS` or `TCPTEST FAIL` line. The last line is `TCPTEST DONE, <n> failures`.

Add `-Online` to also connect to `example.com:80` (needs internet: checks DNS resolution of a real domain).
