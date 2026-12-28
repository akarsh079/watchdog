import serial
import time
import pytest
from board import PORT, wait_for, wait_for_event, send_command


@pytest.fixture(scope="session")
def board():
    ser = serial.Serial(PORT, 115200, timeout=1)
    ser.dtr = False
    ser.rts = True
    time.sleep(0.1)
    ser.rts = False
    time.sleep(0.5)
    ser.reset_input_buffer()

    print("Waiting for calibration...")
    line = wait_for(ser, "TOLERANCE", 90)
    if line is None:
        ser.close()
        raise RuntimeError("no TOLERANCE line within 90 s")
    print(line)

    yield ser
    ser.close()


@pytest.fixture
def clean_board(board):
    board.reset_input_buffer()
    yield board
    send_command(board, "CLEAR")
    wait_for_event(board, "FAULT_CLEAR", 5)