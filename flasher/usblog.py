"""Records what the Modxo prints on USB, with the time: usblog.py FILE. Reconnects by itself."""
import os, time, termios, glob, sys
out = open(sys.argv[1], "a", buffering=1)
fd = None; line = b""
while True:
    try:
        if fd is None:
            fd = os.open(glob.glob("/dev/serial/by-id/usb-Raspberry_Pi_Pico_*-if00")[0], os.O_RDWR | os.O_NOCTTY)
            a = termios.tcgetattr(fd); a[0]=a[1]=a[3]=0; a[2]=termios.CS8|termios.CREAD|termios.CLOCAL; a[4]=a[5]=termios.B115200
            a[6][termios.VMIN]=1; termios.tcsetattr(fd, termios.TCSANOW, a); out.write(time.strftime("%T")+" -- usb open\n")
        d = os.read(fd, 256)
        if not d: raise OSError("closed")
        line += d
        while b"\n" in line:
            l, line = line.split(b"\n", 1); out.write(time.strftime("%T ")+l.decode("ascii","replace").strip()+"\n")
    except (OSError, IndexError, termios.error):
        if fd is not None: os.close(fd); fd=None; out.write(time.strftime("%T")+" -- usb gone\n")
        time.sleep(0.3)
