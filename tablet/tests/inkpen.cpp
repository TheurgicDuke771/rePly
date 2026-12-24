#include "../src/inkpen.h"
#include <cassert>
#include <iostream>
int main(){
 assert(diaryInkThickness(QJsonObject{})==1.0);
 assert(diaryInkThickness(QJsonObject{{"ink_thickness",1}})==1.0);
 assert(diaryInkThickness(QJsonObject{{"ink_thickness",3.0}})==3.0);
 assert(diaryInkThickness(QJsonObject{{"ink_thickness",0.2}})==1.0);
 assert(diaryInkThickness(QJsonObject{{"ink_thickness",9}})==3.0);
 assert(diaryInkThickness(QJsonObject{{"ink_thickness","thin"}})==1.0);
 assert(diaryInkThickness(QJsonObject{{"ink_thickness",2}})==2.0);
 std::cout<<"Ink pen tests passed\n";
}
