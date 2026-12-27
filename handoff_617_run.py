#!/usr/bin/env python3
"""Boot the Linux 6.17 s5l8930/k48 image through the existing openiboot handoff.

Runs natively on a Linux host: locates the iPad over USB, optionally runs
loadibec to load openiboot over DFU, then drives the OiBC console client over a
local pseudo-terminal to upload zImage-k48-6.17 and payload_jump.bin and issue
the bootmem command.  No SSH, paramiko, or remote build host is used.

The image is a zImage with the iPad 1G (k48) DTB appended.  openiboot's
bootmem passes ATAGS; the zImage decompressor finds the appended DTB and
folds the ATAGS command line into it (CONFIG_ARM_APPENDED_DTB +
CONFIG_ARM_ATAG_DTB_COMPAT).

Usage:
    sudo python3 handoff_617_run.py
    sudo python3 handoff_617_run.py --use-running
"""
import argparse
import errno
import fcntl
import hashlib
import os
import pty
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import termios
import time

# Default paths are relative to the current directory, matching the layout in
# README.md: built host tools in syringe/ and OiBC/, release files alongside.
LOADIBEC = 'syringe/utilities/loadibec'
OIBOOT = 'ipad_1g_openiboot.bin'
OIBC = 'OiBC/oibc'
ZIMAGE = 'zImage-k48-6.17'
PAYLOAD = 'payload_jump.bin'

BOOT_ARGS = ('console=tty0 fbcon=map:0 loglevel=8 panic=0 '
             'root=/dev/sda1 rootwait rootfstype=ext4')


def log(msg):
    print(msg, flush=True)


def require_root():
    if os.geteuid() != 0:
        raise RuntimeError('run this script as root, e.g. '
                           'sudo python3 handoff_617_run.py')


def require_file(path, label):
    if not os.path.isfile(path):
        raise RuntimeError('%s not found: %s' % (label, path))


def require_executable(path, label):
    require_file(path, label)
    if not os.access(path, os.X_OK):
        raise RuntimeError('%s is not executable: %s' % (label, path))


def usb_state():
    """Return 'dfu', 'openiboot', or 'absent' by inspecting sysfs/lsusb."""
    sysdir = '/sys/bus/usb/devices'
    dfu = openiboot = False
    if os.path.isdir(sysdir):
        for entry in os.listdir(sysdir):
            base = os.path.join(sysdir, entry)
            try:
                with open(os.path.join(base, 'idVendor')) as f:
                    vid = f.read().strip().lower()
                with open(os.path.join(base, 'idProduct')) as f:
                    pid = f.read().strip().lower()
            except OSError:
                continue
            if (vid, pid) == ('05ac', '1227'):
                dfu = True
            elif (vid, pid) == ('0525', '1280'):
                openiboot = True
    else:
        if shutil.which('lsusb'):
            out = subprocess.run(['lsusb'], capture_output=True,
                                 text=True).stdout.lower()
            dfu = '05ac:1227' in out
            openiboot = '0525:1280' in out
    if openiboot:
        return 'openiboot'
    if dfu:
        return 'dfu'
    return 'absent'


def load_openiboot(loadibec, oiboot):
    require_executable(loadibec, 'loadibec')
    require_file(oiboot, 'OpeniBoot image')
    log('Loading openiboot over DFU...')
    rc = subprocess.call([loadibec, oiboot])
    if rc != 0:
        raise RuntimeError('loadibec exited %d' % rc)
    for _ in range(120):
        if usb_state() == 'openiboot':
            log('openiboot ACM is up.')
            return
        time.sleep(0.5)
    raise RuntimeError('openiboot did not enumerate as 0525:1280')


def strip_ansi(data):
    data = re.sub(r'\x1b\[[0-9;?]*[ -/]*[@-~]', '', data)
    return data.replace('\r', '')


def read_words(path, offset, count):
    with open(path, 'rb') as f:
        f.seek(offset)
        raw = f.read(count * 4)
    if len(raw) != count * 4:
        raise RuntimeError('%s: short read at 0x%x' % (path, offset))
    return list(struct.unpack('<%dI' % count, raw))


class OibcSession:
    """Run OiBC in a local PTY so its readline prompt can be driven."""

    def __init__(self, oibc):
        self.log = []
        self.eof = False
        self.pid, self.master = pty.fork()
        if self.pid == 0:
            try:
                os.execv(oibc, [oibc])
            except BaseException as exc:
                try:
                    os.write(2, ('failed to run %s: %s\n'
                                 % (oibc, exc)).encode())
                finally:
                    os._exit(127)
        fcntl.ioctl(self.master, termios.TIOCSWINSZ,
                    struct.pack('HHHH', 50, 200, 0, 0))
        os.set_blocking(self.master, False)

    def recv_for(self, seconds):
        end = time.time() + seconds
        while not self.eof:
            remaining = end - time.time()
            if remaining <= 0:
                break
            ready, _, _ = select.select([self.master], [], [],
                                        min(remaining, 0.1))
            if not ready:
                continue
            try:
                data = os.read(self.master, 65536)
            except OSError as exc:
                if exc.errno in (errno.EIO, errno.EBADF):
                    self.eof = True
                    break
                raise
            if not data:
                self.eof = True
                break
            self.log.append(data.decode('utf-8', 'replace'))

    def text(self):
        return strip_ansi(''.join(self.log))

    def send(self, line, wait=0.5):
        os.write(self.master, (line + '\n').encode())
        self.recv_for(wait)

    def wait_for(self, needle, timeout):
        end = time.time() + timeout
        while time.time() < end:
            if needle in self.text():
                return True
            self.recv_for(0.2)
        return needle in self.text()

    def close(self):
        try:
            os.close(self.master)
        except OSError:
            pass
        try:
            pid, _ = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                return
        except ChildProcessError:
            return
        try:
            os.kill(self.pid, signal.SIGTERM)
        except ProcessLookupError:
            return
        deadline = time.time() + 2
        while time.time() < deadline:
            try:
                pid, _ = os.waitpid(self.pid, os.WNOHANG)
            except ChildProcessError:
                return
            if pid:
                return
            time.sleep(0.05)
        try:
            os.kill(self.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        try:
            os.waitpid(self.pid, 0)
        except ChildProcessError:
            pass


def boot(args):
    zimage = os.path.abspath(os.path.expanduser(args.zimage))
    payload = os.path.abspath(os.path.expanduser(args.payload))
    loadibec = os.path.abspath(os.path.expanduser(args.loadibec))
    oiboot = os.path.abspath(os.path.expanduser(args.oiboot))
    oibc = os.path.abspath(os.path.expanduser(args.oibc))

    state = usb_state()
    log('USB state: %s' % state)
    if state == 'dfu':
        load_openiboot(loadibec, oiboot)
    elif state == 'openiboot':
        if not args.use_running:
            log('openiboot is running; reset to DFU for a clean RAM load '
                '(or pass --use-running).')
            return 2
    else:
        log('No iPad DFU/openiboot device found.')
        return 2

    require_executable(oibc, 'oibc')
    require_file(zimage, 'kernel image')
    require_file(payload, 'handoff payload')

    zsize = os.path.getsize(zimage)
    psize = os.path.getsize(payload)
    log('image size: %d bytes; payload size: %d bytes' % (zsize, psize))
    with open(zimage, 'rb') as f:
        digest = hashlib.md5(f.read()).hexdigest()
    log('image md5: %s  %s' % (digest, zimage))

    head_words = read_words(zimage, 0, 8)
    end_word = read_words(zimage, 0x2c, 1)[0]
    tail_words = read_words(zimage, zsize - 8, 2)

    sess = OibcSession(oibc)
    try:
        if not sess.wait_for('OiB client connected', 20.0):
            log(sess.text())
            raise RuntimeError('OiBC did not connect to openiboot')
        sess.recv_for(0.5)

        log('Uploading image to 0x44100000...')
        sess.send('!%s@0x44100000' % zimage, 0.5)
        sess.send('md 0x44100024 4', 0.5)
        if not sess.wait_for('0x44100024: 016f2818', 300.0):
            log(sess.text())
            raise RuntimeError('image upload did not finish or magic is wrong')

        log('Verifying uploaded image...')
        sess.send('md 0x44100000 8', 0.5)
        if not sess.wait_for('0x44100000: %08x %08x'
                             % (head_words[0], head_words[1]), 10.0):
            log(sess.text())
            raise RuntimeError('uploaded image header mismatch')
        sess.send('md 0x4410002c 4', 0.5)
        if not sess.wait_for('0x4410002c: %08x' % end_word, 10.0):
            log(sess.text())
            raise RuntimeError('uploaded image size word mismatch')
        tail_addr = 0x44100000 + zsize - 8
        sess.send('md 0x%08x 8' % tail_addr, 0.5)
        if not sess.wait_for('0x%08x: %08x %08x'
                             % (tail_addr, tail_words[0], tail_words[1]),
                             10.0):
            log(sess.text())
            raise RuntimeError('uploaded image tail mismatch')
        sess.recv_for(0.5)

        sess.send('md 0x04100024 4', 0.5)
        if not sess.wait_for('0x04100024: 016f2818', 10.0):
            log(sess.text())
            raise RuntimeError('low-alias zImage magic not found')
        sess.recv_for(0.5)

        log('Uploading handoff payload to 0x44000000...')
        sess.send('!%s@0x44000000' % payload, 0.5)
        sess.send('md 0x44000000 4', 0.5)
        if not sess.wait_for('0x44000000: f57ff04f', 30.0):
            log(sess.text())
            raise RuntimeError('handoff payload first word not found')
        sess.recv_for(0.5)

        log('Booting Linux 6.17 -> zImage at 0x04100000...')
        sess.send('bootmem 0x44000000 3593 %s' % BOOT_ARGS, 6.0)
        sess.recv_for(3.0)
        log(sess.text())
        log('Done. Screen should show Linux 6.17 console/logs.')
        return 0
    finally:
        sess.close()


def main():
    parser = argparse.ArgumentParser(
        description='Boot Linux 6.17 on iPad 1 via local loadibec + OiBC.')
    parser.add_argument('--use-running', action='store_true',
                        help='use already-running openiboot instead of '
                             'requiring DFU')
    parser.add_argument('--zimage', default=ZIMAGE,
                        help='kernel image (default: %(default)s)')
    parser.add_argument('--payload', default=PAYLOAD,
                        help='handoff payload (default: %(default)s)')
    parser.add_argument('--loadibec', default=LOADIBEC,
                        help='Syringe loadibec binary (default: %(default)s)')
    parser.add_argument('--oiboot', default=OIBOOT,
                        help='OpeniBoot image (default: %(default)s)')
    parser.add_argument('--oibc', default=OIBC,
                        help='OiBC oibc binary (default: %(default)s)')
    args = parser.parse_args()

    try:
        require_root()
        return boot(args)
    except (RuntimeError, OSError) as exc:
        log('Error: %s' % exc)
        return 1


if __name__ == '__main__':
    sys.exit(main())
