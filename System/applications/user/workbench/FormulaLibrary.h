#pragma once
namespace study {
struct FormulaPreset {const char *en,*zh,*expr;};
// Every item is an ordinary scalar equation. Loading a template supplies
// the equation only: not a single measured/known value is invented.
static const FormulaPreset formulaPresets[]={
 {"Speed","\x1f" "速度","v=s/t"},{"Force","\x1f" "牛顿定律","F=m*a"},{"Pressure","\x1f" "压强","p=F/A"},
 {"Kinetic energy","\x1f" "动能","E=m*v^2/2"},{"Work","\x1f" "机械功","W=F*s"},{"Power","\x1f" "机械功率","P=W/t"},
 {"Ohm","\x1f" "欧姆定律","U=I*R"},{"Electric power","\x1f" "电功率","P=U*I"},{"Joule power","\x1f" "焦耳功率","P=I^2*R"},
 {"Divider","\x1f" "电阻分压","Vout=Vin*R2/(R1+R2)"},{"Charge","\x1f" "电容电荷","q=C*U"},{"RC time","\x1f" "时间常数","tau=R*C"},
 {"Ideal gas","\x1f" "理想气体","P*V=n*R*T"},{"Heat","\x1f" "显热","Q=m*c*dT"},{"Density","\x1f" "密度","rho=m/V"},
 {"Latent heat","\x1f" "潜热","Q=m*L"},{"Fluid pressure","\x1f" "液柱压强","p=rho*g*h"},{"Efficiency","\x1f" "效率","eff=Wout/Win"},
 {"Circle area","\x1f" "圆面积","A=pi*r^2"},{"Perimeter","\x1f" "圆周长","C=2*pi*r"},{"Cylinder","\x1f" "圆柱体积","V=pi*r^2*h"},
 {"Triangle","\x1f" "三角形面积","A=b*h/2"},{"Box volume","\x1f" "长方体体积","V=a*b*c"},{"Pythagoras","\x1f" "勾股定理","c^2=a^2+b^2"}
};
static_assert(sizeof(formulaPresets)/sizeof(formulaPresets[0])==24,"four groups of six");
}
