#include "barcode.h"
#include <iostream>
int main(){
 struct Case { const char* input; const char* expected; };
 const Case cases[]={{"  00123\r\n","00123"},{u8"٠٠١٢٣","00123"},{u8"۰۰۱۲۳","00123"},{"\t \n",""}};
 int passed=0;
 for(auto c:cases) if(Barcode::normalize(c.input)==c.expected) ++passed;
 std::cout << passed << " / 4 barcode scenarios passed\n";
 return passed==4?0:1;
}
