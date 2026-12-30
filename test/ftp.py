#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""ftp.py HOST PORT [FOLDER]    goes at the ftp server of pharos, on a pc (test/ftp_pc.c) or on an xbox.
It only makes and deletes things in FOLDER (default /E/ftptest), that must not be there yet"""
import ftplib
import io
import os
import random
import socket
import sys
import threading
import time
import zlib

HOST, PORT = sys.argv[1], int(sys.argv[2])
BASE = sys.argv[3] if len(sys.argv) > 3 else '/E/ftptest'
bad = tests = 0


def check(what, good):
    global bad, tests
    tests += 1
    if not good:
        bad += 1
        print('WRONG:', what)


def login():
    f = ftplib.FTP()
    f.connect(HOST, PORT, 30)
    f.login('xbox', 'xbox')
    return f


def refused(f, command, code):
    try:
        got = f.sendcmd(command)
    except ftplib.Error as error:
        got = str(error)
    check('%s -> %s, not %s' % (command, code, got), got.startswith(code))


def get(f, name, rest=None):
    into = io.BytesIO()
    f.retrbinary('RETR ' + name, into.write, 65536, rest)
    return into.getvalue()


f = ftplib.FTP()
f.connect(HOST, PORT, 30)
refused(f, 'PWD', '530')
refused(f, 'USER xbox', '331')
refused(f, 'PASS wrong', '530')
f.login('xbox', 'xbox')
drives = f.nlst('/')
check('drives %s' % drives, 'E' in drives and all(len(d) == 1 for d in drives))
f.mkd(BASE)
f.cwd(BASE)
check('pwd', f.pwd() == BASE)
data = random.Random(1).randbytes(700001)
for size in (0, 1, 4095, 4096, 4097, 131072, 131073, 700001):
    f.storbinary('STOR f%d.bin' % size, io.BytesIO(data[:size]))
    check('size %d' % size, f.size('f%d.bin' % size) == size)
    check('content %d' % size, get(f, 'f%d.bin' % size) == data[:size])
    check('crc %d' % size, int(f.sendcmd('XCRC f%d.bin' % size)[4:], 16) == zlib.crc32(data[:size]))
# going on: from the middle, both ways, on a sector and off it
for at in (4096, 5000, 700001):
    check('rest %d' % at, get(f, 'f700001.bin', at) == data[at:])
f.storbinary('STOR go.bin', io.BytesIO(data[:300000]))
f.storbinary('STOR go.bin', io.BytesIO(data[200000:]), rest=200000)
check('stor from rest', get(f, 'go.bin') == data)
f.storbinary('APPE go.bin', io.BytesIO(b'tail'))
check('appe', get(f, 'go.bin') == data + b'tail')
f.storbinary('STOR go.bin', io.BytesIO(b'short'))
check('a shorter one over it', get(f, 'go.bin') == b'short')
# lists
names = set(f.nlst())
check('nlst', names == {'go.bin'} | {'f%d.bin' % s for s in (0, 1, 4095, 4096, 4097, 131072, 131073, 700001)})
rows = []
f.retrlines('LIST -la', rows.append)
check('list', len(rows) == 9 and any(r.startswith('-rw') and ' 700001 ' in r and r.endswith(' f700001.bin') for r in rows))
facts = dict(f.mlsd())
check('mlsd', facts['f4097.bin']['size'] == '4097' and facts['f4097.bin']['type'] == 'file')
f.mkd('many')
f.cwd('many')
many = ['a file with a name that is quite long %02d' % i for i in range(60)]
for i, name in enumerate(many):
    f.storbinary('STOR ' + name[:42], io.BytesIO(b'x' * i))
check('60 names', sorted(f.nlst()) == sorted(n[:42] for n in many))
for name in many:
    f.delete(name[:42])
f.cwd('..')
f.rmd('many')
# every way to write a path
drive, rest = BASE[1], BASE[3:]
for path in (BASE + '/go.bin', '/%s:/%s/go.bin' % (drive, rest), '%s:\\%s\\go.bin' % (drive, rest.replace('/', '\\')), './x/../go.bin', '//%s//%s/go.bin' % (drive, rest)):
    check('path ' + path, get(f, path) == b'short')
f.cwd('../../../../../..')
check('no way out of /', f.pwd() == '/')
f.cwd(BASE)
# what it has to say no to
refused(f, 'STOR ' + 'n' * 43, '553')
refused(f, 'STOR a*b', '553')
refused(f, 'STOR /Q/x', '550')
refused(f, 'DELE /E', '553')
refused(f, 'RMD /', '553')
refused(f, 'DELE nothing', '550')
refused(f, 'CWD nothing', '550')
refused(f, 'RETR ' + BASE, '550')
refused(f, 'RNTO x', '503')
refused(f, 'WHAT', '502')
refused(f, 'PORT 1,2,3,4,200,1', '501')
# (windows itself cuts a line with a port this low when it goes out to somebody else)
if HOST == '127.0.0.1':
    refused(f, 'PORT 127,0,0,1,0,80', '501')
refused(f, 'SITE EXEC ' + BASE + '/go.bin', '550')
refused(f, 'X' * 700, '500')
refused(f, 'NOOP', '200')
if 'C' in drives:
    refused(f, 'STOR /C/pharos-test', '550')
    refused(f, 'MKD /C/pharos-test', '550')
# without a connection the old one stays
f.putcmd('STOR go.bin')
f.getline()
f.getline()
check('no connection, nothing lost', get(f, 'go.bin') == b'short')
f.rename('go.bin', 'went.bin')
check('rename', 'went.bin' in f.nlst() and 'go.bin' not in f.nlst())
refused(f, 'RNFR went.bin', '350')
refused(f, 'RNTO f1.bin', '553')
f.sendcmd('MFMT 20050401123456 went.bin')
check('time %s' % f.sendcmd('MDTM went.bin'), f.sendcmd('MDTM went.bin')[4:17] == '2005040112345')
f.set_pasv(False)
if f.sock.getsockname()[0] == HOST or HOST.startswith(('192.168.', '10.')):
    try:
        check('port', get(f, 'went.bin') == b'short')
    except (OSError, ftplib.Error) as error:    # (a firewall here on the pc does that too)
        print('PORT did not work from here:', error)
        f.close()
        f = login()
        f.cwd(BASE)
f.set_pasv(True)
# stopping halfway, both ways, and then going on in the same connection
line = f.transfercmd('RETR f700001.bin')
line.recv(1000)
line.close()
check('stopped getting', f.getline()[:3] in ('426', '226'))
line = f.transfercmd('STOR half.bin')
line.sendall(data[:100000])
f.putcmd('ABOR')
got = [f.getline()[:3], f.getline()[:3]]
line.close()
check('abor %s' % got, got[0] in ('426', '226') and got[1] == '226')
check('half is there', f.size('half.bin') <= 100000)
half = f.size('half.bin')
f.storbinary('STOR half.bin', io.BytesIO(data[half:]), rest=half)
check('went on', get(f, 'half.bin') == data)
# a crowd: everybody sends and gets at once
wrong = []


def one(i):
    try:
        g = login()
        mine = random.Random(i).randbytes(1500000 + i)
        for k in range(2):
            g.storbinary('STOR %s/c%d.bin' % (BASE, i), io.BytesIO(mine))
            if get(g, '%s/c%d.bin' % (BASE, i)) != mine:
                wrong.append((i, k))
        g.quit()
    except Exception as error:
        wrong.append((i, repr(error)))


crowd = [threading.Thread(target=one, args=(i,)) for i in range(8)]
[t.start() for t in crowd]
[t.join() for t in crowd]
check('crowd %s' % wrong, not wrong)
more, turned = [], 0
for i in range(14):
    try:
        more.append(login())
    except (ftplib.Error, OSError):
        turned += 1
check('10 fit in, %d got turned away' % turned, len(more) == 9)
[g.close() for g in more]
time.sleep(1)
login().quit()
# garbage on the line
rough = socket.create_connection((HOST, PORT), 10)
rough.sendall(os.urandom(5000) + b'\r\nNOOP\r\n')
time.sleep(.5)
rough.close()
for name in f.nlst():
    f.delete(name)
f.cwd('/')
f.rmd(BASE)
check('clean', os.path.basename(BASE) not in f.nlst(os.path.dirname(BASE)))
f.quit()
print(tests, 'tests,', bad, 'wrong')
sys.exit(bad != 0)
