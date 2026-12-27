from protocol import parse_event

def test_fault_clear():
    result = parse_event("EVENT t=51200 FAULT_CLEAR")
    assert result == {"t": 51200, "name": "FAULT_CLEAR"}

def test_fault_set():
    result = parse_event("EVENT t=48210 FAULT_SET reason=DISAGREE dpc=61.3 tol=24.1")
    assert result == {"t": 48210, "name": "FAULT_SET", "reason": "DISAGREE", "dpc": 61.3, "tol": 24.1}

def test_invalid_event():
    result = parse_event("ACK PING")
    assert result is None

def test_empty_line():
    result = parse_event("")
    assert result is None

def test_only_event_line():
    result = parse_event("EVENT")
    assert result is None
  