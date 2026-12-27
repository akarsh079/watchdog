CONVERT = {"t": int, "dpc": float, "tol": float}

def parse_event(line):
  event = {}
  split_line = line.split()
  if len(split_line) < 3 or split_line[0] != "EVENT":
    return None

  for word in split_line[1:]:
    if "=" in word:
      key, value = word.split("=", 1)
      converter = CONVERT.get(key, str)
      value = converter(value)
      event[key] = value
    else:
      event["name"] = word

  return event

