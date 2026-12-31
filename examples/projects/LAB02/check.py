# Independent check of this example. Does not read the disk.
rows = [22.4, 22.7, None, 23.1, 22.2, 23.1]
lo = rows[0]
hi = rows[0]
low_line = 2
high_line = 2
line = 2
valid = 0
for value in rows:
    if value is not None:
        valid = valid + 1
        if value < lo:
            lo = value
            low_line = line
        if value > hi:
            hi = value
            high_line = line
    line = line + 1
print("valid", valid, "missing", len(rows)-valid)
print("min", lo, "line", low_line)
print("max", hi, "line", high_line)
