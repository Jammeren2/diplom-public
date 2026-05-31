import serial, time, sys, io

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='utf-8', errors='replace', line_buffering=True)

sp = serial.Serial()
sp.port = 'COM6'
sp.baudrate = 115200
sp.timeout = 0.3
sp.xonxoff = False
sp.rtscts = False
sp.dsrdtr = False
sp.open()

# RTS=0 keeps GPIO0 HIGH (sketch mode), DTR pulse resets via RST cap
sp.rts = False
sp.dtr = False
time.sleep(0.05)
sp.dtr = True   # RST goes LOW
time.sleep(0.3)
sp.dtr = False  # RST released → ESP boots in sketch mode

print("=== reset sent, reading 30s ===", flush=True)

t0 = time.time()
deadline = t0 + 30
while time.time() < deadline:
    data = sp.read(256)
    if data:
        text = data.decode('utf-8', errors='replace')
        sys.stdout.write(text)
        sys.stdout.flush()

sp.close()
print("\n=== done ===", flush=True)
