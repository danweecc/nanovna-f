"""Export or import one NanoVNA-F marker preset over USB (requires pyserial)."""
import argparse
import json
from pathlib import Path

FORMAT = "nanovna-f-marker-set-v1"
TYPES = ("dips", "peaks", "both")


def integer(v, low, high):
    if type(v) is not int or not low <= v <= high:
        raise ValueError(f"Expected an integer between {low} and {high}")
    return v


def encode(preset):
    if not isinstance(preset, dict) or set(preset) != {
        "format", "auto_type", "auto_count", "excluded_slots", "manual_hz"
    } or preset["format"] != FORMAT:
        raise ValueError("Unrecognized marker preset format or fields")
    kind = TYPES.index(preset["auto_type"])
    count = integer(preset["auto_count"], 0, 8)
    mask = 0
    if not isinstance(preset["excluded_slots"], list):
        raise ValueError("excluded_slots must be a list of marker numbers")
    for slot in preset["excluded_slots"]:
        bit = 1 << (integer(slot, 1, 8) - 1)
        if mask & bit:
            raise ValueError("Duplicate excluded slot")
        mask |= bit
    pins = preset["manual_hz"]
    if not isinstance(pins, list) or len(pins) != 8:
        raise ValueError("manual_hz requires eight frequencies or nulls in M1–M8 order")
    return [kind | count << 2 | mask << 6,
            *(0 if hz is None else integer(hz, 10000, 2700000000) for hz in pins)]


def decode(line):
    parts = line.split()
    if len(parts) != 10 or parts[0] != "MSET1":
        raise ValueError(f"Unexpected preset reply: {line!r}")
    flags, *pins = map(int, parts[1:])
    if not 0 <= flags <= 16383 or flags & 3 >= len(TYPES):
        raise ValueError("Invalid preset flags")
    preset = dict(format=FORMAT, auto_type=TYPES[flags & 3], auto_count=(flags >> 2) & 15,
                  excluded_slots=[i+1 for i in range(8) if flags & (1 << (6+i))],
                  manual_hz=[hz or None for hz in pins])
    encode(preset)
    return preset


def command(port, text):
    port.write(text.encode("ascii") + b"\r")
    reply = port.read_until(b"ch> ", 1024)
    if not reply.endswith(b"ch> "):
        raise IOError("Incomplete USB reply")
    lines = [s for s in reply[:-4].decode("ascii").splitlines() if s and s != text]
    return "\n".join(lines)


def main():
    import serial
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=("export", "import"))
    p.add_argument("slot", type=int, choices=(1, 2, 3))
    p.add_argument("file", type=Path)
    p.add_argument("--port", required=True)
    a = p.parse_args()
    query = f"mset {a.slot}"
    try:
        if a.action == "import":
            words = encode(json.loads(a.file.read_text(encoding="utf-8-sig")))
        with serial.Serial(a.port, 115200, timeout=20, write_timeout=3) as port:
            port.reset_input_buffer()
            if a.action == "import":
                result = command(port, query + " " + " ".join(map(str, words)) + " !")
                if result != "OK":
                    raise ValueError(f"Instrument did not confirm the import: {result!r}")
            result = command(port, query)
            if result == "EMPTY":
                raise ValueError(f"Preset {a.slot} is empty")
            preset = decode(result)
            if a.action == "import":
                if encode(preset) != words:
                    raise ValueError("Imported preset failed readback")
            else:
                with a.file.open("x", encoding="utf-8") as out:
                    out.write(json.dumps(preset, indent=2) + "\n")
        print(f"{a.action.capitalize()} complete for marker set {a.slot}")
    except (ValueError, OSError) as exc:
        p.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
