# 位移传感器标定 / Displacement sensor calibration

夹具给出参考位移，万用表给出电压。示例为合成数据，仅用于演示操作。
在 Studio 用仪器 CSV 替换示例记录，再把整页复制到计算器。缺测保留为空，
复测异常行可暂排而不删除。给定目标电压后，在 Find 行按回车预览位移，
F5 采用，F6 放弃。Curve 画本次测量拟合出的函数，不依赖全局数学变量。

```datum-sheet
@sheet 2 gauge 1 rad native 位移传感器标定 / Sensor calibration
@domain research
@section inputs 0 输入与测量
@param target 2.5 0.1 V 0..5
@param pos 20 1 mm 0..50
@calc N - count(voltage)
@calc gain V/mm slope(distance,voltage)
@calc bias V intercept(distance,voltage)
@calc quality - r2(distance,voltage)
@fn model(x) gain*x+bias
@calc readV V model(pos)
@section actions 0 核查与反求
@strip Find solver:target=model(pos),pos,0,50
@strip Curve plot2d:model,-,[0,50]
@strip Fit fit:linear,distance,voltage
@column residual V voltage-model(distance)
@assert ok abs(residual)<=0.05
@table distance:mm voltage:V
@row 101 0 0 0.5
@row 102 0 10 1.3
@row 103 0 20 2.1
@row 104 0 30 2.9
@row 105 2 30 3.5
@row 106 0 40 3.7
```
