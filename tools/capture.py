"""Read mosquitto_sub -v output from stdin. Save only numeric device messages."""
import csv
import json
import sys
import time
from datetime import datetime, timezone

FIELDS = "seq temp10 rh10 pm1 pm25 pm10 aqi valid temp_fail air_fail page".split()


def capture(lines, out):
    writer = csv.writer(out)
    writer.writerow(["utc", "gap_seconds", *FIELDS])
    previous = None
    for line in lines:
        try:
            topic, payload = line.strip().split(" ", 1)
            if not topic.endswith("/telemetry"):
                continue
            obj = json.loads(payload)
            values = [obj[key] for key in FIELDS]
            if any(type(x) is not int for x in values):
                raise ValueError
        except (ValueError, TypeError, KeyError):
            print("Skipped malformed input", file=sys.stderr)
            continue
        now = time.monotonic()
        gap = round(now - previous, 3) if previous is not None else ""
        writer.writerow([datetime.now(timezone.utc).isoformat(), gap, *values])
        out.flush()
        previous = now


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: mosquitto_sub -v ... | python capture.py run.csv")
    try:
        with open(sys.argv[1], "x", encoding="utf-8", newline="") as output:
            capture(sys.stdin, output)
    except KeyboardInterrupt:
        pass
    except FileExistsError:
        sys.exit("Choose a new output filename to preserve the existing log.")
