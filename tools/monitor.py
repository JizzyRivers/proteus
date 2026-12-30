"""SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

monitor.py IP MAIN.EXE CMD ...: for a console in debug mode. The monitor (xbdm) has the
network there, so a dev build cannot use tools/remote.py, n this goes through the monitor.
MAIN.EXE is the one make left next to the xbe: it has to be of the same build.

  put FILE PATH    copies a file, like E:\\PharosDev\\default.xbe (the monitors own drive letters)
  run PATH         starts it, when the build that runs there is done waking up the drives
  press KEYS       a,b,x,y,up,down,left,right,start,back,white,black  down*3 is three times
  shot FILE.png    the picture (needs pillow)
  wait SECONDS"""
import os
import socket
import struct
import sys
import time

KEYS = dict(a=0, b=1, x=2, y=3, back=4, start=6, white=9, black=10, up=11, down=12, left=13, right=14)
# where things are in the box of src/remote.c
QUEUE, PUT_IN, PICTURE, WANTED, BUSY = 8, 72, 80, 84, 88


def find_box(exe):
    data = open(exe, 'rb').read()
    at = data.index(b'PRREMOTE')
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    sections, optional = struct.unpack_from('<H', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 52)[0]
    for i in range(sections):
        address, size, begin = struct.unpack_from('<III', data, pe + 24 + optional + 40 * i + 12)
        if begin <= at < begin + size:
            return base + address + at - begin
    sys.exit('no box in ' + exe + ', is it a dev build?')


class Monitor:
    def __init__(self, ip):
        self.line = socket.create_connection((ip, 731), 15)
        self.words = self.line.makefile('rb')
        self.answer()

    def answer(self):
        return self.words.readline().decode('latin1').rstrip()

    def ask(self, command):
        self.line.sendall(command.encode('latin1') + b'\r\n')
        got = [self.answer()]
        if got[0][:3] == '202':
            while (more := self.answer()) != '.':
                got.append(more)
        return got

    def read(self, address, size):
        got = self.ask('getmem addr=%#x length=%#x' % (address, size))
        return bytes.fromhex(''.join(got[1:]).replace('?', '0'))

    def write(self, address, number):
        self.ask('setmem addr=%#x data=%s' % (address, struct.pack('<i', number).hex()))

    def put(self, name, path):
        size = os.path.getsize(name)
        got = self.ask('sendfile name="%s" length=%#x' % (path, size))[0]
        if got[:3] != '204':
            sys.exit(got)
        self.line.sendall(open(name, 'rb').read())
        print(self.answer())

    def number(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def press(self, box, keys):
        for key in keys.split(','):
            key, _, times = key.partition('*')
            for _ in range(int(times or 1)):
                at = self.number(box + PUT_IN)
                self.write(box + QUEUE + at % 16 * 4, KEYS[key])
                self.write(box + PUT_IN, at + 1)
                time.sleep(.25)

    def shot(self, box, name):
        from PIL import Image
        self.write(box + WANTED, 1)
        begin = time.time()
        while self.number(box + WANTED):
            if time.time() - begin > 10:
                sys.exit('it does not draw anything')
        at, data = self.number(box + PICTURE), b''
        while len(data) < 640 * 480 * 4:
            data += self.read(at + len(data), min(65536, 640 * 480 * 4 - len(data)))
        Image.frombuffer('RGB', (640, 480), data, 'raw', 'BGRX', 0, 1).save(name)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    ip, box, words = sys.argv[1], find_box(sys.argv[2]), sys.argv[3:]
    while words:
        what = words.pop(0)
        if what == 'wait':
            time.sleep(float(words.pop(0)))
            continue
        monitor = Monitor(ip)
        if what == 'put':
            name = words.pop(0)
            monitor.put(name, words.pop(0))
        elif what == 'run':
            begin = time.time()
            while monitor.read(box, 8) == b'PRREMOTE' and monitor.number(box + BUSY):
                if time.time() - begin > 60:
                    sys.exit('its drives r still not awake. is MAIN.EXE of the build that runs there?')
                time.sleep(.5)
            try:
                print(monitor.ask('magicboot title="%s" debug' % words.pop(0))[0])
            except ConnectionError:
                pass        # (it goes down that fast)
            continue
        elif monitor.read(box, 8) != b'PRREMOTE':
            sys.exit('something else is running there')
        elif what == 'press':
            monitor.press(box, words.pop(0))
        elif what == 'shot':
            monitor.shot(box, words.pop(0))
        else:
            sys.exit(__doc__)


main()
