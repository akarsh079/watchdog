import time
 
PORT = "/dev/cu.usbserial-0001"
DEBUG = False
 
FAULTS = [
    # (command,              expected reason, detect timeout in s)
    ("INJECT A OFFSET 60",  "DISAGREE",  5),
    ("INJECT B OFFSET 60",  "DISAGREE",  5),
    ("INJECT A DROPOUT",    "INVALID_A", 5),
    ("INJECT B DROPOUT",    "INVALID_B", 5),
    ("INJECT A NOISE 100",  "DISAGREE",  10),
    ("INJECT B NOISE 100",  "DISAGREE",  10),
]
 
ERRORS = [
    # (command,            exact expected reply)
    ("HELLO",              "ERR UNKNOWN_COMMAND"),
    ("INJECT",             "ERR WRONG_WORD_COUNT"),
    ("INJECT C DROPOUT",   "ERR BAD_SENSOR"),
    ("INJECT B FOO",       "ERR BAD_TYPE"),
    ("INJECT B NOISE 0",   "ERR BAD_NUMBER"),
]
 
 
def read_line(ser):
    raw = ser.readline()
    line = raw.decode("utf-8", errors="replace").strip()
    return line
 
 
def wait_for(ser, prefix, timeout_s):
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        line = read_line(ser)
        if DEBUG:
            print("  <<", line)
        if not line:
            continue
        if line.startswith(prefix):
            return line
    return None
 
 
def wait_for_event(ser, must_contain, timeout_s):
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        line = read_line(ser)
        if DEBUG:
            print("  <<", line)
        if not line:
            continue
        if line.startswith("EVENT") and must_contain in line:
            return line
    return None
 
 
def send_command(ser, cmd, timeout_s=2):
    ser.reset_input_buffer()
    ser.write((cmd + "\n").encode())
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        line = read_line(ser)
        if DEBUG:
            print("  <<", line)
        if not line:
            continue
        if line.startswith(("ACK", "ERR")):
            return line
    return None