// Compile with the shipping ARM926 flags; never infer the heap layout from a host object.
#include "graphics/UILang.h"
#include "FreeRTOS.h"
#include "graphics/SystemUI.h"
#include "graphics/UICore.h"
#include "applications/user/calc/CalcEngine.h"
#include "applications/user/workbench/Desk.h"
#include "applications/user/calc/CalcLabBook.h"
#include "applications/user/calc/CalcGraphNav.h"
static_assert(sizeof(void*)==4, "run this gate with the actual target ABI");
static_assert(sizeof(lab_book::Book)<496, "production worksheet header budget");
static_assert(sizeof(study::Desk)<=2048, "production scene budget");
static_assert(sizeof(calc_graph::Stack)<=224,"production graph return stack budget");
extern "C" {
unsigned char layout_Book[sizeof(lab_book::Book)],layout_Desk[sizeof(study::Desk)],layout_Vars[sizeof(CalcVarList)],layout_Nav[sizeof(calc_graph::Stack)];
}
