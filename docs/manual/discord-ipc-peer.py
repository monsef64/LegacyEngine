"""Manual local protocol peer, not a Discord client or automated test target.
Usage: python3 discord-ipc-peer.py /absolute/scratch/directory
Run the native walkthrough separately with XDG_RUNTIME_DIR pointing there.
"""
import json
import pathlib
import socket
import struct
import sys

root = pathlib.Path(sys.argv[1])
root.mkdir(parents=True, exist_ok=True)
path = root / 'discord-ipc-0'
if path.exists():
    raise SystemExit('Refusing to replace an existing IPC socket')
server = socket.socket(socket.AF_UNIX)
server.bind(str(path))
server.listen(1)
print('Manual peer ready', flush=True)
try:
    connection, _ = server.accept()
    connection.settimeout(10)
    def exact(size):
        data = b''
        while len(data) < size:
            chunk = connection.recv(size-len(data))
            if not chunk:
                raise EOFError('IPC disconnected')
            data += chunk
        return data
    def receive():
        opcode, length = struct.unpack('<II', exact(8))
        if length > 65536:
            raise ValueError('Oversized frame')
        return opcode, exact(length)
    def send(opcode, payload):
        data = json.dumps(payload).encode()
        connection.sendall(struct.pack('<II', opcode, len(data)) + data)
    opcode, handshake = receive()
    print('Handshake:', opcode, handshake.decode(), flush=True)
    send(1, {'evt': 'READY', 'data': {}})
    opcode, activity = receive()
    request = json.loads(activity)
    print('Activity:', opcode, json.dumps(request), flush=True)
    (root / 'activity.json').write_text(json.dumps(request, indent=2))
    send(1, {'cmd': 'SET_ACTIVITY', 'evt': None, 'nonce': request['nonce'], 'data': {}})
    send(3, {'ping': 'manual'})
    opcode, pong = receive()
    print('Heartbeat reply:', opcode, pong.decode(), flush=True)
    try:
        receive()
    except EOFError:
        print('Disconnected cleanly on stop', flush=True)
    connection.close()
finally:
    server.close()
    path.unlink(missing_ok=True)
