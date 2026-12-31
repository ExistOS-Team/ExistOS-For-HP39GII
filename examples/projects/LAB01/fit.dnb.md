# LAB01 / Calibration: keep raw observations
Synthetic example. Row 104 is excluded from fitting, not deleted. Compare
observations.csv and the independent check.py; these files do not sync automatically.

```datum-sheet
@sheet 2 labone 1 rad native LAB01 - Calibration
@domain research
@section fit 0 Fit
@param input 3 1 -
@calc gain - slope(ref,meas)
@calc bias - intercept(ref,meas)
@fn model(x) gain*x+bias
@calc predict - model(input)
@section points 0 Observations
@strip Curve plot2d:model,-,[0,3]
@table ref:- meas:-
@row 101 0 0 1
@row 102 0 1 3
@row 103 0 2 5
@row 104 2 3 100
```
