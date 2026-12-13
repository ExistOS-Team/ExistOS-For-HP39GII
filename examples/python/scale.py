# Copy to the HP39 USB data drive, eject, then open Python and press F5.
# Try 34 and -1.25e1. F3 inserts the e. F5 reruns with fresh values.
rows = int(input("Rows? "))
scale = float(input("Scale? "))
print("Total:", rows * scale)
