import serial
import time

from board import PORT, FAULTS, ERRORS, wait_for, wait_for_event, send_command


def report(results, name, passed, detail=""):
    # print one result line AND remember it for the summary
    status = "PASS" if passed else "FAIL"
    print(f"{name:<20} {status}  {detail}")
    results.append((name, passed))


def main():
    t0 = time.monotonic()
    results = []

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
        print("ERROR")
        ser.close()
        return
    print(line)

    # ---- PING ----
    reply = send_command(ser, "PING")
    report(results, "PING", reply == "ACK PING", f"(got {reply})" if reply != "ACK PING" else "")

    # ---- faults: inject -> detect -> clear -> recover ----
    for cmd, reason, timeout_s in FAULTS:
        reply = send_command(ser, cmd)
        if reply is None or not reply.startswith("ACK"):
            report(results, cmd, False, f"no ACK (got {reply})")
            send_command(ser, "CLEAR"); continue
        t_ack = time.monotonic()

        ev = wait_for_event(ser, "FAULT_SET", timeout_s)
        if ev is None:
            report(results, cmd, False, "not detected")
            send_command(ser, "CLEAR"); continue
        if f"reason={reason}" not in ev:
            report(results, cmd, False, f"wrong reason: {ev}")
            send_command(ser, "CLEAR"); continue
        detect = time.monotonic() - t_ack

        reply = send_command(ser, "CLEAR")
        if reply != "ACK CLEAR":
            report(results, cmd, False, f"no ACK for CLEAR (got {reply})")
            continue
        t_clear = time.monotonic()
        ev = wait_for_event(ser, "FAULT_CLEAR", 5)
        if ev is None:
            report(results, cmd, False, "no FAULT_CLEAR")
            continue

        recover = time.monotonic() - t_clear
        report(results, cmd, True, f"detect={detect:.2f}s  recover={recover:.2f}s")

    # ---- error checks: bad commands must get the exact ERR reply ----
    for cmd, expected in ERRORS:
        reply = send_command(ser, cmd)
        if reply == expected:
            report(results, cmd, True, reply)
        else:
            report(results, cmd, False, f"expected {expected} (got {reply})")

    # ---- summary ----
    n_pass = sum(1 for _, ok in results if ok)
    total = time.monotonic() - t0
    print("----")
    print(f"{n_pass}/{len(results)} passed in {total:.1f} s")

    ser.close()


if __name__ == "__main__":
    main()