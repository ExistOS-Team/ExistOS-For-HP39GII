# HP 39gII: F4 Data after Run, then F3 Fit.
x = [1, 2, 3, 4, 5]
y = [2*t + 3 for t in x]
show_data(x, y)
print("F4: points. Arrows: read rows.")
print("F3: fit. Expect y = 2x + 3.")
