# Synthetic example. No disk or Data access.
x = [0, 1, 2, 3]
y = [1, 3, 5, 100]
def fit(n):
    sx = 0
    sy = 0
    xx = 0
    xy = 0
    for i in range(n):
        sx += x[i]
        sy += y[i]
        xx += x[i]*x[i]
        xy += x[i]*y[i]
    a = (n*xy - sx*sy) / (n*xx - sx*sx)
    return a, (sy - a*sx) / n
print("All 4: slope, intercept")
print(fit(4))
print("First 3: slope, intercept")
print(fit(3))
