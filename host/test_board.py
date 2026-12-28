from board import send_command, wait_for_event
from protocol import parse_event

def test_ping(clean_board):
  reply = send_command(clean_board, "PING")
  assert reply is not None
  assert reply == "ACK PING"

def test_offset_a(clean_board):
  reply = send_command(clean_board, "INJECT A OFFSET 60")
  assert reply is not None
  assert reply.startswith("ACK")

  line = wait_for_event(clean_board, "FAULT_SET", 5)
  assert line is not None
  event = parse_event(line)
  assert event["reason"] == "DISAGREE"


